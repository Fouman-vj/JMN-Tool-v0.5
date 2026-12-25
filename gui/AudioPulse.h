#pragma once
// Pulse fuer VJ aus dem hoerbaren Ton: eigener Master-Ausgang plus Monitor der Soundkarte (PulseAudio/PipeWire),
// damit auch Strudel im Browser zaehlt. Es wird nie ein Mikrofon geoeffnet. Stille = kein Pulse.
#include "Engine.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

class AudioPulse
{
public:
    struct Tap   // wird im Audio-Thread gefuettert (Stereo, 48 kHz)
    {
        float lp = 0, hp = 0; std::atomic<float> all { 0 }, bass { 0 }, high { 0 };
        static void raise (std::atomic<float>& a, float v) { float o = a.load(); while (v > o && ! a.compare_exchange_weak (o, v)) {} }
        void feed (const float* x, int frames)
        {
            float a = 0, b = 0, h = 0;
            for (int i = 0; i < frames; ++i)
            {
                const float v = .5f * (x[2 * i] + x[2 * i + 1]);
                lp += .0194f * (v - lp); hp += .41f * (v - hp);   // ca. 150 Hz bzw. 4 kHz
                a = std::max (a, std::abs (v)); b = std::max (b, std::abs (lp)); h = std::max (h, std::abs (v - hp));
            }
            raise (all, a); raise (bass, b); raise (high, h);
        }
    };
    Tap own, system;

    ~AudioPulse() { stop(); }

    void start()
    {
        const ma_backend backend = ma_backend_pulseaudio;
        if (ma_context_init (&backend, 1, nullptr, &ctx) != MA_SUCCESS) { std::puts ("Pulse: kein PulseAudio, nur eigener Ton"); return; }
        haveCtx = true;
        ma_device_info* play = nullptr; ma_device_info* cap = nullptr; ma_uint32 nPlay = 0, nCap = 0;
        if (ma_context_get_devices (&ctx, &play, &nPlay, &cap, &nCap) != MA_SUCCESS) return;
        std::string want;
        for (ma_uint32 i = 0; i < nPlay; ++i) if (play[i].isDefault) want = std::string (play[i].id.pulse) + ".monitor";
        const ma_device_info* found = nullptr;
        for (ma_uint32 i = 0; i < nCap; ++i)
        {
            if (std::strstr (cap[i].id.pulse, ".monitor") == nullptr) continue;
            if (found == nullptr || want == cap[i].id.pulse) found = &cap[i];
        }
        if (found == nullptr) { std::puts ("Pulse: kein Monitor gefunden, nur eigener Ton"); return; }
        id = found->id;
        ma_device_config c = ma_device_config_init (ma_device_type_capture);
        c.capture.pDeviceID = &id; c.capture.format = ma_format_f32; c.capture.channels = 2; c.sampleRate = 48000;
        c.periodSizeInMilliseconds = 10; c.pUserData = &system;
        c.dataCallback = [] (ma_device* d, void*, const void* in, ma_uint32 n) { static_cast<Tap*> (d->pUserData)->feed (static_cast<const float*> (in), (int) n); };
        if (ma_device_init (&ctx, &c, &dev) != MA_SUCCESS) return;
        haveDev = true;
        if (ma_device_start (&dev) == MA_SUCCESS) std::printf ("Pulse hoert auf: %s\n", found->name);
    }

    void stop()
    {
        if (haveDev) ma_device_uninit (&dev);
        if (haveCtx) ma_context_uninit (&ctx);
        haveDev = haveCtx = false;
    }

    // einmal pro Bild; Ergebnis je 0..1, bei Stille alles 0
    void update (float dt, float& bass, float& mid, float& high, float& kick, float& hat)
    {
        const float fall = std::exp (-12.f * dt);
        auto take = [fall] (float& s, std::atomic<float>& a, std::atomic<float>& b) { s = std::max ({ a.exchange (0.f), b.exchange (0.f), s * fall }); };
        take (lvAll, own.all, system.all); take (lvBass, own.bass, system.bass); take (lvHigh, own.high, system.high);
        const bool sound = lvAll > .004f;   // etwa -48 dB
        auto unit = [sound] (float x) { return sound && x > 1e-5f ? std::clamp ((20.f * std::log10 (x) + 45.f) / 39.f, 0.f, 1.f) : 0.f; };
        bass = unit (lvBass); mid = unit (lvAll); high = unit (lvHigh);
        // Schlag = Pegel steigt deutlich ueber den laufenden Mittelwert
        slowB += (bass - slowB) * std::min (1.f, 4.f * dt); slowH += (high - slowH) * std::min (1.f, 4.f * dt);
        since += dt;
        envK *= std::exp (-8.f * dt); envH *= std::exp (-14.f * dt);
        if (bass - slowB > .08f && since > .18f) { envK = 1.f; since = 0.f; }
        if (high - slowH > .10f) envH = 1.f;
        if (! sound) envK = envH = 0.f;
        kick = envK; hat = envH;
    }

private:
    ma_context ctx {}; ma_device dev {}; ma_device_id id {}; bool haveCtx = false, haveDev = false;
    float lvAll = 0, lvBass = 0, lvHigh = 0, slowB = 0, slowH = 0, envK = 0, envH = 0, since = 1;
};
