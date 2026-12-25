#pragma once
// Vierte VJ-Visualisierung: eine Flaeche, darauf durchsichtig gestapelt Tiefen (rot), Mitten (gruen) und Hoehen (blau). Vorne entsteht die Welle, sie laeuft nach hinten.
// Nach imgui.h und SDL_opengl.h einbinden.
#include <algorithm>
#include <array>
#include <cmath>

namespace vj
{
class Surface
{
public:
    float topView = 0.f;   // Fader: 0 = 3D, 1 = von oben

    void draw (ImDrawList* dl, ImVec2 a, ImVec2 b, float dt, float bass, float mid, float high, float kick)
    {
        dt = std::clamp (dt, 0.f, .05f);
        const float in[3] = { bass, mid, high };
        for (int g = 0; g < 3; ++g)
        {
            // Pegel selbst nachfuehren, sofort hoch, kurz ausklingen
            peak[g] = std::max ({ in[g], peak[g] * std::exp (-dt * .3f), .04f });
            const float n = in[g] < .01f ? 0.f : in[g] / peak[g];
            level[g] = std::max (n * n, level[g] * std::exp (-dt * 8.f));
        }
        time += dt;
        const bool hit = kick > .3f && lastKick <= .3f;
        burst = hit ? 1.f : burst * std::exp (-dt * 7.f);
        // Schlaege (Kick) und Kratzer (Sprung in den Hoehen) verformen das Gitter von unten
        for (auto& m : dents)     m.amp *= std::exp (-dt * 1.8f);
        for (auto& m : scratches) m.amp *= std::exp (-dt * 1.1f);
        if (hit) dents[(size_t) (nDent++ % (int) dents.size())] = { .1f + .8f * rnd(), .08f + .7f * rnd(), 0, 0, 1.f };
        wait -= dt;
        if (wait <= 0.f && level[2] - avgHigh > .18f)
        {
            const float u = .08f + .7f * rnd(), w = .08f + .7f * rnd();
            scratches[(size_t) (nScratch++ % (int) scratches.size())] = { u, w, u + .08f + .16f * rnd(), w + .35f * (rnd() - .5f), 1.f };
            wait = .12f;
        }
        avgHigh += (level[2] - avgHigh) * std::min (1.f, dt * 5.f);
        lastKick = kick;

        for (timer += dt; timer >= 1.f / 30.f; timer -= 1.f / 30.f)   // neue Zeile vorne, alte wandern nach hinten
            for (int g = 0; g < 3; ++g)
            {
                std::rotate (h[g].rbegin(), h[g].rbegin() + 1, h[g].rend());
                static constexpr float waves[3] = { 7.f, 17.f, 41.f };   // Tiefen breit, Hoehen fein
                for (int i = 0; i < kCols; ++i)
                {
                    const float x = (float) i / (kCols - 1), edge = std::sin (3.14159f * x);
                    const float w = std::sin (x * waves[g] + time * (2.f + 3.f * (float) g)) * std::sin (x * waves[g] * .43f - time * 1.7f);
                    h[g][0][(size_t) i] = level[g] * edge * (.55f + .45f * w);   // nie unter 0, damit sich die Schichten stapeln
                }
            }

        const float aw = b.x - a.x, ah = b.y - a.y;

        dl->PushClipRect (a, b, true);
        dl->AddRectFilled (a, b, IM_COL32 (10, 12, 18, 255));
        dl->AddCallback ([] (const ImDrawList*, const ImDrawCmd*) { glBlendFunc (GL_SRC_ALPHA, GL_ONE); }, nullptr);
        static constexpr int rgb[3][3] = { { 255, 80, 50 }, { 90, 255, 130 }, { 80, 160, 255 } };
        // Verformung pro Gitterpunkt: Verschiebung in der Flaeche (auch von oben sichtbar) und in der Hoehe
        std::array<std::array<Warp, kCols>, kRows> warp;
        for (int j = 0; j < kRows; ++j)
            for (int i = 0; i < kCols; ++i)
                warp[(size_t) j][(size_t) i] = deform ((float) i / (kCols - 1), (float) j / (kRows - 1));
        // Hoehe der Schicht g = eigene Welle plus alle darunter
        const auto height = [&] (int g, int i, int j)
        {
            float sum = 0;
            for (int k = 0; k <= g; ++k) sum += h[k][(size_t) j][(size_t) i];
            return .42f * sum + warp[(size_t) j][(size_t) i].z;
        };
        // ueber die ganze Breite und Hoehe: 3D = hinten hoeher im Bild, von oben = flaches Rechteck
        const auto point = [&] (int g, int i, int j)
        {
            const auto& d = warp[(size_t) j][(size_t) i];
            const float back = (float) j / (kRows - 1) + d.w, side = 1.f - topView;
            const float y = b.y - back * ah * (1.f - .35f * side) - height (g, i, j) * ah * .36f * side * (1.f - .35f * back);
            return ImVec2 (a.x + aw * ((float) i / (kCols - 1) + d.u), y);
        };
        for (int j = kRows - 1; j >= 0; --j)   // von hinten nach vorne
        {
            const float far = 1.f - .75f * (float) j / (kRows - 1);
            for (int g = 0; g < 3; ++g)
            {
                const auto col = [&] (float alpha) { return IM_COL32 (rgb[g][0], rgb[g][1], rgb[g][2], (int) std::min (255.f, alpha * far)); };
                for (int i = 0; i + 1 < kCols; ++i)
                {
                    const float v = h[g][(size_t) j][(size_t) i];
                    if (j + 1 < kRows) dl->AddQuadFilled (point (g, i, j), point (g, i + 1, j), point (g, i + 1, j + 1), point (g, i, j + 1), col (22 + 55 * v));
                    dl->AddLine (point (g, i, j), point (g, i + 1, j), col (35 + 190 * v), 1.2f);   // Kante der Schicht
                }
            }
        }
        dl->AddCallback (ImDrawCallback_ResetRenderState, nullptr);
        dl->PopClipRect();
    }

private:
    static constexpr int kCols = 41, kRows = 30;
    struct Mark { float u, w, u2, w2, amp; };
    struct Warp { float u = 0, w = 0, z = 0; };

