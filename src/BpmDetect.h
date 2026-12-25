#pragma once
// Port von detectBpm(): Onset-Hüllkurve (Tief/Hoch), Autokorrelation, Kamm-Auswertung. Reines STL.
#include <vector>
#include <cmath>
#include <algorithm>

namespace mp
{
struct BpmResult { bool ok = false; double bpm = 0, conf = 0; };

inline BpmResult detectBpm (const float* c0, const float* c1, int n, double sr)
{
    const int segLen = (int) std::min<double> (n, std::floor (sr * 60)), st = (n - segLen) / 2;
    if (segLen < sr * 4) return {};
    const int hop = std::max (1, (int) std::floor (sr / 200 + 0.5)), nf = segLen / hop;
    const double rate = sr / hop;
    std::vector<float> eL ((size_t) nf), eH ((size_t) nf);
    const double a = 1 - std::exp (-2 * M_PI * 180 / sr);
    double y = 0, mL = 0, mH = 0;
    for (int f = 0; f < nf; ++f)
    {
        double l = 0, h = 0; const int s0 = st + f * hop;
        for (int i = 0; i < hop; ++i)
        {
            const double x = c1 ? (c0[s0 + i] + c1[s0 + i]) * .5 : c0[s0 + i];
            y += a * (x - y); const double hh = x - y; l += y * y; h += hh * hh;
        }
        eL[(size_t) f] = (float) (l / hop); eH[(size_t) f] = (float) (h / hop);
        mL = std::max (mL, (double) eL[(size_t) f]); mH = std::max (mH, (double) eH[(size_t) f]);
    }
    if (mL < 1e-10 && mH < 1e-10) return {};
    std::vector<float> on ((size_t) nf, 0.f), env ((size_t) nf);
    double pL = 0, pH = 0;
    for (int f = 0; f < nf; ++f)
    {
        const double cl = std::log (1 + 1000 * eL[(size_t) f] / (mL > 0 ? mL : 1)), ch = std::log (1 + 1000 * eH[(size_t) f] / (mH > 0 ? mH : 1));
        if (f > 0) on[(size_t) f] = (float) (std::max (0.0, cl - pL) + std::max (0.0, ch - pH));
        pL = cl; pH = ch;
    }
    const int w = (int) std::floor (rate * .5 + 0.5);
    std::vector<double> cs ((size_t) nf + 1, 0.0);
    for (int f = 0; f < nf; ++f) cs[(size_t) f + 1] = cs[(size_t) f] + on[(size_t) f];
    double mean = 0;
    for (int f = 0; f < nf; ++f)
    {
        const int a0 = std::max (0, f - w), b0 = std::min (nf, f + w + 1);
        env[(size_t) f] = (float) std::max (0.0, on[(size_t) f] - (cs[(size_t) b0] - cs[(size_t) a0]) / (b0 - a0));
        mean += env[(size_t) f];
    }
    mean /= nf;
    for (auto& e : env) e -= (float) mean;

    const double bMin = 70, bMax = 180, Pmax = 60 / bMin * rate;
    const int M = (int) std::min (4.0, std::floor (nf / 2 / Pmax));
    if (M < 2) return {};
    const int L = (int) std::ceil (M * Pmax) + 2;
    std::vector<float> acf ((size_t) L + 2);
    for (int l = 0; l <= L + 1; ++l)
    {
        double s = 0; for (int k = 0; k + l < nf; ++k) s += env[(size_t) k] * env[(size_t) (k + l)];
        acf[(size_t) l] = (float) (s / (nf - l));
    }
    if (! (acf[0] > 0)) return {};
    const float a0v = acf[0]; for (auto& v : acf) v /= a0v;
    auto get = [&] (double x) { const int i = (int) x; const double f = x - i; return acf[(size_t) i] * (1 - f) + acf[(size_t) i + 1] * f; };
    std::vector<double> bs, sc; double sum = 0; int cnt = 0;
    for (int i = 0; i <= 1100; ++i)
    {
        const double b = bMin + i * .1, P = 60 / b * rate; double s = 0;
        for (int m = 1; m <= M; ++m) s += get (m * P) * (m == 1 ? 1.5 : 1);
        s = s / (M + .5) * std::exp (-.5 * std::pow (std::log2 (b / 125), 2));
        bs.push_back (b); sc.push_back (s); if (s > 0) { sum += s; ++cnt; }
    }
    size_t bi = 0; for (size_t i = 1; i < sc.size(); ++i) if (sc[i] > sc[bi]) bi = i;
    if (! (sc[bi] > 0)) return {};
    double bpm = bs[bi];
    if (bi > 0 && bi < sc.size() - 1)
    {
        const double y0 = sc[bi - 1], y1 = sc[bi], y2 = sc[bi + 1], d = y0 - 2 * y1 + y2;
        if (d < 0) bpm += std::clamp (.5 * (y0 - y2) / d, -1.0, 1.0) * .1;
    }
    const double r = std::floor (bpm + .5);
    bpm = std::abs (bpm - r) < .12 ? r : std::floor (bpm * 10 + .5) / 10;
    return { true, bpm, cnt ? sc[bi] / (sum / cnt) : 0 };
}
}
