#pragma once
// Belegung fuer APC20, MPD218 und Maschine. MidiIn sammelt im MIDI-Thread, process() fuehrt im Hauptthread aus.
#include "Engine.h"
#include "Midi.h"
#include <chrono>
#include <cstdio>
#include <mutex>
#include <vector>

namespace mp { namespace ctrl
{
enum Device { kKeys = 0, kApc20, kMpd218, kMaschine, kCycles };   // kKeys = spielt den Synth
struct Msg { Device dev; int status, channel, d1, d2; }; // status: 0x90 Taste (d2 = 0: losgelassen), 0xb0 Regler

struct Bus { std::mutex lock; std::vector<Msg> msgs; };
inline Bus& bus() { static Bus b; return b; }
inline void push (const Msg& m) { std::lock_guard<std::mutex> l (bus().lock); if (bus().msgs.size() < 4096) bus().msgs.push_back (m); }

inline void sample (Engine& eng, int i)   // nochmals druecken = Stopp
{
    if (i < 0 || i >= kSamples || ! eng.hasSample (i)) return;
    if (eng.samplePlaying (i)) eng.sampleStop (i); else eng.samplePlay (i, false);
}
inline void stopSamples (Engine& eng) { for (int i = 0; i < kSamples; ++i) eng.sampleStop (i); }
inline void vjSlot (int i) { midiBus().push ({ 0x90, 36 + i, 100 }); }

inline void apc20 (Engine& eng, const Msg& m, int& bank)
{
    const int row = m.channel + bank * 8;   // Shift halten = Zeilen 9-16, zweimal druecken und halten = 17-20
    const bool valid = m.channel < 8 && row < kTracks;
    const int track = valid ? eng.order[(size_t) row] : 0;   // Fader und Knoepfe folgen der Reihenfolge am Bildschirm
    if (m.status == 0xb0)
    {
        if (m.d1 == 7 && valid) eng.tracks[(size_t) track]->vol = m.d2 / 127.f;   // Spur-Fader
        if (m.d1 == 14) eng.masterVol = m.d2 / 127.f;                             // Master-Fader
        return;
    }
    if (m.d1 == 98)
    {
        using clock = std::chrono::steady_clock;
        static clock::time_point last {};
        if (m.d2 == 0) { bank = 0; return; }
        const auto now = clock::now();
        const bool twice = now - last < std::chrono::milliseconds (400);
        bank = twice ? 2 : 1;
        last = twice ? clock::time_point {} : now;
        return;
    }
    if (m.d2 == 0) return;
    if (m.d1 == 50 && valid)        // Activator: Start / Pause
    {
        auto& t = *eng.tracks[(size_t) track];
        if (t.hasAudio()) { if (t.playing) t.pause(); else t.start (t.effPos()); }
    }
    else if (m.d1 == 49 && valid) { auto& t = *eng.tracks[(size_t) track]; t.solo = ! t.solo.load(); }
    else if (m.d1 == 81) stopSamples (eng);                                       // Stop All Clips
    else if (m.d1 == 53 && m.channel < 8) sample (eng, m.channel);                // Reihe 1: Samples 1-8
    else if (m.d1 == 54 && m.channel < 4) sample (eng, 8 + m.channel);            // Reihe 2: Samples 9-12
    else if (m.d1 >= 55 && m.d1 <= 57 && m.channel < 8) vjSlot ((m.d1 - 55) * 8 + m.channel);   // Reihen 3-5: VJ-Clips
}

inline void pads (Engine& eng, const Msg& m)   // MPD218 (Bank A) und Maschine
{
    if (m.status == 0xb0)
    {
        // Regler 1-6 -> VJ: React, Distortion, Glitch, Trails, Feedback, Punch
        static const int knob[6] = { 3, 9, 12, 13, 14, 15 }, vj[6] = { 32, 23, 22, 28, 27, 36 };
        for (int i = 0; i < 6; ++i) if (m.d1 == knob[i]) midiBus().push ({ 0xb0, vj[i], m.d2 });
        return;
    }
    if (m.d2 == 0) return;
    const int pad = m.d1 - 36;
    if (pad >= 0 && pad < 12) sample (eng, pad);
    else if (pad >= 12 && pad < 15) vjSlot (pad - 12);
    else if (pad == 15) stopSamples (eng);
}

inline void process (Engine& eng)
{
    std::vector<Msg> msgs;
    { std::lock_guard<std::mutex> l (bus().lock); msgs.swap (bus().msgs); }
    static int bank = 0;
    for (const auto& m : msgs)
    {
        // im Terminal sichtbar: so lassen sich Nummern pruefen und anpassen
        std::printf ("MIDI %d: %s %d, Kanal %d, Wert %d\n", (int) m.dev, m.status == 0xb0 ? "CC" : "Note", m.d1, m.channel + 1, m.d2);
        if (m.dev == kApc20) apc20 (eng, m, bank);
        else if (m.dev == kMpd218 || m.dev == kMaschine) pads (eng, m);   // Cycles: Ton kommt ueber LineIn, Noten spielen nichts
    }
    if (! msgs.empty()) std::fflush (stdout);
}
}}
