#pragma once
// Zeichenhilfen der Raumansicht: Farben, weiche Scheiben, drehende 3D-Koerper (aus FusedBodies.h) und Master-Verlauf (aus MasterScope.h)
#include "Engine.h"
#include "imgui.h"
#include "MasterPathGeo.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace mp { namespace rd
{
struct Col { float r, g, b; };
inline ImU32 u32 (Col c, float a = 1.f)
{
    auto q = [] (float v) { return (int) (std::max (0.f, std::min (1.f, v)) * 255.f + .5f); };
    return IM_COL32 (q (c.r), q (c.g), q (c.b), q (a));
}
inline Col mix (Col a, Col b, float t) { return { a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t }; }
inline Col bright (Col c, float k) { const float f = 1.f / (1.f + k); return { 1 - f * (1 - c.r), 1 - f * (1 - c.g), 1 - f * (1 - c.b) }; }
inline Col dark (Col c, float k) { const float f = 1.f / (1.f + k); return { c.r * f, c.g * f, c.b * f }; }
inline Col hsv (float h, float s, float v) { Col c; ImGui::ColorConvertHSVtoRGB (h, s, v, c.r, c.g, c.b); return c; }
inline Col roomColour (int i) { return hsv (std::fmod (i / (float) kTracks, 1.f), .62f, .95f); }

static const Col kBg { .055f, .063f, .082f }, kWell { .035f, .040f, .055f }, kPanel { .16f, .19f, .26f }, kGrid { .55f, .62f, .75f },
                 kInk { .91f, .93f, .96f }, kDim { .55f, .59f, .67f }, kAccent { .35f, .72f, 1.f }, kOk { .25f, .78f, .42f }, kWarn { .95f, .80f, .25f },
                 kClip { 1.f, .25f, .22f }, kMaster { .35f, .85f, .55f };

// Ohne VtxOffset (z. B. beim OpenGL2-Backend) fasst eine Zeichenliste nur 65535 Ecken: dann lieber etwas weglassen als abstuerzen
inline bool fits (ImDrawList* g, int verts)
{
    if (ImGui::GetIO().BackendFlags & ImGuiBackendFlags_RendererHasVtxOffset) return true;
    return g->VtxBuffer.Size + verts < 48000;   // Rest bleibt fuer Text, Tabelle und Knoepfe
}

inline void quad (ImDrawList* g, ImVec2 a, ImVec2 b, ImVec2 c, ImVec2 d, ImU32 ca, ImU32 cb, ImU32 cc, ImU32 cd)
{
    if (! fits (g, 4)) return;
    const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
    g->PrimReserve (6, 4);
    const ImDrawIdx i = (ImDrawIdx) g->_VtxCurrentIdx;
    for (int k : { 0, 1, 2, 0, 2, 3 }) g->PrimWriteIdx ((ImDrawIdx) (i + k));
    g->PrimWriteVtx (a, uv, ca); g->PrimWriteVtx (b, uv, cb); g->PrimWriteVtx (c, uv, cc); g->PrimWriteVtx (d, uv, cd);
}

// weiche Scheibe: Mitte a0, bei Radius r*mid a1, am Rand 0. squash < 1 = flachgedrueckt (Schatten am Boden)
inline void softDisc (ImDrawList* g, ImVec2 c, float r, Col col, float a0, float a1, float mid = .6f, float squash = 1.f)
{
    constexpr int N = 24;
    if (r < .5f || ! fits (g, 1 + 2 * N)) return;
    const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
    g->PrimReserve (N * 9, 1 + 2 * N);
    const unsigned base = g->_VtxCurrentIdx;
    for (int k = 0; k < N; ++k)
    {
        const int j = (k + 1) % N;
        const unsigned m0 = base + 1 + k, m1 = base + 1 + j, o0 = base + 1 + N + k, o1 = base + 1 + N + j;
        for (unsigned x : { base, m0, m1, m0, o0, o1, m0, o1, m1 }) g->PrimWriteIdx ((ImDrawIdx) x);
    }
    g->PrimWriteVtx (c, uv, u32 (col, a0));
    for (int ring = 0; ring < 2; ++ring)
        for (int k = 0; k < N; ++k)
        {
            const float t = 6.2831853f * k / N, rr = ring == 0 ? r * mid : r;
            g->PrimWriteVtx ({ c.x + rr * std::cos (t), c.y + rr * std::sin (t) * squash }, uv, u32 (col, ring == 0 ? a1 : 0.f));
        }
}

inline void text (ImDrawList* g, float size, ImVec2 p, ImU32 c, const std::string& s) { g->AddText (ImGui::GetFont(), size, p, c, s.c_str()); }
inline ImVec2 textSize (float size, const std::string& s) { return ImGui::GetFont()->CalcTextSizeA (size, 1e9f, 0.f, s.c_str()); }
inline void textC (ImDrawList* g, float size, float cx, float cy, ImU32 c, const std::string& s) { const ImVec2 t = textSize (size, s); text (g, size, { std::floor (cx - t.x / 2), std::floor (cy - t.y / 2) }, c, s); }

inline std::string dbText (float lin) { if (lin < 1e-4f) return "-inf"; char b[16]; std::snprintf (b, sizeof b, "%.1f", 20.f * std::log10 (lin)); return b; }
inline std::string timeText (double s) { char b[24]; const int t = (int) std::max (0.0, s); std::snprintf (b, sizeof b, "%d:%02d", t / 60, t % 60); return b; }
inline float levelToUnit (float lin) { if (lin < 1e-4f) return 0.f; return std::max (0.f, std::min (1.f, (20.f * std::log10 (lin) + 48.f) / 48.f)); }

// ------------------------------------------------------------------------------------------------ drehende Koerper
// Geometrie und Drehung wie FusedBodies.h: je Spur zwei halbe Grundkoerper, weich verschmolzen. Gezeichnet als Dreiecke (die GPU interpoliert die Farben).
struct Body
{
    struct V3 { float x, y, z; };
    std::vector<V3> v, n; std::vector<std::array<int, 3>> tris;
    static float heightVariation (int i) { return .8f + .45f * std::fmod ((float) i * .618034f, 1.f); }
    struct Rot { float m[9] { 1, 0, 0, 0, 1, 0, 0, 0, 1 }; };

    static Rot rotation (int track, float songPos, float turns = 3.f)
    {
        uint32_t a = (uint32_t) track * 2654435761u + 0x9E3779B9u;
        auto next = [&a] { a += 0x6D2B79F5u; uint32_t t = a; t = (t ^ (t >> 15)) * (t | 1u); t ^= t + (t ^ (t >> 7)) * (t | 61u); return (float) ((t ^ (t >> 14)) / 4294967296.0); };
        for (int k = 0; k < 4; ++k) next();
        constexpr float tau = 6.2831853f; Rot out;
        for (int k = 0; k < 3; ++k)
        {
            const float z = next() * 2.f - 1.f, ph = next() * tau, rr = std::sqrt (std::max (0.f, 1.f - z * z));
            const float ax = rr * std::cos (ph), ay = rr * std::sin (ph), az = z;
            const float dir = next() < .5f ? -1.f : 1.f, ang = next() * tau + dir * tau * turns * songPos;
            const float c = std::cos (ang), s = std::sin (ang), t = 1.f - c;
            const float R[9] = { t * ax * ax + c, t * ax * ay - s * az, t * ax * az + s * ay, t * ax * ay + s * az, t * ay * ay + c, t * ay * az - s * ax, t * ax * az - s * ay, t * ay * az + s * ax, t * az * az + c };
            float nn[9];
            for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) nn[i * 3 + j] = out.m[i * 3] * R[j] + out.m[i * 3 + 1] * R[3 + j] + out.m[i * 3 + 2] * R[6 + j];
            for (int q = 0; q < 9; ++q) out.m[q] = nn[q];
        }
        return out;
    }

    static float radius (int base, float t, float f)   // 0 Wuerfel, 1 Kugel, 2 Zylinder, 3 Kegel, 4 Pyramide
    {
        const float y = -.8f + 1.6f * t, sq = .8f / std::max ({ std::abs (std::cos (f)), std::abs (std::sin (f)), 1e-6f });
        switch (base) { case 0: return sq; case 1: return std::sqrt (std::max (0.f, .64f - y * y)); case 2: return .55f; case 3: return .8f * (1.f - t); default: return sq * (1.f - t); }
    }
    static V3 point (int base, int tech, float t, float f, float k)   // Technik: 0 verzerrt, 1 gestaucht, 2 gedehnt, 3 vibriert
    {
        float sr = 1.f, sy = 1.f;
        if (tech == 0) sr = 1.1f; if (tech == 1) { sr = 1.25f; sy = .6f; } if (tech == 2) { sr = .8f; sy = 1.3f; }
        float r = radius (base, t, f) * sr * k; const float y = -.8f + 1.6f * sy * t;
        if (tech == 3) r *= 1.f + .06f * std::sin (22.f * y) + .03f * std::sin (9.f * f);
        float z = r * std::sin (f); if (tech == 0 && k > 0.f) z += .22f * std::sin (3.5f * y + 1.f);
        return { r * std::cos (f), y, z };
    }
    static Body make (int which)
    {
        static const int F[15][4] = { { 0,1,0,1 }, { 0,2,1,3 }, { 0,3,2,1 }, { 0,4,3,3 }, { 1,2,0,1 }, { 1,3,1,3 }, { 1,4,2,1 }, { 2,3,3,3 },
                                      { 2,4,0,1 }, { 3,4,1,3 }, { 3,0,2,1 }, { 2,1,3,3 }, { 4,2,0,1 }, { 3,1,1,3 }, { 4,0,2,1 } };
        const int* fu = F[which % 15];
        constexpr int M = 18, C = 40, R = M + 3; constexpr float tau = 6.2831853f;
        Body b; b.v.resize ((size_t) R * C);
        for (int i = 0; i < R; ++i)
        {
            const float t = i < 2 ? 0.f : i == R - 1 ? 1.f : (float) (i - 1) / M, k = (i == 0 || i == R - 1) ? 0.f : 1.f;
            for (int j = 0; j < C; ++j)
            {
                const float f = tau * j / C, u = std::max (0.f, std::min (1.f, (std::cos (f) + .45f) / .9f)), w = u * u * (3.f - 2.f * u);
                const V3 pa = point (fu[0], fu[2], t, f, k), pb = point (fu[1], fu[3], t, f, k);
                b.v[(size_t) (i * C + j)] = { pa.x + (pb.x - pa.x) * w, pa.y + (pb.y - pa.y) * w, pa.z + (pb.z - pa.z) * w };
            }
        }
        for (int i = 0; i < R - 1; ++i)
            for (int j = 0; j < C; ++j)
            {
                const int j1 = (j + 1) % C, p = i * C + j, p1 = i * C + j1, q = (i + 1) * C + j, q1 = (i + 1) * C + j1;
                b.tris.push_back ({ p, q, p1 }); b.tris.push_back ({ p1, q, q1 });
            }
        float x0 = 9, x1 = -9, y0 = 9, y1 = -9, z0 = 9, z1 = -9, m = 1e-6f, vol = 0;
        for (auto& p : b.v) { x0 = std::min (x0, p.x); x1 = std::max (x1, p.x); y0 = std::min (y0, p.y); y1 = std::max (y1, p.y); z0 = std::min (z0, p.z); z1 = std::max (z1, p.z); }
        for (auto& p : b.v) { p.x -= (x0 + x1) / 2; p.y -= (y0 + y1) / 2; p.z -= (z0 + z1) / 2; m = std::max (m, std::sqrt (p.x * p.x + p.y * p.y + p.z * p.z)); }
        for (auto& p : b.v) { p.x /= m; p.y /= m; p.z /= m; }
        for (auto& t : b.tris) { const V3 a = b.v[(size_t) t[0]], c = b.v[(size_t) t[1]], d = b.v[(size_t) t[2]]; vol += a.x * (c.y * d.z - c.z * d.y) + a.y * (c.z * d.x - c.x * d.z) + a.z * (c.x * d.y - c.y * d.x); }
        if (vol < 0) for (auto& t : b.tris) std::swap (t[1], t[2]);
        b.n.assign (b.v.size(), { 0, 0, 0 });
        for (auto& t : b.tris)
        {
            const V3 a = b.v[(size_t) t[0]], c = b.v[(size_t) t[1]], d = b.v[(size_t) t[2]];
            const float ux = c.x - a.x, uy = c.y - a.y, uz = c.z - a.z, vx = d.x - a.x, vy = d.y - a.y, vz = d.z - a.z;
            for (int k : t) { auto& nn = b.n[(size_t) k]; nn.x += uy * vz - uz * vy; nn.y += uz * vx - ux * vz; nn.z += ux * vy - uy * vx; }
        }
        // Ringe mit Radius 0 (Pole, Deckelmitte) teilen sich eine Normale, sonst sieht man dort Strahlen
        for (int i = 0; i < R; ++i)
        {
            float ext = 0; for (int j = 0; j < C; ++j) { const V3 a = b.v[(size_t) (i * C + j)], c = b.v[(size_t) (i * C)]; ext = std::max (ext, std::abs (a.x - c.x) + std::abs (a.z - c.z)); }
            if (ext > 1e-4f) continue;
            V3 s { 0, 0, 0 }; for (int j = 0; j < C; ++j) { const V3 q = b.n[(size_t) (i * C + j)]; s.x += q.x; s.y += q.y; s.z += q.z; }
            for (int j = 0; j < C; ++j) b.n[(size_t) (i * C + j)] = s;
        }
        for (auto& q : b.n) { const float l = std::sqrt (q.x * q.x + q.y * q.y + q.z * q.z); if (l > 1e-9f) q = { q.x / l, q.y / l, q.z / l }; }
        return b;
    }
    static const Body& forTrack (int i) { static const std::vector<Body> all = [] { std::vector<Body> r; for (int k = 0; k < 15; ++k) r.push_back (make (k)); return r; }(); return all[(size_t) (i % 15)]; }

    // fill = Aussenhaut (durchscheinend, weich beleuchtet, Rand und Glanz deckender), inner = Rueckseite
    void draw (ImDrawList* g, ImVec2 c, float rad, float hMul, Col fill, float fillA, Col inner, float innerA, const Rot& rot) const
    {
        constexpr float D = 3.6f;
        static std::vector<V3> rv, rn; static std::vector<ImVec2> pv; static std::vector<ImU32> col; static std::vector<int> map, used;
        static std::vector<std::pair<float, int>> front; static std::vector<int> back;
        const size_t nv = v.size(); rv.resize (nv); rn.resize (nv); pv.resize (nv); col.resize (nv);
        const float nzs = 1.f / std::max (.001f, hMul);
        auto xf = [&] (float x, float y, float z) -> V3 { return { rot.m[0] * x + rot.m[1] * y + rot.m[2] * z, rot.m[3] * x + rot.m[4] * y + rot.m[5] * z, rot.m[6] * x + rot.m[7] * y + rot.m[8] * z }; };
        for (size_t k = 0; k < nv; ++k)
        {
            rv[k] = xf (v[k].x, v[k].y, v[k].z * hMul); const float s = D / (D + rv[k].z);
            pv[k] = { c.x + rv[k].x * rad * s, c.y + rv[k].y * rad * s };
            V3 q = xf (n[k].x, n[k].y, n[k].z * nzs); const float l = std::sqrt (q.x * q.x + q.y * q.y + q.z * q.z);
            rn[k] = l > 1e-9f ? V3 { q.x / l, q.y / l, q.z / l } : V3 { 0, 0, -1 };
        }
        front.clear(); back.clear();
        for (int t = 0; t < (int) tris.size(); ++t)
        {
            const V3 a = rv[(size_t) tris[(size_t) t][0]], b = rv[(size_t) tris[(size_t) t][1]], d = rv[(size_t) tris[(size_t) t][2]];
            const float ux = b.x - a.x, uy = b.y - a.y, uz = b.z - a.z, vx = d.x - a.x, vy = d.y - a.y, vz = d.z - a.z;
            const float nx = uy * vz - uz * vy, ny = uz * vx - ux * vz, nz = ux * vy - uy * vx;
            if (nx * nx + ny * ny + nz * nz < 1e-12f) continue;
            const float mz = (a.z + b.z + d.z) / 3;
            if (nx * (a.x + b.x + d.x) / 3 + ny * (a.y + b.y + d.y) / 3 + nz * (mz + D) < 0) front.push_back ({ mz, t }); else back.push_back (t);
        }
        std::sort (front.begin(), front.end(), [] (const std::pair<float, int>& a, const std::pair<float, int>& b) { return a.first > b.first; });

        // Licht von links oben vorn, schwaches Gegenlicht von rechts unten hinten (Werte aus FusedBodies.h)
        const float Lx = -.4545f, Ly = -.6565f, Lz = -.606f, Bx = .684f, By = .570f, Bz = .456f;
        for (size_t k = 0; k < nv; ++k)
        {
            const V3 q = rn[k]; float vx = -rv[k].x, vy = -rv[k].y, vz = -D - rv[k].z; const float il = 1.f / std::sqrt (vx * vx + vy * vy + vz * vz); vx *= il; vy *= il; vz *= il;
            const float ndv = q.x * vx + q.y * vy + q.z * vz, facing = std::max (0.f, ndv), rim = (1 - facing) * (1 - facing), diff = std::max (0.f, q.x * Lx + q.y * Ly + q.z * Lz);
            const float h0 = Lx + vx, h1 = Ly + vy, h2 = Lz + vz, hl = std::sqrt (h0 * h0 + h1 * h1 + h2 * h2), dh = std::max (0.f, (q.x * h0 + q.y * h1 + q.z * h2) / std::max (1e-9f, hl));
            const float d4 = dh * dh * dh * dh, spec = d4 * d4 * d4, bk = std::max (0.f, q.x * Bx + q.y * By + q.z * Bz), back3 = bk * bk * bk;
            const float env = std::max (0.f, std::min (1.f, .5f - .5f * (2 * ndv * q.y - vy)));
            const float l = std::min (1.4f, .10f + .50f * diff + .22f * rim + 1.3f * spec + .28f * back3 + .14f * env * env), base = std::min (1.f, l), kk = .3f + .7f * base;
            Col o { fill.r * kk, fill.g * kk, fill.b * kk };
            if (l > 1) o = mix (o, { 1, 1, 1 }, std::min (.8f, (l - 1) / .4f * .8f));
            col[k] = u32 (o, std::min (1.f, fillA * (.55f * (.3f + .5f * base + 1.2f * rim) + .9f * std::min (1.f, spec))));
        }
        // nur die benutzten Ecken ausgeben
        auto emit = [&] (int count, auto triAt, auto colourAt)
        {
            if (count <= 0) return;
            map.assign (nv, -1); used.clear();
            for (int t = 0; t < count; ++t) for (int k : tris[(size_t) triAt (t)]) if (map[(size_t) k] < 0) { map[(size_t) k] = (int) used.size(); used.push_back (k); }
            if (! fits (g, (int) used.size())) return;
            const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
            g->PrimReserve (count * 3, (int) used.size());
            const unsigned base = g->_VtxCurrentIdx;
            for (int t = 0; t < count; ++t) for (int k : tris[(size_t) triAt (t)]) g->PrimWriteIdx ((ImDrawIdx) (base + (unsigned) map[(size_t) k]));
            for (int k : used) g->PrimWriteVtx (pv[(size_t) k], uv, colourAt (k));
        };
        const ImU32 in = u32 (inner, innerA * .5f);
        emit ((int) back.size(), [&] (int t) { return back[(size_t) t]; }, [&] (int) { return in; });
        emit ((int) front.size(), [&] (int t) { return front[(size_t) t].second; }, [&] (int k) { return col[(size_t) k]; });
    }
};

