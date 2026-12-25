#define MINIAUDIO_IMPLEMENTATION
#include "Engine.h"
#include "FileDialog.h"
#include <cstdio>
#include <iostream>
#include <sstream>

static void load (mp::Engine& eng, int n, const std::string& path)
{
    if (eng.loadFile (n - 1, path)) std::printf ("Spur %d: %s (%.1f BPM)\n", n, path.c_str(), eng.tracks[(size_t) n - 1]->bpm.load());
    else std::printf ("Spur %d: kann %s nicht lesen\n", n, path.c_str());
}

static void callback (ma_device* dev, void* out, const void*, ma_uint32 n)
{
    static_cast<mp::Engine*> (dev->pUserData)->render (static_cast<float*> (out), (int) n);
}

int main (int argc, char** argv)
{
    constexpr int sr = 48000;
    mp::Engine eng (sr);
    for (int i = 1; i < argc && i <= mp::kTracks; ++i) load (eng, i, argv[i]);

    ma_device_config cfg = ma_device_config_init (ma_device_type_playback);
    cfg.playback.format = ma_format_f32; cfg.playback.channels = 2; cfg.sampleRate = sr;
    cfg.dataCallback = callback; cfg.pUserData = &eng;
    ma_device dev;
    if (ma_device_init (nullptr, &cfg, &dev) != MA_SUCCESS || ma_device_start (&dev) != MA_SUCCESS) { std::puts ("Kein Audiogeraet"); return 1; }

    const char* help = "load N = Lied in Spur N laden   p N = Play/Pause   q = Ende\n"
                       "vol|pan|gain|low|mid|hi|kl|kh|bpm|fl|echo N Wert   (z. B. vol 1 0.5)";
    std::puts (help);
    for (std::string line; std::cout << "> " && std::getline (std::cin, line);)
    {
        std::istringstream in (line); std::string cmd; int n = 0; float v = 0;
        in >> cmd >> n;
        if (cmd == "q") break;
        if (n < 1 || n > mp::kTracks) { std::puts (help); continue; }
        auto& t = *eng.tracks[(size_t) n - 1];
        if (cmd == "load") { const auto path = mp::chooseAudioFile(); if (! path.empty()) load (eng, n, path); continue; }
        if (cmd == "p") { if (t.playing) t.pause(); else t.start (t.effPos()); continue; }
        if (! (in >> v)) { std::puts (help); continue; }
        if      (cmd == "vol")  t.vol = mp::jlimit (0.f, 1.f, v);
        else if (cmd == "pan")  t.pan = mp::jlimit (-1.f, 1.f, v);
        else if (cmd == "gain") t.trimDb = mp::jlimit (-24.f, 12.f, v);
        else if (cmd == "low")  t.eqLow = mp::jlimit (-24.f, 12.f, v);
        else if (cmd == "mid")  t.eqMid = mp::jlimit (-24.f, 12.f, v);
        else if (cmd == "hi")   t.eqHigh = mp::jlimit (-24.f, 12.f, v);
        else if (cmd == "kl")   t.killLow = mp::jlimit (0.f, 100.f, v);
        else if (cmd == "kh")   t.killHigh = mp::jlimit (0.f, 100.f, v);
        else if (cmd == "bpm")  t.playBpm = mp::jlimit (20.f, 300.f, v);
        else if (cmd == "fl")   t.fxFlanger = mp::jlimit (0.f, 1.f, v);
        else if (cmd == "echo") t.fxDecay = mp::jlimit (0.f, 1.f, v);
        else std::puts (help);
    }
    ma_device_uninit (&dev);
    return 0;
}
