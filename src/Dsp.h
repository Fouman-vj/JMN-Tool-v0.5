#pragma once
// Reines STL-DSP: Biquad nach RBJ-Cookbook und Delay-Line mit linearer Interpolation.
#include <vector>
#include <cmath>
#include <complex>
#include <algorithm>

namespace mp
{
struct Biquad
{
    enum Type { LowPass, HighPass, Peaking, LowShelf, HighShelf };
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1[2] = { 0, 0 }, z2[2] = { 0, 0 };

    // q ist linear (Web-Audio-Q in dB muss vorher umgerechnet werden); Shelf: q = 1/sqrt(2) entspricht Slope 1
    void set (Type t, double sr, double f, double q, double gainDb = 0)
    {
        f = std::clamp (f, 1.0, sr * 0.499);
        const double w0 = 2.0 * M_PI * f / sr, c = std::cos (w0), s = std::sin (w0), al = s / (2.0 * q);
        const double A = std::pow (10.0, gainDb / 40.0), be = 2.0 * std::sqrt (A) * al;
        double B0, B1, B2, A0, A1, A2;
        switch (t)
        {
            case LowPass:   B0 = (1 - c) / 2; B1 = 1 - c; B2 = B0; A0 = 1 + al; A1 = -2 * c; A2 = 1 - al; break;
            case HighPass:  B0 = (1 + c) / 2; B1 = -(1 + c); B2 = B0; A0 = 1 + al; A1 = -2 * c; A2 = 1 - al; break;
            case Peaking:   B0 = 1 + al * A; B1 = -2 * c; B2 = 1 - al * A; A0 = 1 + al / A; A1 = -2 * c; A2 = 1 - al / A; break;
            case LowShelf:
                B0 = A * ((A + 1) - (A - 1) * c + be); B1 = 2 * A * ((A - 1) - (A + 1) * c); B2 = A * ((A + 1) - (A - 1) * c - be);
                A0 = (A + 1) + (A - 1) * c + be; A1 = -2 * ((A - 1) + (A + 1) * c); A2 = (A + 1) + (A - 1) * c - be; break;
            default:
                B0 = A * ((A + 1) + (A - 1) * c + be); B1 = -2 * A * ((A - 1) + (A + 1) * c); B2 = A * ((A + 1) + (A - 1) * c - be);
                A0 = (A + 1) - (A - 1) * c + be; A1 = 2 * ((A - 1) - (A + 1) * c); A2 = (A + 1) - (A - 1) * c - be; break;
        }
        b0 = B0 / A0; b1 = B1 / A0; b2 = B2 / A0; a1 = A1 / A0; a2 = A2 / A0;
    }

    inline float process (int ch, float xf) noexcept
    {
        const double x = xf, y = b0 * x + z1[ch];
        z1[ch] = b1 * x - a1 * y + z2[ch];
        z2[ch] = b2 * x - a2 * y;
        return (float) y;
    }

    double magnitude (double f, double sr) const
    {
        const double w = 2.0 * M_PI * f / sr;
        const std::complex<double> e1 = std::polar (1.0, -w), e2 = std::polar (1.0, -2 * w);
        return std::abs ((b0 + b1 * e1 + b2 * e2) / (1.0 + a1 * e1 + a2 * e2));
    }
    void clear() { z1[0] = z1[1] = z2[0] = z2[1] = 0; }
};

struct DelayLine
{
    std::vector<float> b[2];
    int n = 0, w = 0;
    void prepare (int maxSamples) { n = maxSamples + 4; for (auto& v : b) v.assign ((size_t) n, 0.f); w = 0; }
    void clear() { for (auto& v : b) std::fill (v.begin(), v.end(), 0.f); }
    inline float read (int ch, double d) const noexcept
    {
        double rp = w - std::max (1.0, d);
        while (rp < 0) rp += n;
        const int i0 = (int) rp; const double f = rp - i0; int i1 = i0 + 1; if (i1 >= n) i1 -= n;
        return (float) (b[ch][(size_t) i0] * (1 - f) + b[ch][(size_t) i1] * f);
    }
    inline void write (int ch, float x) noexcept { b[ch][(size_t) w] = x; }
    inline void advance() noexcept { if (++w >= n) w = 0; }
};
}
