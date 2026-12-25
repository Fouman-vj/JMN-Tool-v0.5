#pragma once
// Bildeffekte aus VJ.h (Emission, Glitch, Distortion + Punch, Trails + Feedback) auf RGBA-Bildern im Speicher.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <thread>
#include <vector>

namespace vj
{
struct Pic
{
    int w = 0, h = 0; std::vector<unsigned char> px;   // RGBA, Zeile 0 = oben
    void resize (int nw, int nh) { w = nw; h = nh; px.resize ((size_t) nw * (size_t) nh * 4); }
    unsigned char* at (int x, int y) { return px.data() + ((size_t) y * (size_t) w + (size_t) x) * 4; }
    const unsigned char* at (int x, int y) const { return px.data() + ((size_t) y * (size_t) w + (size_t) x) * 4; }
    bool empty() const { return px.empty(); }
};

template <typename Fn>
inline void parallelRows (int n, Fn&& fn)
{
    const int cores = (int) std::thread::hardware_concurrency(), parts = std::max (1, std::min (cores - 1, n / 16));
    if (parts < 2) { fn (0, n); return; }
    std::vector<std::thread> threads; threads.reserve ((size_t) parts - 1);
    for (int i = 1; i < parts; ++i) threads.emplace_back ([&fn, n, parts, i] { fn (n * i / parts, n * (i + 1) / parts); });
    fn (0, n / parts);
    for (auto& t : threads) t.join();
}

inline float clamp01 (float v) { return std::max (0.f, std::min (1.f, v)); }

inline void boxBlur (const std::vector<float>& in, std::vector<float>& out, int w, int h, int rad, bool horiz)
{
    const int len = horiz ? w : h, lines = horiz ? h : w;
    const size_t step = horiz ? 3 : (size_t) w * 3, lineStep = horiz ? (size_t) w * 3 : 3;
    const float inv = 1.f / (float) (2 * rad + 1);
    parallelRows (lines, [&] (int from, int to)
    {
        for (int l = from; l < to; ++l)
        {
            const float* p = in.data() + (size_t) l * lineStep; float* o = out.data() + (size_t) l * lineStep;
            for (int c = 0; c < 3; ++c)
            {
                float sum = 0.f; for (int i = -rad; i <= rad; ++i) sum += p[(size_t) std::clamp (i, 0, len - 1) * step + (size_t) c];
                for (int i = 0; i < len; ++i)
                {
                    o[(size_t) i * step + (size_t) c] = sum * inv;
                    sum += p[(size_t) std::clamp (i + rad + 1, 0, len - 1) * step + (size_t) c] - p[(size_t) std::clamp (i - rad, 0, len - 1) * step + (size_t) c];
                }
            }
        }
    });
}

inline void applyBloom (Pic& img, float amount, float bass)
{
    const int w = img.w, h = img.h; if (w < 8 || h < 8) return;
    const int sw = std::max (2, w / 4), sh = std::max (2, h / 4);
    std::vector<float> A ((size_t) sw * (size_t) sh * 3, 0.f), B (A.size(), 0.f), rowLum ((size_t) sh, 0.f);
    parallelRows (sh, [&] (int from, int to)
    {
        for (int y = from; y < to; ++y)
        {
            const int y0 = y * h / sh, y1 = std::max (y0 + 1, (y + 1) * h / sh);
            for (int x = 0; x < sw; ++x)
            {
                const int x0 = x * w / sw, x1 = std::max (x0 + 1, (x + 1) * w / sw);
                float c[3] {};
                for (int yy = y0; yy < y1; ++yy) for (int xx = x0; xx < x1; ++xx) { const auto* p = img.at (xx, yy); for (int k = 0; k < 3; ++k) c[k] += (float) p[k]; }
                const float n = (float) ((y1 - y0) * (x1 - x0)) * 255.f; for (float& v : c) v /= n;
                rowLum[(size_t) y] += .2126f * c[0] + .7152f * c[1] + .0722f * c[2];
                std::copy_n (c, 3, A.data() + ((size_t) y * (size_t) sw + (size_t) x) * 3);
            }
        }
    });
    float sumLum = 0.f; for (float v : rowLum) sumLum += v;
    const float thr = std::clamp (sumLum / (float) (sw * sh) + .18f, .3f, .85f), width = std::max (.15f, 1.f - thr);
    for (size_t i = 0; i < A.size(); i += 3)
    {
        const float lum = .2126f * A[i] + .7152f * A[i + 1] + .0722f * A[i + 2], t = clamp01 ((lum - thr) / width), k = t * t * (3.f - 2.f * t);
        A[i] *= k; A[i + 1] *= k; A[i + 2] *= k;
    }
    const int rad = std::max (2, sw / 40);
    boxBlur (A, B, sw, sh, rad, true); boxBlur (B, A, sw, sh, rad, false);
    boxBlur (A, B, sw, sh, rad, true); boxBlur (B, A, sw, sh, rad, false);
    const float gain = clamp01 (amount) * 1.5f * (1.f + .6f * clamp01 (bass));
    parallelRows (h, [&] (int from, int to)
    {
        for (int y = from; y < to; ++y)
        {
            const float fy0 = std::clamp (((float) y + .5f) * (float) sh / (float) h - .5f, 0.f, (float) (sh - 1) - .001f); const int iy = (int) fy0; const float fy = fy0 - (float) iy;
            const float* r0 = A.data() + (size_t) iy * (size_t) sw * 3; const float* r1 = r0 + (size_t) sw * 3;
            for (int x = 0; x < w; ++x)
            {
                const float fx0 = std::clamp (((float) x + .5f) * (float) sw / (float) w - .5f, 0.f, (float) (sw - 1) - .001f); const int ix = (int) fx0; const float fx = fx0 - (float) ix;
                const float *q00 = r0 + (size_t) ix * 3, *q10 = q00 + 3, *q01 = r1 + (size_t) ix * 3, *q11 = q01 + 3;
                auto* px = img.at (x, y);
                for (int c = 0; c < 3; ++c)
                {
                    const float glow = clamp01 (((q00[c] * (1.f - fx) + q10[c] * fx) * (1.f - fy) + (q01[c] * (1.f - fx) + q11[c] * fx) * fy) * gain);
                    px[c] = (unsigned char) (255.f * (1.f - (1.f - (float) px[c] / 255.f) * (1.f - glow)) + .5f);
                }
            }
        }
    });
}

inline void applyGlitch (Pic& img, float amt, double t, float bass)
{
    const int w = img.w, h = img.h; if (w < 2 || h < 2) return;
    const std::uint32_t step = (std::uint32_t) (std::int64_t) std::floor (t * 12.0);
    const int bandH = std::max (2, h / 28);
    const float push = 1.f + .8f * clamp01 (bass);
    auto rnd = [] (std::uint32_t x) { x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; x ^= x >> 16; return (float) (x & 0xffffff) / (float) 0x1000000; };
    parallelRows (h, [&] (int from, int to)
    {
        std::vector<unsigned char> row ((size_t) w * 4);
        for (int y = from; y < to; ++y)
        {
            const std::uint32_t id = step * 977u + (std::uint32_t) (y / bandH) * 7919u;
            const bool torn = rnd (id) < .1f + .5f * amt;
            const int shift = torn ? (int) std::lround ((rnd (id + 1u) - .5f) * .3f * amt * push * (float) w) : 0;
            const int split = (int) std::lround (amt * push * (float) w * (torn ? .018f : .004f));
            std::copy_n (img.at (0, y), row.size(), row.data());
            auto src = [&] (int x) { return row.data() + (size_t) (((x % w) + w) % w) * 4; };
            for (int x = 0; x < w; ++x) { auto* o = img.at (x, y); o[0] = src (x + shift + split)[0]; o[1] = src (x + shift)[1]; o[2] = src (x + shift - split)[2]; }
        }
    });
}

inline void applyEcho (Pic& img, Pic& mem, float trail, float feed)
{
    const int w = img.w, h = img.h; if (w < 2 || h < 2) return;
    if (mem.w != w || mem.h != h) { mem = img; return; }
    const Pic prev = mem;
    const int kt = trail > .005f ? (int) std::lround (256.f * (.6f + .37f * trail)) : 0;
    const int kf = feed > .005f ? (int) std::lround (256.f * (.55f + .4f * feed)) : 0;
    const float zoom = 1.f / (1.f + .015f + .05f * feed), ang = .025f * feed, ca = std::cos (ang) * zoom, sa = std::sin (ang) * zoom;
    const float cx = .5f * (float) (w - 1), cy = .5f * (float) (h - 1);
    parallelRows (h, [&] (int from, int to)
    {
        for (int y = from; y < to; ++y)
            for (int x = 0; x < w; ++x)
            {
                auto* out = img.at (x, y); const auto* a = prev.at (x, y);
                const float dx = (float) x - cx, dy = (float) y - cy;
                const auto* b = prev.at (std::clamp ((int) (cx + dx * ca - dy * sa + .5f), 0, w - 1), std::clamp ((int) (cy + dx * sa + dy * ca + .5f), 0, h - 1));
                for (int c = 0; c < 3; ++c) out[c] = (unsigned char) std::max ({ (int) out[c], (a[c] * kt) >> 8, (b[c] * kf) >> 8 });
                std::copy_n (out, 4, mem.at (x, y));
            }
    });
}

// Dunkelster und hellster Ton (1 % / 99 %) fuer Punch
inline void measureLevels (const Pic& img, float& lo, float& hi)
{
    int hist[256] = {}; int n = 0;
    for (int y = 0; y < img.h; y += 3) for (int x = 0; x < img.w; x += 3) { const auto* p = img.at (x, y); ++hist[(54 * p[0] + 183 * p[1] + 19 * p[2]) >> 8]; ++n; }
    if (n < 1) { lo = 0.f; hi = 1.f; return; }
    auto pct = [&] (float q) { const int target = (int) (q * (float) n); int acc = 0; for (int i = 0; i < 256; ++i) { acc += hist[i]; if (acc > target) return (float) i / 255.f; } return 1.f; };
    lo = pct (.01f); hi = pct (.99f);
    if (hi - lo < .2f) { const float m = .5f * (lo + hi); lo = m - .1f; hi = m + .1f; }
}

// Distortion (Bauch + zwei Wellen) und Punch (Tonwerte, S-Kurve, Saettigung) in einem Durchgang
inline void applyLookFx (const Pic& src, Pic& dst, float dist, float punch, float lo, float hi, double t, float bass)
{
    const int w = src.w, h = src.h; if (w < 2 || h < 2) return;
    dst.resize (w, h);
    std::array<unsigned char, 256> lut {};
    for (int i = 0; i < 256; ++i)
    {
        float c = (float) i / 255.f;
        if (punch > .005f)
        {
            const float st = clamp01 ((c - lo) / std::max (.05f, hi - lo));
            float v = c + (st - c) * punch; v += (v * v * (3.f - 2.f * v) - v) * .35f * punch; c = clamp01 (v);
        }
        lut[(size_t) i] = (unsigned char) std::lround (c * 255.f);
    }
    const bool warp = dist > .005f;
    const float satK = 1.f + .9f * punch;
    const float cx = .5f * (float) (w - 1), cy = .5f * (float) (h - 1), mn = (float) std::min (w, h);
    const float amp = dist * .045f * mn * (1.f + .8f * clamp01 (bass)), k = .35f * dist;
    const float ph1 = (float) std::fmod (t * 1.9, 6.2831853), ph2 = (float) std::fmod (t * 1.4, 6.2831853);
    std::vector<float> dxRow ((size_t) h, 0.f), dyCol ((size_t) w, 0.f);
    if (warp)
    {
        for (int y = 0; y < h; ++y) dxRow[(size_t) y] = amp * std::sin ((float) y / (float) h * 6.2831853f * 3.f + ph1);
        for (int x = 0; x < w; ++x) dyCol[(size_t) x] = amp * std::sin ((float) x / (float) w * 6.2831853f * 2.f + ph2);
    }
    const float ihx = 1.f / std::max (1.f, cx), ihy = 1.f / std::max (1.f, cy), maxX = (float) (w - 1) - .001f, maxY = (float) (h - 1) - .001f;
    parallelRows (h, [&] (int from, int to)
    {
        for (int y = from; y < to; ++y)
        {
            const float ny = ((float) y - cy) * ihy;
            for (int x = 0; x < w; ++x)
            {
                int c[3];
                if (! warp) { const auto* p = src.at (x, y); c[0] = p[0]; c[1] = p[1]; c[2] = p[2]; }
                else
                {
                    const float nx = ((float) x - cx) * ihx, r2 = std::min (1.f, .5f * (nx * nx + ny * ny)), f = 1.f - k * (1.f - r2);
                    const float sx = std::clamp (cx + ((float) x - cx) * f + dxRow[(size_t) y], 0.f, maxX), sy = std::clamp (cy + ((float) y - cy) * f + dyCol[(size_t) x], 0.f, maxY);
                    const int ix = (int) sx, iy = (int) sy, fx = (int) ((sx - (float) ix) * 256.f), fy = (int) ((sy - (float) iy) * 256.f);
                    const auto *a = src.at (ix, iy), *b = src.at (ix + 1, iy), *d = src.at (ix, iy + 1), *e = src.at (ix + 1, iy + 1);
                    for (int i = 0; i < 3; ++i) c[i] = ((a[i] * (256 - fx) + b[i] * fx) * (256 - fy) + (d[i] * (256 - fx) + e[i] * fx) * fy) >> 16;
                }
                float r = (float) lut[(size_t) c[0]], g = (float) lut[(size_t) c[1]], b = (float) lut[(size_t) c[2]];
                if (satK > 1.001f) { const float l = .2126f * r + .7152f * g + .0722f * b; r = l + (r - l) * satK; g = l + (g - l) * satK; b = l + (b - l) * satK; }
                auto* o = dst.at (x, y);
                o[0] = (unsigned char) std::clamp (r + .5f, 0.f, 255.f); o[1] = (unsigned char) std::clamp (g + .5f, 0.f, 255.f); o[2] = (unsigned char) std::clamp (b + .5f, 0.f, 255.f); o[3] = 255;
            }
        }
    });
}
}
