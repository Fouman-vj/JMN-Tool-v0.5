#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace mp
{
// Wellenform-Pyramide: je Zelle Min/Max, Tief/Mitten/Höhen-Spitzen und Quadratsumme (Port von pyr())
struct PeakLevel { int bs = 0; std::vector<float> mn, mx, bl, bm, bh, sq; };

struct PeakPyramid
{
    std::vector<PeakLevel> lv;
    float peak = 0, nl = 1, nm = 1, nh = 1;

    void build (const float* c0, const float* c1, int len, double sr)
    {
        const int bs = 32, n = (len + bs - 1) / bs;
        PeakLevel L0; L0.bs = bs;
        for (auto* v : { &L0.mn, &L0.mx, &L0.bl, &L0.bm, &L0.bh, &L0.sq }) v->assign ((size_t) n, 0.f);
        const double a1 = 1 - std::exp (-6.283185307179586 * 250 / sr), a2 = 1 - std::exp (-6.283185307179586 * 3000 / sr);
        double l1 = 0, l2 = 0, m1 = 0, m2 = 0;
        for (int i = 0; i < n; ++i)
        {
            double lo = 1, hi = -1, pl = 0, pm = 0, ph = 0, ss = 0; const int j0 = i * bs, e = std::min (len, j0 + bs);
            for (int j = j0; j < e; ++j)
            {
                const double x = c1 ? (c0[j] + c1[j]) * .5 : c0[j];
                l1 += a1 * (x - l1); l2 += a1 * (l1 - l2); m1 += a2 * (x - m1); m2 += a2 * (m1 - m2);
                const double A = std::abs (l2), B = std::abs (m2 - l2), C = std::abs (x - m2);
                lo = std::min (lo, x); hi = std::max (hi, x); pl = std::max (pl, A); pm = std::max (pm, B); ph = std::max (ph, C); ss += x * x;
            }
            const size_t k = (size_t) i;
            L0.mn[k] = (float) lo; L0.mx[k] = (float) hi; L0.bl[k] = (float) pl; L0.bm[k] = (float) pm; L0.bh[k] = (float) ph;
            L0.sq[k] = (float) (ss / std::max (1, e - j0));
        }
        lv.clear(); lv.push_back (std::move (L0));
        for (int k = 0; k < 3; ++k)
        {
            const auto& p = lv.back(); const int m = ((int) p.mn.size() + 7) / 8;
            PeakLevel o; o.bs = p.bs * 8;
            for (auto* v : { &o.mn, &o.mx, &o.bl, &o.bm, &o.bh, &o.sq }) v->assign ((size_t) m, 0.f);
            for (int i = 0; i < m; ++i)
            {
                const int j0 = i * 8, e = std::min ((int) p.mn.size(), j0 + 8);
                float lo = 1, hi = -1, a = 0, b = 0, c = 0, s = 0;
                for (int j = j0; j < e; ++j)
                {
                    const size_t q = (size_t) j;
                    lo = std::min (lo, p.mn[q]); hi = std::max (hi, p.mx[q]); a = std::max (a, p.bl[q]); b = std::max (b, p.bm[q]); c = std::max (c, p.bh[q]); s += p.sq[q];
                }
                const size_t q = (size_t) i;
                o.mn[q] = lo; o.mx[q] = hi; o.bl[q] = a; o.bm[q] = b; o.bh[q] = c; o.sq[q] = s / (float) (e - j0);
            }
            lv.push_back (std::move (o));
        }
        const auto& q = lv[3]; float pk = 0, pl = 1e-6f, pm = 1e-6f, ph = 1e-6f;
        for (size_t i = 0; i < q.mn.size(); ++i)
        {
            pk = std::max ({ pk, -q.mn[i], q.mx[i] }); pl = std::max (pl, q.bl[i]); pm = std::max (pm, q.bm[i]); ph = std::max (ph, q.bh[i]);
        }
        peak = pk; nl = 1 / pl; nm = 1 / pm; nh = 1 / ph;
    }
};

// Unveränderliche Audiodaten einer Spur (Audio-Thread und UI lesen gemeinsam)
struct TrackData
{
    using Ptr = std::shared_ptr<TrackData>;
    std::vector<float> ch[2];   // immer 2 Kanäle, gleich lang
    double sr = 44100, length = 0;
    std::string name;
    PeakPyramid peaks;
    int numSamples() const { return (int) ch[0].size(); }
};
}
