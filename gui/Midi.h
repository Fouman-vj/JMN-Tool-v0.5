#pragma once
// Virtueller MIDI-Eingang "JMN VJ" (ALSA) und die Uebergabe an den VJ. libasound wird zur Laufzeit geladen, CMake muss nichts linken.
#include <atomic>
#include <chrono>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>
#if defined(__linux__) && __has_include(<alsa/asoundlib.h>)
 #include <alsa/asoundlib.h>
 #include <dlfcn.h>
 #define MP_ALSA 1
#endif

namespace mp
{
struct MidiMsg { int status, d1, d2; };

// sammelt Nachrichten, bis der VJ sie abholt. Je Regler zaehlt nur der letzte Wert, damit nichts anwaechst.
class MidiBus
{
public:
    void push (const MidiMsg& m)
    {
        std::lock_guard<std::mutex> l (lock);
        const int type = m.status & 0xf0;
        if (type == 0xb0) cc[m.d1] = m.d2;
        else if (type == 0x90 && m.d2 > 0) note = m.d1;
        else return;
        last = (type == 0xb0 ? "CC " + std::to_string (m.d1) + " = " + std::to_string (m.d2) : "Note " + std::to_string (m.d1));
    }
    std::vector<MidiMsg> take()
    {
        std::lock_guard<std::mutex> l (lock);
        std::vector<MidiMsg> out;
        for (auto& c : cc) out.push_back ({ 0xb0, c.first, c.second });
        if (note >= 0) out.push_back ({ 0x90, note, 100 });
        cc.clear(); note = -1; return out;
    }
    std::string lastText() { std::lock_guard<std::mutex> l (lock); return last; }
private:
    std::mutex lock; std::map<int, int> cc; int note = -1; std::string last;
};
inline MidiBus& midiBus() { static MidiBus b; return b; }

class MidiPort
{
public:
    ~MidiPort() { close(); }
    bool isOpen() const { return open_; }
    void open()
    {
       #ifdef MP_ALSA
        if (tried) return; tried = true;
        lib = dlopen ("libasound.so.2", RTLD_NOW); if (! lib) return;
        auto sOpen   = (decltype (&::snd_seq_open)) dlsym (lib, "snd_seq_open");
        auto sName   = (decltype (&::snd_seq_set_client_name)) dlsym (lib, "snd_seq_set_client_name");
        auto sPort   = (decltype (&::snd_seq_create_simple_port)) dlsym (lib, "snd_seq_create_simple_port");
        auto sInput  = (decltype (&::snd_seq_event_input)) dlsym (lib, "snd_seq_event_input");
        sClose       = (decltype (&::snd_seq_close)) dlsym (lib, "snd_seq_close");
        if (! sOpen || ! sName || ! sPort || ! sInput || ! sClose) return;
        if (sOpen (&seq, "default", SND_SEQ_OPEN_INPUT, SND_SEQ_NONBLOCK) < 0) { seq = nullptr; return; }
        sName (seq, "JMN VJ");
        if (sPort (seq, "JMN VJ", SND_SEQ_PORT_CAP_WRITE | SND_SEQ_PORT_CAP_SUBS_WRITE, SND_SEQ_PORT_TYPE_MIDI_GENERIC | SND_SEQ_PORT_TYPE_APPLICATION) < 0) return;
        open_ = true;
        thread = std::thread ([this, sInput]
        {
            while (! quit)
            {
                snd_seq_event_t* e = nullptr;
                if (sInput (seq, &e) < 0 || e == nullptr) { std::this_thread::sleep_for (std::chrono::milliseconds (5)); continue; }
                if (e->type == SND_SEQ_EVENT_CONTROLLER) midiBus().push ({ 0xb0, (int) e->data.control.param & 0x7f, e->data.control.value & 0x7f });
                else if (e->type == SND_SEQ_EVENT_NOTEON) midiBus().push ({ 0x90, e->data.note.note & 0x7f, e->data.note.velocity & 0x7f });
            }
        });
       #endif
    }
    void close()
    {
        quit = true; if (thread.joinable()) thread.join();
       #ifdef MP_ALSA
        if (seq && sClose) { sClose (seq); seq = nullptr; }
       #endif
        open_ = false;
    }
private:
    std::atomic<bool> quit { false }; bool open_ = false, tried = false; std::thread thread;
   #ifdef MP_ALSA
    void* lib = nullptr; snd_seq_t* seq = nullptr; decltype (&::snd_seq_close) sClose = nullptr;
   #endif
};
}