    Warp deform (float u, float w) const
    {
        Warp out;
        // Schlag: Beule von unten, die das Gitter rundum auseinanderdrueckt
        for (const auto& m : dents)
        {
            const float du = (u - m.u) * 1.6f, dw = w - m.w, d2 = du * du + dw * dw;
            if (m.amp < .02f || d2 > .08f) continue;
            const float f = m.amp * std::exp (-d2 / .012f);
            out.z += .5f * f;
            out.u += .7f * f * (u - m.u);
            out.w += .7f * f * (w - m.w);
        }
        // Kratzer: drei Krallen heben Grate an und reissen die Maschen quer und laengs auseinander
        for (const auto& m : scratches)
        {
            if (m.amp < .02f) continue;
            const float sx = (m.u2 - m.u) * 1.6f, sy = m.w2 - m.w, len = std::max (.01f, std::sqrt (sx * sx + sy * sy));
            const float tx = sx / len, ty = sy / len, px = (u - m.u) * 1.6f, py = w - m.w;
            const float t = (px * tx + py * ty) / len;
            if (t <= 0.f || t >= 1.f) continue;
            const float across = py * tx - px * ty + .009f * std::sin (t * 37.f);   // gezackt
            const float fade = m.amp * std::sin (3.14159f * t);                     // Enden laufen aus
            for (int claw = -1; claw <= 1; ++claw)
            {
                const float x = (across - .075f * (float) claw) / .024f;
                if (std::abs (x) > 3.f) continue;
                const float bell = std::exp (-x * x), tear = .035f * fade * x * bell, shear = .03f * fade * x * bell;
                out.z += .22f * fade * bell;
                out.u += (-ty * tear + tx * shear) / 1.6f;
                out.w += tx * tear + ty * shear;
            }
        }
        out.z = std::min (out.z, .7f);
        return out;
    }

    float rnd() { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return (float) (seed % 10000u) / 10000.f; }
    std::array<Mark, 8> dents {};
    std::array<Mark, 10> scratches {};
    unsigned seed = 88675123u;
    int nDent = 0, nScratch = 0;
    float wait = 0, avgHigh = 0;
    std::array<std::array<float, kCols>, kRows> h[3] {};
    float level[3] = {}, peak[3] = {}, time = 0, timer = 0, burst = 0, lastKick = 0;
};
}
