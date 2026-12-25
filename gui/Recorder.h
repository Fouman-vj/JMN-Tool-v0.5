#pragma once
// Master-Aufnahme als WAV (16/24 Bit PCM, 32 Bit Float).
// Der Audio-Thread schreibt nur in einen Ringpuffer, ein eigener Thread schreibt die Datei.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <thread>
#include <vector>

namespace mp
{
class Recorder
{
public:
    ~Recorder() { stop(); }

    // ---- UI-Thread
    bool start (const std::string& path, int bits, double sampleRate)
    {
        stop();
        f = std::fopen (path.c_str(), "wb"); if (f == nullptr) return false;
        nBits = bits; sr = sampleRate; file = path; frames = 0; dataBytes = 0; pk = 0; overflow = false; failed = false;
        tail = head.load();
        if (! header()) { std::fclose (f); f = nullptr; return false; }
        active = true; writer = std::thread ([this] { run(); });
        return true;
    }
    void stop()
    {
        active = false;
        if (writer.joinable()) writer.join();
        if (f != nullptr) { if (! header()) failed = true; if (std::fclose (f) != 0) failed = true; f = nullptr; }
    }
    bool isRecording() const { return active.load(); }
    double seconds() const { return (double) frames.load() / sr; }
    float peak() const { return pk.load(); }
    int bits() const { return nBits; }
    bool hadOverflow() const { return overflow.load(); }
    bool hasError() const { return failed.load(); }
    const std::string& path() const { return file; }

    // ---- Audio-Thread
    void push (const float* l, const float* r, int n) noexcept
    {
        if (! active.load()) return;
        const uint64_t h = head.load();
        if (h - tail.load() + (uint64_t) n > N) { overflow = true; return; }
        float p = pk.load();
        for (int i = 0; i < n; ++i)
        {
            const size_t j = (size_t) ((h + (uint64_t) i) & (N - 1));
            ring[2 * j] = l[i]; ring[2 * j + 1] = r[i];
            p = std::max ({ p, std::abs (l[i]), std::abs (r[i]) });
        }
        pk = p; head = h + (uint64_t) n;
    }

private:
    static constexpr uint64_t N = 1 << 18;   // Frames, gut 5 s bei 48 kHz

    void run()
    {
        std::vector<uint8_t> out; int since = 0;
        for (;;)
        {
            const bool more = active.load();
            uint64_t t = tail.load(); const uint64_t h = head.load();
            out.clear();
            for (; t < h; ++t)
                for (int c = 0; c < 2; ++c)
                {
                    const float v = ring[2 * (size_t) (t & (N - 1)) + (size_t) c];
                    if (nBits == 32) { union { float x; uint32_t u; } q { v }; put (out, q.u, 4); }
                    else
                    {
                        const double m = nBits == 16 ? 32767.0 : 8388607.0;
                        put (out, (uint32_t) (int32_t) std::lround (std::max (-1.f, std::min (1.f, v)) * m), nBits / 8);
                    }
                }
            if (! out.empty())
            {
                // WAV kann hoechstens 4 GB
                if (dataBytes + out.size() > 0xFFFF0000u || std::fwrite (out.data(), 1, out.size(), f) != out.size()) { failed = true; active = false; break; }
                dataBytes += out.size(); frames = dataBytes / (uint64_t) (nBits / 4);
            }
            tail = t;
            // Kopf regelmaessig nachfuehren: nach einem Absturz bleibt die Datei lesbar
            if (++since >= 100) { since = 0; if (! header()) { failed = true; active = false; break; } }
            if (! more) break;
            std::this_thread::sleep_for (std::chrono::milliseconds (10));
        }
    }
    static void put (std::vector<uint8_t>& b, uint32_t v, int n) { for (int i = 0; i < n; ++i) b.push_back ((uint8_t) (v >> (8 * i))); }
    bool header()
    {
        std::vector<uint8_t> b; auto tag = [&] (const char* s) { b.insert (b.end(), s, s + 4); };
        const uint32_t block = (uint32_t) (nBits / 4), rate = (uint32_t) std::lround (sr), data = (uint32_t) dataBytes;
        tag ("RIFF"); put (b, 36 + data, 4); tag ("WAVE"); tag ("fmt "); put (b, 16, 4);
        put (b, nBits == 32 ? 3 : 1, 2); put (b, 2, 2); put (b, rate, 4); put (b, rate * block, 4); put (b, block, 2); put (b, (uint32_t) nBits, 2);
        tag ("data"); put (b, data, 4);
        return std::fseek (f, 0, SEEK_SET) == 0 && std::fwrite (b.data(), 1, b.size(), f) == b.size()
            && std::fseek (f, 0, SEEK_END) == 0 && std::fflush (f) == 0;
    }

    std::vector<float> ring = std::vector<float> (2 * N);
    std::atomic<uint64_t> head { 0 }, tail { 0 }, frames { 0 };
    std::atomic<bool> active { false }, overflow { false }, failed { false };
    std::atomic<float> pk { 0 };
    std::thread writer; std::FILE* f = nullptr; uint64_t dataBytes = 0; int nBits = 24; double sr = 48000; std::string file;
};
}
