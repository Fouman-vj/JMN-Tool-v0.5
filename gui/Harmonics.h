#pragma once
// Live-Obertonanalyse des eigenen Ausgangs: Grundton und Obertongehalt fuer die VJ-Wolke.
// feed() laeuft im Audio-Thread (ohne Sperren), analyse() einmal pro Bild in der Oberflaeche.
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <complex>
#include <vector>

struct Harmonics
{
    static constexpr int N = 8192, M = 2 * N;
    struct Result { float f0 = 0, rich = 0, conf = 0; };   // Hz, Obertonanteil 0..1, Deutlichkeit 0..1

    void feed (const float* stereo, int n, unsigned rate) noexcept
    {
        int p = pos.load();
        for (int i = 0; i < n; ++i) { ring[(size_t) p].store (.5f * (stereo[2 * i] + stereo[2 * i + 1])); p = (p + 1) % M; }
        pos.store (p); sr.store (rate);
    }

    Result analyse()
    {
        constexpr float twoPi = 6.2831853f;
        const int start = (pos.load() - N + M) % M;
        float energy = 0;
        for (int i = 0; i < N; ++i)
        {
            const float x = ring[(size_t) ((start + i) % M)].load();
            energy += x * x;
            f[(size_t) i] = x * (.5f - .5f * std::cos (twoPi * (float) i / N));
        }
        if (std::sqrt (energy / N) < .003f) return {};   // Stille

        for (int i = 1, j = 0; i < N; ++i)
        {
            int bit = N >> 1; for (; j & bit; bit >>= 1) j ^= bit; j ^= bit;
            if (i < j) std::swap (f[(size_t) i], f[(size_t) j]);
        }
        for (int len = 2; len <= N; len <<= 1)
        {
            const auto wl = std::polar (1.f, -twoPi / (float) len);
            for (int i = 0; i < N; i += len)
            {
                std::complex<float> tw (1.f, 0.f);
                for (int j = 0; j < len / 2; ++j, tw *= wl)
                { const auto u = f[(size_t) (i + j)], v = f[(size_t) (i + j + len / 2)] * tw; f[(size_t) (i + j)] = u + v; f[(size_t) (i + j + len / 2)] = u - v; }
            }
        }
        float top = 0;
        for (int i = 0; i < N / 2; ++i) { mag[(size_t) i] = std::abs (f[(size_t) i]); top = std::max (top, mag[(size_t) i]); }

        const float bin = (float) sr.load() / N;
        const auto at = [this, bin] (float hz)   // staerkster Wert rund um die Frequenz
        {
            const int c = (int) std::lround (hz / bin);
            if (c < 1 || c >= N / 2 - 1) return 0.f;
            return std::max ({ mag[(size_t) c - 1], mag[(size_t) c], mag[(size_t) c + 1] });
        };
        // Grundton: Summe aus f, 2f ... 5f; der Grundton selbst muss hoerbar sein (sonst Oktavfehler)
        float best = 0, f0 = 0;
        for (float hz = 40.f; hz < 1000.f; hz *= 1.0145453f)   // Viertel-Halbton-Schritte
        {
            if (at (hz) < .15f * top) continue;
            float s = 0, w = 1;
            for (int h = 1; h <= 5; ++h, w *= .8f) s += w * at (hz * (float) h);
            if (s > best) { best = s; f0 = hz; }
        }
        if (f0 <= 0) return {};
        // auf die Spitze nachfuehren und zwischen den FFT-Stuetzstellen interpolieren
        int k = std::clamp ((int) std::lround (f0 / bin), 2, N / 2 - 3);
        while (k < N / 2 - 3 && mag[(size_t) k + 1] > mag[(size_t) k]) ++k;
        while (k > 2 && mag[(size_t) k - 1] > mag[(size_t) k]) --k;
        const float l = mag[(size_t) k - 1], m = mag[(size_t) k], r = mag[(size_t) k + 1], d = l - 2.f * m + r;
        f0 = ((float) k + (d < 0.f ? .5f * (l - r) / d : 0.f)) * bin;
        float all = 0, over = 0;
        for (int h = 1; h <= 8; ++h) { const float v = at (f0 * (float) h); all += v; if (h > 1) over += v; }
        return { f0, over / std::max (1e-9f, all), std::min (1.f, best / (1.5f * top)) };
    }

private:
    std::array<std::atomic<float>, M> ring {};
    std::atomic<int> pos { 0 };
    std::atomic<unsigned> sr { 48000 };
    std::vector<std::complex<float>> f = std::vector<std::complex<float>> (N);
    std::vector<float> mag = std::vector<float> (N / 2);
};
