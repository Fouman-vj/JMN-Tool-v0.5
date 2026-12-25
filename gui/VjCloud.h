#pragma once
// Zweite VJ-Visualisierung: Partikelfaeden in einem Drahtgitter-Raum, vom Ton bewegt.
// Nach imgui.h und SDL_opengl.h einbinden.
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace vj
{
class Cloud
{
public:
    // Fader aus dem VJ-Tab (1 = normal)
    float amtLoud = 1.f, amtFlux = 1.f, amtCent = 1.f, camSpeed = 1.f, amtNote = 1.f, amtRich = 1.f, amtBall = 1.f;

    // Aus der Obertonanalyse, einmal pro Bild
    void setHarmonics (float f0, float overtones, float conf, float dt)
    {
        const float t = std::min (1.f, dt * 5.f);
        const bool ok = f0 > 0.f && conf > .15f;
        rich += ((ok ? overtones : 0.f) - rich) * t;
        noteAmt += ((ok ? conf : 0.f) - noteAmt) * t;
        if (! ok) return;
        const float a = 6.2831853f * std::log2 (f0 / 261.63f);   // Tonhoehenklasse als Winkel, C = 0
        noteX += (std::cos (a) - noteX) * t; noteY += (std::sin (a) - noteY) * t;
    }

    void draw (ImDrawList* dl, ImVec2 a, ImVec2 b, float dt, float bass, float mid, float high, float kick, float hat)
    {
        dt = std::clamp (dt, 0.f, .05f);
        if (parts.empty()) { parts.resize (2200); for (auto& p : parts) spawn (p); }
        // Pegel selbst nachfuehren: auch leise Stuecke nutzen den vollen Ausschlag
        const auto norm = [dt] (float x, float& peak)
        {
            peak = std::max ({ x, peak * std::exp (-dt * .3f), .04f });
            return x < .01f ? 0.f : x / peak;
        };
        const float nb = norm (bass, pkBass), nm = norm (mid, pkMid), nh = norm (high, pkHigh);
        smBass = std::max (nb * nb, smBass * std::exp (-dt * 9.f));    // sofort hoch, kurz ausklingen
        smMid  = std::max (nm * nm, smMid  * std::exp (-dt * 6.f));
        smHigh = std::max (nh * nh, smHigh * std::exp (-dt * 12.f));
        // Lautheit (Naeherung aus den drei Baendern, Mitten und Hoehen staerker, ueber ca. 400 ms)
        const float nl = norm (std::sqrt ((.6f * bass * bass + mid * mid + 1.3f * high * high) / 2.9f), pkLoud);
        loud += (nl - loud) * std::min (1.f, dt * 2.5f);
        // Spectral Flux: wie stark die Baender gerade ansteigen
        const float rise = std::max (0.f, nb - prevB) + std::max (0.f, nm - prevM) + std::max (0.f, nh - prevH);
        prevB = nb; prevM = nm; prevH = nh;
        flux = std::max (std::min (1.f, rise), flux * std::exp (-dt * 8.f));
        // Spectral Centroid: 0 = dumpf, 1 = hell
        const float sum = bass + mid + high;
        if (sum > .02f) cent += ((.5f * mid + high) / sum - cent) * std::min (1.f, dt * 3.f);
        const float white = std::clamp (amtCent * (cent - .15f) * 1.3f, 0.f, .35f);
        float hue = std::atan2 (noteY, noteX) / 6.2831853f; if (hue < 0.f) hue += 1.f;
        float noteRgb[3];
        ImGui::ColorConvertHSVtoRGB (hue, .85f, 1.f, noteRgb[0], noteRgb[1], noteRgb[2]);
        const float noteMix = std::clamp (amtNote * noteAmt * .8f, 0.f, .8f);
        const float jag = amtRich * std::max (0.f, rich - .2f) * .5f;
        // drei Gruppen: 0 = Tiefen, 1 = Mitten, 2 = Hoehen
        const float level[3] = { smBass, smMid, std::max (smHigh, hat) };
        // Schlag: Kick vom Analysator oder ein Sprung im Bass
        wait -= dt;
        const bool hit = wait <= 0 && ((kick > .3f && lastKick <= .3f) || nb - avgBass > .25f);
        if (hit) wait = .18f;
        lastKick = kick; avgBass += (nb - avgBass) * std::min (1.f, dt * 6.f);
        burst = hit ? 1.f : burst * std::exp (-dt * 7.f);
        for (int g = 0; g < 3; ++g) flow[g] += dt * (.08f + 2.6f * level[g]);
        yaw  += dt * .12f * camSpeed;
        camT += dt * camSpeed;

        // Metamorphose: Kugel -> Wuerfel -> Tetraeder, 10 s halten, 4 s verwandeln
        shapeT = std::fmod (shapeT + dt, 3.f * (kHold + kMorph));
        const float phase = std::fmod (shapeT, kHold + kMorph);
        from = (int) (shapeT / (kHold + kMorph)) % 3;
        const float m = std::clamp ((phase - kHold) / kMorph, 0.f, 1.f);
        mix = m * m * (3.f - 2.f * m);

        const float follow = std::min (1.f, dt * 4.f);
        const float ball = amtBall * (.3f + .4f * smBass + .3f * burst);   // unsichtbare Kugel in der Mitte, waechst mit Bass und Kick
        for (size_t i = 0; i < parts.size(); ++i)
        {
            auto& p = parts[i];
            const int g = (int) (i % 3);
            const float fl = flow[g];
            const V q = p.trail[0];
            // ABC-Stroemung, nur der Anteil entlang der Oberflaeche, damit die Form erkennbar bleibt
            const V v { std::sin (q.z * 4.3f + fl) + std::cos (q.y * 5.1f),
                        std::sin (q.x * 4.7f + fl * .8f) + std::cos (q.z * 3.9f),
                        std::sin (q.y * 5.3f + fl * 1.2f) + std::cos (q.x * 4.1f) };
            const float len = std::sqrt (q.x * q.x + q.y * q.y + q.z * q.z) + 1e-4f;
            const V u { q.x / len, q.y / len, q.z / len };
            const float vu = v.x * u.x + v.y * u.y + v.z * u.z;
            const float s = (.03f + .42f * level[g]) * p.speed * dt;
            V n { q.x + (v.x - u.x * vu) * s, q.y + (v.y - u.y * vu) * s, q.z + (v.z - u.z * vu) * s };
            const float z = jag * dt * p.speed;   // Obertoene: Zickzack
            n.x += z * std::sin (q.y * 31.f + fl * 9.f); n.y += z * std::sin (q.z * 29.f + fl * 11.f); n.z += z * std::sin (q.x * 37.f + fl * 7.f);
            const float nl = std::sqrt (n.x * n.x + n.y * n.y + n.z * n.z) + 1e-4f;
            const float target = radius (u) * p.shell * (1.f + (g == 0 ? .2f * burst * p.speed : 0.f) + .25f * amtFlux * flux * p.speed);
            float nr = len + (target - len) * follow;
            if (nr < ball) nr += (ball - nr) * std::min (1.f, dt * 14.f);   // die Kugel draengt die Partikel nach aussen
            const float r = nr / nl;
            n = { n.x * r, n.y * r, n.z * r };
            p.timer += dt;
            if (p.timer > 1.f / 30.f) { p.timer = 0; std::rotate (p.trail.rbegin(), p.trail.rbegin() + 1, p.trail.rend()); }
            p.trail[0] = n;
            p.life -= dt;
            if (p.life <= 0 || len > 2.2f) spawn (p);
        }

        const ImVec2 mitte ((a.x + b.x) * .5f, (a.y + b.y) * .5f);
        const float size = std::min (b.x - a.x, b.y - a.y) * .5f;
        // Kamera kreist und fliegt von aussen mitten durch die Wolke und wieder zurueck
        const float cy = std::cos (yaw), sy = std::sin (yaw);
        const float rx = .3f * std::sin (camT * .23f), cx = std::cos (rx), sx = std::sin (rx);
        const float dist = 1.9f + 1.7f * std::cos (camT * .21f);
        const float offX = .25f * std::sin (camT * .31f), offY = .18f * std::sin (camT * .27f);
        const auto view = [&] (V q)   // Welt -> Kamera
        {
            const float x = q.x * cy + q.z * sy, z = -q.x * sy + q.z * cy;
            return V { x + offX, q.y * cx - z * sx + offY, q.y * sx + z * cx + dist };
        };
        const auto screen = [&] (V c)
        {
            const float f = 2.6f / c.z * size * .95f;
            return ImVec2 (mitte.x + c.x * f, mitte.y + c.y * f);
        };

        dl->PushClipRect (a, b, true);
        dl->AddCallback ([] (const ImDrawList*, const ImDrawCmd*) { glBlendFunc (GL_SRC_ALPHA, GL_ONE); }, nullptr);   // Licht addiert sich

        const float tint = std::clamp (.5f + (cent - .35f) * 1.5f * amtCent, 0.f, 1.f);   // warm -> kalt
        const auto toNote = [&] (int c, int ch) { return (int) ((float) c + (noteRgb[ch] * 255.f - (float) c) * noteMix); };   // Grundton faerbt nur den Raum
        const ImU32 grid = IM_COL32 (toNote ((int) (230 - 130 * tint), 0), toNote ((int) (160 + 30 * tint), 1), toNote ((int) (110 + 145 * tint), 2), (int) std::min (255.f, 45 + 90 * burst + 70 * amtFlux * flux));
        const auto line = [&] (V p0, V p1)   // Kante an der Kameraebene abschneiden
        {
            V c0 = view (p0), c1 = view (p1);
            if (c0.z < kNear && c1.z < kNear) return;
            if (c0.z > c1.z) std::swap (c0, c1);
            if (c0.z < kNear)
            {
                const float t = (kNear - c0.z) / (c1.z - c0.z);
                c0 = { c0.x + (c1.x - c0.x) * t, c0.y + (c1.y - c0.y) * t, kNear };
            }
            dl->AddLine (screen (c0), screen (c1), grid);
        };
        for (float i : { -1.f, 1.f }) for (float j : { -1.f, 1.f })   // Wuerfel-Raum
        {
            line ({ -1, i, j }, { 1, i, j });
            line ({ i, -1, j }, { i, 1, j });
            line ({ i, j, -1 }, { i, j, 1 });
        }

        ImVec2 pts[kTrail];
        static constexpr int rgb[3][3] = { { 255, 80, 50 }, { 90, 255, 130 }, { 80, 160, 255 } };   // rot, gruen, blau
        for (size_t i = 0; i < parts.size(); ++i)
        {
            const auto& p = parts[i];
            const int g = (int) (i % 3);
            const float lv = level[g], hit3 = g == 0 ? burst : 0.f;
            const float pump = (.9f + .1f * lv + .06f * hit3) * (1.f + amtLoud * (.22f * loud - .1f));
            int count = 0; float z = 0;
            for (; count < kTrail; ++count)
            {
                const V q = p.trail[(size_t) count];
                const V c = view ({ q.x * pump, q.y * pump, q.z * pump });
                if (c.z < kNear) break;
                if (count == 0) z = c.z;
                pts[count] = screen (c);
            }
            if (count == 0) continue;
            const float depth = 2.6f / z;
            const float close = std::clamp ((z - kNear) / .35f, 0.f, 1.f);   // direkt vor der Linse ausblenden
            const float fade = std::clamp (p.life, 0.f, 1.f) * std::min (1.f, depth) * close;
            const int r = std::min (255, rgb[g][0] + (int) (90 * p.tone)), gr = std::min (255, rgb[g][1] + (int) (90 * p.tone)), bl = std::min (255, rgb[g][2] + (int) (90 * p.tone));
            const auto lift = [white] (int c)
            {
                                return c + (int) ((float) (255 - c) * white);
            };
            const int cr = lift (r), cg = lift (gr), cb = lift (bl);
            if (count > 1)
                dl->AddPolyline (pts, count, IM_COL32 (cr, cg, cb, (int) std::min (255.f, fade * (35 + 170 * lv + 60 * hit3))), 0, 1.f + .8f * hit3);
            const float d = (.5f + .5f * lv) * std::clamp (depth, .7f, 1.5f);   // kleiner Kopfpunkt
            dl->AddRectFilled ({ pts[0].x - d, pts[0].y - d }, { pts[0].x + d, pts[0].y + d }, IM_COL32 (cr, cg, cb, (int) std::min (255.f, fade * (90 + 165 * lv))));
        }
        dl->AddCallback (ImDrawCallback_ResetRenderState, nullptr);
        dl->PopClipRect();
    }

private:
    static constexpr int kTrail = 14;
    static constexpr float kHold = 10.f, kMorph = 4.f, kNear = .15f;
    struct V { float x, y, z; };
    struct Part { std::array<V, kTrail> trail; float life, speed, tone, timer, shell; };

    // Abstand der Oberflaeche vom Mittelpunkt in Richtung u; alle Formen passen genau in den Raum (-1..1)
    static float shapeRadius (int shape, V u)
    {
        if (shape == 1) return 1.f / std::max ({ std::abs (u.x), std::abs (u.y), std::abs (u.z) });
        if (shape == 2) return 1.f / std::max ({ -u.x - u.y - u.z, -u.x + u.y + u.z, u.x - u.y + u.z, u.x + u.y - u.z });
        return 1.f;
    }
    float radius (V u) const
    {
        const float r0 = shapeRadius (from, u);
        return mix > 0.f ? r0 + (shapeRadius ((from + 1) % 3, u) - r0) * mix : r0;
    }

    float rnd() { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return (float) (seed % 10000u) / 10000.f; }
    void spawn (Part& p)
    {
        V q; float len;
        do { q = { rnd() * 2 - 1, rnd() * 2 - 1, rnd() * 2 - 1 }; len = std::sqrt (q.x * q.x + q.y * q.y + q.z * q.z); } while (len > 1 || len < .05f);
        const V u { q.x / len, q.y / len, q.z / len };
        const float in = rnd();
        p.shell = 1.f - .65f * in * in * in;   // meist an der Oberflaeche, einige innen
        const float r = radius (u) * p.shell;
        p.trail.fill ({ u.x * r, u.y * r, u.z * r });
        p.life = 1.f + 4.f * rnd(); p.speed = .4f + rnd(); p.tone = rnd() * rnd(); p.timer = rnd() / 30.f;
    }

    std::vector<Part> parts;
    unsigned seed = 2463534242u;
    float flow[3] = {}, yaw = 0, smBass = 0, smMid = 0, smHigh = 0, pkHigh = 0, burst = 0, lastKick = 0, pkBass = 0, pkMid = 0, avgBass = 0, wait = 0;
    float camT = 0, shapeT = 0, mix = 0;
    int from = 0;
    float loud = 0, flux = 0, cent = .35f, pkLoud = 0, prevB = 0, prevM = 0, prevH = 0;
    float rich = 0, noteAmt = 0, noteX = 1, noteY = 0;
};
}
