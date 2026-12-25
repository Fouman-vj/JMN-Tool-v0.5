#pragma once
// Live-Eingang (Elektron Model:Cycles ueber USB) in den Master: hoerbar, in der Aufnahme, Space und VJ reagieren.
#include "miniaudio.h"
#include <atomic>
#include <cstring>
#include <string>
#include <vector>

namespace mp
{
class LineIn
{
public:
    std::atomic<float> level { .8f };
    ~LineIn() { close(); }
    bool isOpen() const { return open_; }
    const std::string& error() const { return problem; }

    // Aufnahmegeraet, dessen Name "match" enthaelt. Nicht im Audio-Thread aufrufen.
    bool open (const char* match, int sampleRate)
    {
        close();
        if (ma_context_init (nullptr, 0, nullptr, &ctx) != MA_SUCCESS) { problem = "No audio system"; return false; }
        hasCtx = true;
        ma_device_info* in = nullptr; ma_uint32 n = 0;
        ma_context_get_devices (&ctx, nullptr, nullptr, &in, &n);
        const ma_device_id* id = nullptr;
        for (ma_uint32 i = 0; i < n && ! id; ++i) if (std::strstr (in[i].name, match)) id = &in[i].id;
        if (! id) { problem = std::string (match) + " not found"; close(); return false; }
        ma_device_config c = ma_device_config_init (ma_device_type_capture);
        c.capture.pDeviceID = id; c.capture.format = ma_format_f32; c.capture.channels = 2;
        c.sampleRate = (ma_uint32) sampleRate; c.periodSizeInFrames = 256;
        c.dataCallback = callback; c.pUserData = this;
        if (ma_device_init (&ctx, &c, &dev) != MA_SUCCESS) { problem = "Cannot open input"; close(); return false; }
        hasDev = true; written = 0; readPos = 0;
        if (ma_device_start (&dev) != MA_SUCCESS) { problem = "Cannot start input"; close(); return false; }
        open_ = true; problem.clear(); return true;
    }
    void close()
    {
        open_ = false;
        if (hasDev) { ma_device_uninit (&dev); hasDev = false; }
        if (hasCtx) { ma_context_uninit (&ctx); hasCtx = false; }
    }

    // Audio-Thread der Ausgabe
    void mixInto (float* l, float* r, int n) noexcept
    {
        if (! open_) return;
        const size_t w = written.load();
        if (w < readPos) readPos = w;                          // neu geoeffnet
        if (w - readPos > 4096) readPos = w - 1024;            // Rueckstand kappen, damit nichts nachhinkt
        const float g = level.load();
        for (int i = 0; i < n && readPos < w; ++i, ++readPos)
        {
            const size_t j = (readPos & (N - 1)) * 2;
            l[i] += buf[j] * g; r[i] += buf[j + 1] * g;
        }
    }

private:
    static constexpr size_t N = 1 << 14;
    static void callback (ma_device* d, void*, const void* in, ma_uint32 n)
    {
        auto& self = *static_cast<LineIn*> (d->pUserData);
        const float* s = static_cast<const float*> (in);
        size_t w = self.written.load();
        for (ma_uint32 i = 0; i < n; ++i, ++w)
        {
            const size_t j = (w & (N - 1)) * 2;
            self.buf[j] = s[2 * i]; self.buf[j + 1] = s[2 * i + 1];
        }
        self.written = w;
    }
    std::vector<float> buf = std::vector<float> (N * 2);
    std::atomic<size_t> written { 0 }; size_t readPos = 0;
    std::atomic<bool> open_ { false };
    ma_context ctx {}; ma_device dev {}; bool hasCtx = false, hasDev = false;
    std::string problem;
};
}
