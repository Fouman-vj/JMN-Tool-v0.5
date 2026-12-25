#pragma once
// Hardware-MIDI ueber den ALSA-Sequencer. Verbindet alle Eingaenge (ausser "JMN VJ"), auch spaeter eingesteckte.
// APC20, MPD218 und Maschine gehen an Controller.h, alle anderen Geraete spielen den Synth.
// Ohne ALSA (JMN_ALSA nicht gesetzt) bleibt die Klasse leer.
#include "Synth.h"
#include "Controller.h"
#ifdef JMN_ALSA
#include <alsa/asoundlib.h>
#include <poll.h>
#include <atomic>
#include <map>
#include <string>
#include <thread>
#include <vector>

class MidiIn
{
public:
    explicit MidiIn (mp::syn::Synth& s) : synth (s)
    {
        if (snd_seq_open (&seq, "default", SND_SEQ_OPEN_INPUT, SND_SEQ_NONBLOCK) < 0) { seq = nullptr; return; }
        snd_seq_set_client_name (seq, "JMN Tool v0.5");
        port = snd_seq_create_simple_port (seq, "Synth", SND_SEQ_PORT_CAP_WRITE | SND_SEQ_PORT_CAP_SUBS_WRITE,
                                           SND_SEQ_PORT_TYPE_APPLICATION);
        if (port < 0) return;
        snd_seq_connect_from (seq, port, SND_SEQ_CLIENT_SYSTEM, SND_SEQ_PORT_SYSTEM_ANNOUNCE);
        connectAll();
        reader = std::thread ([this] { run(); });
    }
    ~MidiIn()
    {
        quit = true;
        if (reader.joinable()) reader.join();
        if (seq != nullptr) snd_seq_close (seq);
    }

private:
    void connect (int client, int p)
    {
        if (client == SND_SEQ_CLIENT_SYSTEM || client == snd_seq_client_id (seq)) return;
        snd_seq_port_info_t* info; snd_seq_port_info_alloca (&info);
        snd_seq_client_info_t* ci; snd_seq_client_info_alloca (&ci);
        if (snd_seq_get_any_port_info (seq, client, p, info) < 0 || snd_seq_get_any_client_info (seq, client, ci) < 0) return;
        const unsigned need = SND_SEQ_PORT_CAP_READ | SND_SEQ_PORT_CAP_SUBS_READ;
        if ((snd_seq_port_info_get_capability (info) & need) != need) return;
        const std::string name = std::string (snd_seq_client_info_get_name (ci)) + " " + snd_seq_port_info_get_name (info);
        if (name.find ("JMN VJ") != std::string::npos || name.find ("Midi Through") != std::string::npos) return;
        devices[client] = name.find ("APC20") != std::string::npos ? mp::ctrl::kApc20
                        : name.find ("MPD218") != std::string::npos ? mp::ctrl::kMpd218
                        : name.find ("Model:Cycles") != std::string::npos ? mp::ctrl::kCycles
                        : name.find ("Maschine") != std::string::npos ? mp::ctrl::kMaschine : mp::ctrl::kKeys;
        snd_seq_connect_from (seq, port, client, p);
    }
    void connectAll()
    {
        snd_seq_client_info_t* ci; snd_seq_client_info_alloca (&ci);
        snd_seq_port_info_t* pi; snd_seq_port_info_alloca (&pi);
        snd_seq_client_info_set_client (ci, -1);
        while (snd_seq_query_next_client (seq, ci) >= 0)
        {
            snd_seq_port_info_set_client (pi, snd_seq_client_info_get_client (ci));
            snd_seq_port_info_set_port (pi, -1);
            while (snd_seq_query_next_port (seq, pi) >= 0) connect (snd_seq_port_info_get_client (pi), snd_seq_port_info_get_port (pi));
        }
    }
    void run()
    {
        std::vector<pollfd> fds ((size_t) snd_seq_poll_descriptors_count (seq, POLLIN));
        snd_seq_poll_descriptors (seq, fds.data(), (unsigned) fds.size(), POLLIN);
        while (! quit)
        {
            if (poll (fds.data(), fds.size(), 100) <= 0) continue;
            snd_seq_event_t* e = nullptr;
            while (snd_seq_event_input (seq, &e) >= 0 && e != nullptr) handle (*e);
        }
    }
    bool toController (const snd_seq_event_t& e)
    {
        const auto it = devices.find (e.source.client);
        if (it == devices.end() || it->second == mp::ctrl::kKeys) return false;
        if (e.type == SND_SEQ_EVENT_NOTEON || e.type == SND_SEQ_EVENT_NOTEOFF)
            mp::ctrl::push ({ it->second, 0x90, e.data.note.channel, e.data.note.note,
                              e.type == SND_SEQ_EVENT_NOTEON ? e.data.note.velocity : 0 });
        else if (e.type == SND_SEQ_EVENT_CONTROLLER)
            mp::ctrl::push ({ it->second, 0xb0, e.data.control.channel, (int) e.data.control.param, e.data.control.value });
        else return false;
        return true;
    }
    void handle (const snd_seq_event_t& e)
    {
        if (toController (e)) return;
        switch (e.type)
        {
            case SND_SEQ_EVENT_NOTEON:    if (e.data.note.velocity > 0) synth.noteOn (e.data.note.note); else synth.noteOff (e.data.note.note); break;
            case SND_SEQ_EVENT_NOTEOFF:   synth.noteOff (e.data.note.note); break;
            case SND_SEQ_EVENT_PITCHBEND: synth.pitchBend (e.data.control.value); break;
            case SND_SEQ_EVENT_CONTROLLER: if (e.data.control.param == 123) synth.allNotesOff(); break;
            case SND_SEQ_EVENT_PORT_START: connect (e.data.addr.client, e.data.addr.port); break;
            case SND_SEQ_EVENT_PORT_EXIT:  synth.allNotesOff(); break;   // abgezogen: keine haengenden Noten
            default: break;
        }
    }

    mp::syn::Synth& synth; snd_seq_t* seq = nullptr; int port = -1;
    std::atomic<bool> quit { false }; std::thread reader;
    std::map<int, mp::ctrl::Device> devices;
};
#else
struct MidiIn { explicit MidiIn (mp::syn::Synth&) {} };
#endif