// ------------------------------------------------------------------------------------------------ Master-Verlauf (wie MasterScope::paintPath)
// Spitzen der drei Baender einer geladenen Datei (fuer die Zukunft). Wird einmal je Datei berechnet.
struct BandPeaks
{
    static constexpr int B = 256;
    const void* key = nullptr; std::vector<float> mn, mx, l, m, h;
    void build (const float* a, const float* b, int n, double sr)
    {
        const float a1 = (float) (1 - std::exp (-6.283185307 * 250 / sr)), a2 = (float) (1 - std::exp (-6.283185307 * 3000 / sr));
        const size_t nb = (size_t) (n / B) + 1; mn.assign (nb, 0); mx.assign (nb, 0); l.assign (nb, 0); m.assign (nb, 0); h.assign (nb, 0);
        float l1 = 0, l2 = 0, m1 = 0, m2 = 0;
        for (int i = 0; i < n; ++i)
        {
            const float v = .5f * (a[i] + b[i]); const size_t k = (size_t) (i / B);
            l1 += a1 * (v - l1); l2 += a1 * (l1 - l2); m1 += a2 * (v - m1); m2 += a2 * (m1 - m2);
            mn[k] = std::min (mn[k], v); mx[k] = std::max (mx[k], v);
            l[k] = std::max (l[k], std::abs (l2)); m[k] = std::max (m[k], std::abs (m2 - l2)); h[k] = std::max (h[k], std::abs (v - m2));
        }
    }
};

struct Scope
{
    static constexpr float kAmp = MasterPathGeo::kDefaultAmpFar;
    std::array<BandPeaks, kTracks> peaks;
    struct C { float X = 0, Y = 0, q = 0, up = 0, dn = 0, fa = 0, fb = 0, su = 0, sd = 0; bool ok = false, back = false, clip = false; };

    static void shares (float l, float m, float h, float& fa, float& fb)
    {
        l = std::pow (std::max (l, 0.f), .6f); m = std::pow (std::max (m, 0.f), .6f); h = std::pow (std::max (h, 0.f), .6f);
        const float S = l + m + h; if (S < 1e-9f) { fa = 1.f / 3; fb = 2.f / 3; return; }
        auto sh = [] (float x) { return .05f + .85f * x; };
        fa = sh (l / S); fb = fa + sh (m / S);
    }
    static float spike (float raw) { return raw >= .999f ? .14f + std::max (0.f, std::min (.6f, raw - 1.f)) : 0.f; }

    // o = linke obere Ecke der Flaeche, W x H = Groesse, pps = Pixel je Sekunde
    void draw (ImDrawList* g, Engine& eng, ImVec2 o, float W, float H, double pps, const MasterPathGeo::PathFn& path, bool hot)
    {
        const float cx = W / 2; const double sr = eng.sampleRate;
        auto at = [&] (float u, ImVec2& p, float& s) { Vec v; if (! path (std::max (0.f, std::min (1.f, u)), v, s)) return false; p = { o.x + v.x, o.y + v.y }; return true; };
        auto contour = [&] (float lin, int side, ImU32 c, float wd)
        {
            constexpr int N = 240; std::vector<ImVec2> v; v.reserve (N + 1); ImVec2 p; float s;
            for (int i = 0; i <= N; ++i) if (at (i / (float) N, p, s)) v.push_back ({ p.x, p.y + side * lin * kAmp * s * H });
            g->AddPolyline (v.data(), (int) v.size(), c, 0, wd);
        };
        {   // gepunktete Pfadlinie
            ImVec2 p; float s;
            for (int i = 0; i <= 300; ++i) if (at (i / 300.f, p, s)) g->AddRectFilled ({ p.x - .7f, p.y - .7f }, { p.x + .7f, p.y + .7f }, u32 (kMaster, .4f));
        }
        for (float db : { 0.f, -3.f, -6.f })
        {
            const float lin = std::pow (10.f, db / 20); const bool red = db == 0 && hot;
            for (int side : { -1, 1 }) contour (lin, side, u32 (red ? kClip : kMaster, red ? .95f : db == 0 ? .6f : .34f), db == 0 ? 1.4f : 1.f);
            ImVec2 p; float s;
            if (at (.80f, p, s)) textC (g, 11.f, p.x, p.y - lin * kAmp * s * H - 6, u32 (red ? kClip : kMaster, .85f), std::to_string ((int) db) + " dB");
        }

        const double nowF = eng.hist.nowFrame (sr), spp = sr / pps; const int64_t headNow = eng.hist.head.load(); const float mv = eng.masterVol.load();
        float pathPx = 0; { ImVec2 a, b; float s; at (0, a, s); for (int i = 1; i <= 100; ++i) { at (i / 100.f, b, s); pathPx += std::hypot (b.x - a.x, b.y - a.y); a = b; } }
        const float scrPerU = pathPx / std::max (1.f, W);
        const bool big = (ImGui::GetIO().BackendFlags & ImGuiBackendFlags_RendererHasVtxOffset) != 0;
        const int STEP = big ? std::max (4, std::min (6, (int) std::lround (14.f / std::max (1.f, scrPerU)))) : 18;   // ohne VtxOffset groeber
        const int xEnd = (int) cx;

        struct Job { std::vector<C> cs; Col c; float aL, aM, aR, tM; };
        std::vector<Job> jobs;
        // Vergangenheit: Master-Summe, Zonen aus den Band-Spitzen aller Spuren
        std::vector<C> past ((size_t) (xEnd / STEP)); bool seen = false;
        for (int xi = xEnd % STEP; xi + STEP <= xEnd; xi += STEP)
        {
            float mn, mx; ImVec2 p; float s;
            const int64_t s0 = (int64_t) (nowF + (xi - cx) * spp), s1 = (int64_t) (nowF + (xi + STEP - cx) * spp);
            if (! eng.hist.env (s0, s1, mn, mx) || ! at (1.f - (xi + STEP * .5f) / W, p, s)) continue;
            float bb[3] {}, ru = mx, rdn = -mn;
            for (int k = 0; k < kTracks; ++k)
            {
                float a, b, tb[3];
                if (eng.tenv[(size_t) k].env (s0, s1, headNow, a, b, tb)) { bb[0] += tb[0]; bb[1] += tb[1]; bb[2] += tb[2]; ru = std::max (ru, b * mv); rdn = std::max (rdn, -a * mv); }
            }
            C c { p.x, p.y, kAmp * s * H, std::max (0.f, std::min (1.41f, mx)), std::max (0.f, std::min (1.41f, -mn)) };
            shares (bb[0], bb[1], bb[2], c.fa, c.fb); c.ok = true; c.clip = std::max (mx, -mn) >= .999f; c.su = spike (ru); c.sd = spike (rdn);
            if (c.up + c.dn > 1e-3f) seen = true;
            past[(size_t) (xi / STEP)] = c;
        }
        // Zukunft: je laufende Spur ein eigenes Band, vorausberechnet
        const float uNow = 1.f - ((float) xEnd - STEP * .5f) / W;
        const int NF = std::max (1, (int) std::ceil (uNow * W / STEP));
        for (int k = 0; k < kTracks; ++k)
        {
            auto& t = *eng.tracks[(size_t) k]; auto d = t.getData();
            if (! d || ! t.playing) continue;
            auto& P = peaks[(size_t) k];
            if (P.key != (const void*) d.get()) { P.build (d->ch[0].data(), d->ch[1].data(), d->numSamples(), d->sr); P.key = (const void*) d.get(); }
            const double r = t.rate(), now = t.effPos() * r;
            const float pn = t.pan.load(), xp = pn <= 0 ? pn + 1 : pn, panG = .5f * (1 + std::cos (xp * 1.5708f) + std::sin (xp * 1.5708f));
            const float gg = t.vol.load() * std::pow (10.f, t.trimDb.load() / 20) * mv * panG; if (gg < .002f) continue;
            const float kl = 1.f - std::min (1.f, t.killLow.load() / 90.f), kh = std::max (0.f, std::min (1.f, (t.killHigh.load() - 10.f) / 90.f));
            std::vector<C> fc ((size_t) NF);
            for (int i = 0; i < NF; ++i)
            {
                const float ud = uNow - (float) i * STEP / W; if (ud < 0) break;
                double sec = now + i * STEP / pps * r; const double len = std::max ((double) BandPeaks::B / d->sr, r * STEP / pps);
                sec = t.wrapFile (sec);
                const size_t j0 = (size_t) std::max (0.0, sec * d->sr / BandPeaks::B), j1 = std::min (P.mn.size(), (size_t) ((sec + len) * d->sr / BandPeaks::B) + 1);
                float a = 0, b = 0, pl = 0, pm = 0, ph = 0; if (j0 >= j1) continue;
                for (size_t j = j0; j < j1; ++j) { a = std::min (a, P.mn[j]); b = std::max (b, P.mx[j]); pl = std::max (pl, P.l[j]); pm = std::max (pm, P.m[j]); ph = std::max (ph, P.h[j]); }
                ImVec2 p; float s; if (! at (ud, p, s)) continue;
                const float ur = b * gg, dr = -a * gg;
                C c { p.x, p.y, kAmp * s * H, std::min (1.41f, ur), std::min (1.41f, dr) };
                shares (pl * kl, pm, ph * kh, c.fa, c.fb); c.ok = c.up + c.dn > 1e-4f; c.clip = std::max (ur, dr) >= .999f; c.su = spike (ur); c.sd = spike (dr);
                fc[(size_t) i] = c;
            }
            jobs.push_back ({ std::move (fc), bright (roomColour (k), .35f), .15f, .95f, .04f, 0.f });
        }
        if (seen) jobs.push_back ({ std::move (past), bright (kMaster, .35f), .15f, .95f, .95f, 1.f });

        for (auto& j : jobs)   // Richtung je Stelle: Rueckseite grau, an den Wenden laeuft das Band schmal zusammen
            for (size_t i = 0; i < j.cs.size(); ++i)
            {
                auto& c = j.cs[i]; if (! c.ok) continue;
                const size_t i0 = (i > 0 && j.cs[i - 1].ok) ? i - 1 : i, i1 = (i + 1 < j.cs.size() && j.cs[i + 1].ok) ? i + 1 : i; if (i0 == i1) continue;
                const float dx = j.cs[i1].X - j.cs[i0].X; c.back = dx < 0;
                const float tw = std::max (0.f, std::min (1.f, std::abs (dx) / (float) (i1 - i0) / 4.f)); c.q *= tw * tw * (3 - 2 * tw);
            }
        auto alpha = [] (const Job& j, size_t i)
        {
            const float t = (float) i / (float) std::max<size_t> (1, j.cs.size() - 1);
            return t <= j.tM ? j.aL + (j.aM - j.aL) * (j.tM > 1e-6f ? t / j.tM : 1.f) : j.aM + (j.aR - j.aM) * ((t - j.tM) / std::max (1e-6f, 1 - j.tM));
        };
        for (auto& j : jobs)   // Flaechen: dunkle Unterlage + Hoehen (aussen), Mitten, Baesse (innen)
            for (size_t i = 0; i + 1 < j.cs.size(); ++i)
            {
                const C& a = j.cs[i]; const C& b = j.cs[i + 1]; if (! a.ok || ! b.ok) continue;
                const float al = alpha (j, i);
                const Col base = a.back ? mix (kDim, { .25f, .27f, .30f }, .35f) : j.c;
                auto band = [&] (float fa0, float fa1, float fb0, float fb1, int side, ImU32 col)
                {
                    const float da = side < 0 ? -a.up * a.q : a.dn * a.q, db = side < 0 ? -b.up * b.q : b.dn * b.q;
                    quad (g, { a.X, a.Y + da * fa0 }, { b.X, b.Y + db * fa1 }, { b.X, b.Y + db * fb1 }, { a.X, a.Y + da * fb0 }, col, col, col, col);
                };
                for (int side : { -1, 1 })
                {
                    band (1, 1, 0, 0, side, u32 (kBg, al * .45f));
                    band (1, 1, a.fb, b.fb, side, u32 (bright (base, .45f), al * .30f));
                    band (a.fb, b.fb, a.fa, b.fa, side, u32 (base, al * .30f));
                    band (a.fa, b.fa, 0, 0, side, u32 (dark (base, .5f), al * .45f));
                }
            }
        for (auto& j : jobs)   // Linien an den Zonengrenzen
            for (int lvl : { 2, 1 })
                for (int side : { -1, 1 })
                {
                    ImVec2 prev; bool has = false;
                    for (size_t i = 0; i < j.cs.size(); ++i)
                    {
                        const C& c = j.cs[i]; if (! c.ok) { has = false; continue; }
                        const float f = lvl == 1 ? c.fb : c.fa;
                        const ImVec2 p { c.X, c.Y + side * f * (side < 0 ? c.up : c.dn) * c.q };
                        if (has && fits (g, 8)) g->AddLine (prev, p, u32 (j.c, alpha (j, i) * .85f), .8f);
                        prev = p; has = true;
                    }
                }
        for (auto& j : jobs)   // Uebersteuerung: rot gefuellt, Zacken ueber die 0-dB-Kontur
            for (size_t i = 0; i + 1 < j.cs.size(); ++i)
            {
                const C& a = j.cs[i]; const C& b = j.cs[i + 1]; if (! a.ok || ! b.ok) continue;
                const float al = std::max (.35f, alpha (j, i));
                if (a.clip && b.clip)
                {
                    const ImU32 f = u32 (kClip, al * .55f), e = u32 (kClip, al);
                    quad (g, { a.X, a.Y - a.up * a.q }, { b.X, b.Y - b.up * b.q }, { b.X, b.Y + b.dn * b.q }, { a.X, a.Y + a.dn * a.q }, f, f, f, f);
                    g->AddLine ({ a.X, a.Y - a.up * a.q }, { b.X, b.Y - b.up * b.q }, e, 2.8f);
                    g->AddLine ({ a.X, a.Y + a.dn * a.q }, { b.X, b.Y + b.dn * b.q }, e, 2.8f);
                }
                for (int side : { -1, 1 })
                {
                    const float h = side < 0 ? a.su : a.sd; if (h <= 0 || ! fits (g, 12)) continue;
                    const float w = (b.X - a.X) * .5f;
                    g->AddTriangleFilled ({ a.X - w, a.Y + side * a.q }, { a.X, a.Y + side * a.q * (1 + h) }, { a.X + w, a.Y + side * a.q }, u32 (kClip, al));
                }
            }
        for (int side : { -1, 1 }) contour (1.f, side, u32 (hot ? kClip : kMaster, hot ? .95f : .6f), 1.2f);
    }
};
}}
