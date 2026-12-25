#pragma once
// Dritte VJ-Visualisierung: Unterwasser. Kaleidoskop-Blumen verwandeln sich in Quallen und zurueck. Nach imgui.h einbinden.
// (Klassenname "Forest" bleibt, damit der bestehende Aufruf weiter passt.)
// Maus ueber dem Bild: Klick = alle verwandeln sich weiter, ziehen = Stroemung, Mausrad = Tempo, R = Wirbel, Doppelklick = zurueck.
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace vj
{
class Forest
{
public:
    float speed = 1.f, dance = 1.f, size = 1.f;
    int count = 9;
    float approach = 1.f, blurAmt = 1.f, shadow = 1.f, shimmer = 1.f, refraction = 1.f, gore = 1.f;
    float ooze = 1.f, stream = 1.f, trail = 1.f, turning = 1.f, eyeSize = 1.f, lurch = 1.f, light = 1.f, variety = 1.f, flesh = 1.f, morphLen = 1.f, sacs = 1.f, camera = 1.f;

    void morphNow() { skip += .25f; }
    void whirlNow() { spinT = 0.f; }
    void restart()  { reset(); }

    void controlsUi()
    {
        ImGui::SliderFloat ("Tempo", &speed, 0.f, 3.f);
        ImGui::SliderFloat ("Tanz", &dance, 0.f, 2.f);
        ImGui::SliderFloat ("Groesse", &size, .5f, 1.8f);
        ImGui::SliderInt ("Wesen", &count, 1, kMax);
        ImGui::SliderFloat ("Anschwimmen", &approach, 0.f, 3.f);
        ImGui::SliderFloat ("Unschaerfe", &blurAmt, 0.f, 2.f);
        ImGui::SliderFloat ("Schatten", &shadow, 0.f, 2.f);
        ImGui::SliderFloat ("Schimmer", &shimmer, 0.f, 2.f);
        ImGui::SliderFloat ("Brechung", &refraction, 0.f, 2.f);
        ImGui::SliderFloat ("Gore", &gore, 0.f, 2.f);
        ImGui::SliderFloat ("Triefen", &ooze, 0.f, 2.5f);
        ImGui::SliderFloat ("Augengroesse", &eyeSize, .4f, 2.f);
        ImGui::SliderFloat ("Wegdrehen", &turning, 0.f, 2.f);
        ImGui::SliderFloat ("Rucken", &lurch, 0.f, 3.f);
        ImGui::SliderFloat ("Stroemung", &stream, 0.f, 3.f);
        ImGui::SliderFloat ("Nachschleppen", &trail, 0.f, 2.5f);
        ImGui::SliderFloat ("Licht", &light, 0.f, 3.f);
        ImGui::SliderFloat ("Vielfalt", &variety, 0.f, 1.5f);
        ImGui::SliderFloat ("Fleisch", &flesh, 0.f, 2.f);
        ImGui::SliderFloat ("Wandeldauer", &morphLen, .3f, 4.f);
        ImGui::SliderFloat ("Blutsaecke", &sacs, 0.f, 2.f);
        ImGui::SliderFloat ("Kamera", &camera, 0.f, 2.f);
        if (ImGui::Button ("Verwandeln")) skip += .25f;
        ImGui::SameLine(); if (ImGui::Button ("Wirbel")) spinT = 0.f;
        ImGui::SameLine(); if (ImGui::Button ("Zuruecksetzen")) reset();
    }

    void draw (ImDrawList* dl, ImVec2 a, ImVec2 b, float dt, float bass, float mid, float kick, float hat)
    {
        dt = std::clamp (dt, 0.f, .05f);
        const float w = b.x - a.x, h = b.y - a.y;
        if (w < 8.f || h < 8.f) return;
        const auto norm = [dt] (float x, float& peak) { peak = std::max ({ x, peak * std::exp (-dt * .3f), .08f }); return x < .02f ? 0.f : x / peak; };
        const float nb = norm (bass, pkBass), nm = norm (mid, pkMid);
        smBass += (nb * nb - smBass) * (1.f - std::exp (-dt * (nb * nb > smBass ? 18.f : 4.f)));
        smMid  += (nm * nm - smMid)  * (1.f - std::exp (-dt * (nm * nm > smMid ? 7.f : 1.5f)));
        smHat = std::max (std::clamp (hat, 0.f, 1.f), smHat * std::exp (-dt * 6.f));
        punch = (kick > .3f && ! kickHeld) ? 1.f : punch * std::exp (-dt * 4.f);
        kickHeld = kick > .3f;
        smPunch += (punch - smPunch) * (1.f - std::exp (-dt * 16.f));
        aspect = w / h;
        input (a, b);
        clock += dt * speed;
        flow  += dt * (.3f + .9f * smMid + 1.1f * smPunch) * speed;
        if (skip > 0.f) { const float s = std::min (skip, dt * .2f); morphClock += s; skip -= s; }
        if (spinT < 6.f) spinT += dt;
        const float drag = std::exp (-dt * .8f); current.x *= drag; current.y *= drag;
        if (! ready) reset();

        unit = h / 720.f;
        uv = ImGui::GetFontTexUvWhitePixel();
        dl->PushClipRect (a, b, true);
        water (dl, a, b);

        // Tanz: die ganze Szene wiegt, atmet und wirbelt
        const float u = std::clamp (spinT / 6.f, 0.f, 1.f);
        const float whirl = spinT < 6.f ? u * u * u * (u * (u * 6 - 15) + 10) * 6.2831853f : 0.f;
        const float roll = dance * .025f * std::sin (clock * .31f) + whirl - camVX * .35f + camera * .025f * std::sin (stride);   // legt sich in die Kurve
        const float zoom = 1.f + dance * (.04f * std::sin (clock * .47f) + .03f * smPunch);
        const float cr = std::cos (roll), sr = std::sin (roll);

        for (int i = 0; i < kMax; ++i)   // auf die Kamera zu; vorbei = hinten neu auftauchen
        {
            Being& g = beings[(size_t) i];
            // jedes Wesen lebt in seiner eigenen Zeit
            const float st = dt * speed, tempo = kind (g).pace;
            g.own += st * tempo * (.6f + 1.4f * g.env);
            g.wait -= st * tempo;
            if (g.wait <= 0.f)   // schwerer Ruck in zufaelligem Abstand
            {
                const unsigned k = ++spawns;
                const float z = hash (k, 80);
                g.wait = .5f + 5.f * z * z; g.env = 1.f;
                g.vx += (hash (k, 81) - .5f) * .2f * lurch * std::sqrt (tempo); g.vy += (hash (k, 82) - .62f) * .17f * lurch;
            }
            if (punch > .99f && hash (++spawns, 86) < .2f) g.env = 1.f;   // nur manche hoeren auf den Beat
            g.env *= std::exp (-dt * 1.7f);
            const float brake = std::exp (-st * 1.1f);
            g.vx *= brake; g.vy = g.vy * brake + st * .007f;              // traege, sackt ab
            g.morph += st * (.0045f + .033f * hash (i, 83)) / std::max (.1f, morphLen) * (1.f + 3.f * g.env) * (.6f + smMid);
            g.q += st * (1.f + .7f * camera) * approach * (.4f + 1.4f * hash (i, 84)) / 34.f;
            if (g.q >= 1.f)
            {
                g.q -= 1.f;
                const unsigned k = ++spawns;
                g.x = hash (k, 60) * aspect; g.y = .15f + .7f * hash (k, 61);
            }
            g.depth = .15f + 1.2f * g.q * g.q;
        }

        history[(size_t) (++frame % kHist)] = current;

        // die Kamera schwimmt mit: sucht sich alle paar Sekunden ein Wesen und gleitet hinterher
        followT -= dt * speed;
        if (followT <= 0.f || follow >= count) { follow = (int) (hash (++spawns, 91) * (float) count) % std::max (1, count); followT = 9.f + 12.f * hash (spawns, 92); }
        const Being& lead = beings[(size_t) follow];
        const float wantX = std::clamp ((lead.x - aspect * .5f) * .7f, -.6f, .6f) * camera;
        const float wantY = std::clamp ((lead.y - .5f) * .7f, -.35f, .35f) * camera;
        const float ease2 = 1.f - std::exp (-dt * speed * .45f);
        camVX += (wantX - camX - camVX) * ease2; camVY += (wantY - camY - camVY) * ease2;   // traege wie im Wasser
        camX += camVX * ease2; camY += camVY * ease2;
        stride += dt * speed * (1.1f + .8f * smMid);
        travel += dt * speed * camera * (.05f + .09f * std::pow (std::max (0.f, std::sin (stride * 2.f)), 2.f) + .05f * smBass);   // Schwimmzuege
        const float bobX = .018f * camera * std::sin (stride), bobY = .025f * camera * std::sin (stride * 2.f);

        for (int i = 0; i < count; ++i)   // Index 0 ist am weitesten weg
        {
            Being& g = beings[(size_t) order (i)];
            const float m = morphOf (g);
            // Stroemung kommt je nach Ort spaeter an, dazu eine langsame Duenung quer durchs Bild
            const int late = std::clamp ((int) (110.f * std::clamp (g.x / aspect, 0.f, 1.f)), 0, kHist - 1);
            const ImVec2 flowHere = history[(size_t) ((frame + kHist - late) % kHist)];
            const float surge = .035f * stream * std::sin (clock * .55f - g.x * 2.6f);
            const float tx = g.vx + flowHere.x * g.depth * stream + surge, ty = g.vy + flowHere.y * g.depth * stream + .4f * surge * std::cos (g.y * 4.f);
            g.x += dt * speed * tx;
            g.y += dt * speed * ty;
            const float follow = 1.f - std::exp (-dt * .9f);   // Anhaengsel haengen doppelt hinterher
            g.lx += (tx - g.lx) * follow; g.ly += (ty - g.ly) * follow;
            g.sx += (g.lx - g.sx) * follow; g.sy += (g.ly - g.sy) * follow;
            g.lean += (std::clamp (g.vx * 9.f, -.9f, .9f) + .15f * std::sin (g.own * .8f) - g.lean) * (1.f - std::exp (-dt * 1.5f));
            const float R = (.07f + .24f * g.depth * g.depth) * size * kind (g).size;
            const float pad = R * (1.6f + 2.f * kind (g).length);
            if (g.y < -pad) g.y = 1.f + pad; if (g.y > 1.f + pad) g.y = -pad;
            if (g.x < -pad) g.x = aspect + pad; if (g.x > aspect + pad) g.x = -pad;
            const float persp = .8f + .35f * g.depth;
            const float par = .3f + .8f * g.depth;                      // Nahes zieht schneller vorbei
            const float ox = (g.x - aspect * .5f - (camX + bobX) * par) * h * zoom * persp, oy = (g.y - .5f - (camY + bobY) * par) * h * zoom * persp;
            const ImVec2 c (a.x + w * .5f + ox * cr - oy * sr, a.y + h * .5f + ox * sr + oy * cr);
            const float rad = R * h * zoom;
            const float vis = ease (g.q / .12f) * ease ((1.f - g.q) / .1f);   // ein- und ausblenden
            const float blur = std::clamp ((std::abs (g.depth - .7f) - .2f) * 1.7f * blurAmt, 0.f, 2.f);
            if (shadow > 0.f)
                glow (dl, ImVec2 (c.x + rad * .35f, c.y + rad * .55f), rad * (1.35f + .2f * blur), { 0, 0, 8 }, .4f * shadow * vis);

            // Unschaerfe: mehrere versetzte, durchsichtige Kopien
            const int passes = blur > .15f ? 3 : 1;
            soft = blur;
            float plant = 0.f, shroom = 0.f; forms (g, plant, shroom);
            const float body = 1.f - plant - shroom;
            fade = vis * body * (passes > 1 ? .42f : 1.f);
            for (int k = 0; k < passes && body > .02f; ++k)
            {
                const float an = kTau * k / 3.f + .6f, off = passes > 1 ? rad * .035f * blur : 0.f;
                creature (dl, g, ImVec2 (c.x + std::cos (an) * off, c.y + std::sin (an) * off), rad * (.55f + .45f * body), m, roll);
            }
            if (plant > .005f) flytrap (dl, g, c, rad, vis, plant);
            if (shroom > .005f) fungus (dl, g, c, rad, vis, shroom);
            if (shimmer > 0.f && blur < .8f) sparkle (dl, g, c, rad, vis);
            if (flesh > 0.f && blur < 1.2f) meat (dl, g, c, rad, vis);
            if (sacs > 0.f && blur < 1.2f) bloodSacs (dl, g, c, rad, vis);
            if (gore > 0.f) face (dl, g, c, rad, vis * (1.f - .8f * plant));
        }
        bubbles (dl, a, w, h);
        if (camera > 0.f) snow (dl, a, w, h);
        dl->PopClipRect();
    }

private:
    static constexpr int kMax = 14;
    static constexpr float kPi = 3.14159265f, kTau = 6.2831853f;
    struct Rgb { float r, g, b; };
    struct V3 { float x, y, z; };
    struct Being { float x, y, depth, offset, hue, seed, lean; int n; float q; float vx = 0, vy = 0, own = 0, wait = 1, env = 0, morph = 0, lx = 0, ly = 0, sx = 0, sy = 0; };
    struct Kind { float size, length, tentacles, tall, pace; int rings; };   // jedes Wesen ist ein Einzelstueck
    Kind kind (const Being& g) const
    {
        static const float sz[kMax] = { 1.f, .55f, 1.45f, .65f, 1.25f, .5f, 1.6f, .85f, .7f, 1.15f, .6f, 1.35f, .9f, .45f };
        static const float ln[kMax] = { 1.f, 1.9f, .45f, 2.4f, .8f, 1.3f, .55f, 1.6f, 2.7f, .7f, 1.f, 2.f, .4f, 1.5f };
        static const float tn[kMax] = { 1.f, 4.f, .4f, 1.f, 5.f, 1.f, 1.6f, .35f, 1.f, 6.f, 1.f, 3.f, 2.f, .5f };
        static const float tl[kMax] = { 1.f, 1.35f, .7f, 1.2f, .8f, 1.5f, .75f, 1.f, 1.4f, .65f, 1.1f, .9f, 1.25f, .7f };
        static const float pc[kMax] = { .7f, 1.9f, .3f, 1.1f, .5f, 2.4f, .25f, 1.f, 1.5f, .4f, 2.f, .6f, 1.3f, .8f };
        static const int   rg[kMax] = { 6, 4, 13, 6, 3, 6, 5, 11, 6, 4, 14, 6, 3, 9 };
        const size_t i = (size_t) (&g - beings.data());
        const auto v = [this] (float x) { return std::max (.2f, 1.f + (x - 1.f) * variety); };
        return { v (sz[i]), v (ln[i]), v (tn[i]), v (tl[i]), v (pc[i]),
                 std::clamp (6 + (int) std::lround ((float) (rg[i] - 6) * variety), 3, 16) };
    }

    static float hash (unsigned n, unsigned k = 0)
    {
        unsigned x = n * 374761393u + k * 668265263u + 2246822519u;
        x = (x ^ (x >> 13)) * 1274126177u; x ^= x >> 16;
        return (float) (x & 0xffffffu) / 16777216.f;
    }
    static Rgb mix (Rgb x, Rgb y, float t) { return { x.r + (y.r - x.r) * t, x.g + (y.g - x.g) * t, x.b + (y.b - x.b) * t }; }
    static V3 lerp (V3 p, V3 q, float t) { return { p.x + (q.x - p.x) * t, p.y + (q.y - p.y) * t, p.z + (q.z - p.z) * t }; }
    static float ease (float t) { t = std::clamp (t, 0.f, 1.f); return t * t * (3.f - 2.f * t); }
    static ImU32 col (Rgb c, float al) { return IM_COL32 ((int) c.r, (int) c.g, (int) c.b, (int) (255.f * std::clamp (al, 0.f, 1.f))); }
    static Rgb iris (float t)
    {
        const auto c = [t] (float o) { return 140.f + 115.f * std::cos (kTau * (t + o)); };
        return { c (0.f), c (.67f), c (.33f) };
    }

    void reset()
    {
        // von hinten nach vorne; bewusst ungleich verteilt, nichts genau in der Mitte
        static const float px[kMax] = { .08f, .55f, .90f, .36f, .70f, .14f, .47f, .83f, .23f, .73f, .95f, .40f, .04f, .60f };
        static const float py[kMax] = { .20f, .12f, .30f, .78f, .86f, .72f, .38f, .80f, .34f, .36f, .62f, .95f, .50f, .66f };
        static const float pd[kMax] = { .22f, .28f, .34f, .40f, .46f, .55f, .50f, .66f, 1.f, .90f, .42f, .60f, .30f, .36f };
        for (int i = 0; i < kMax; ++i)
            beings[(size_t) i] = { px[i] * aspect, py[i], pd[i], hash (i, 1), hash (i, 2), hash (i, 3), 0.f, 6 + (int) (hash (i, 4) * 6.f),
                                   std::sqrt ((pd[i] - .15f) / 1.2f) };
        for (int i = 0; i < kMax; ++i)
        {
            Being& g = beings[(size_t) i];
            g.own = g.seed * 60.f; g.morph = g.offset; g.wait = 4.f * hash (i, 87);
        }
        std::array<int, kMax> o {};
        for (int i = 0; i < kMax; ++i) o[(size_t) i] = i;
        sorted = o; current = ImVec2 (0, 0); spinT = 99.f; skip = 0.f; ready = true;
    }
    int order (int i)   // die ersten "count" Wesen, nach Tiefe sortiert (grosse immer dabei)
    {
        static const int pick[kMax] = { 8, 9, 7, 5, 6, 1, 3, 2, 4, 0, 11, 10, 13, 12 };
        if (i == 0)
        {
            std::copy (pick, pick + kMax, sorted.begin());
            std::sort (sorted.begin(), sorted.begin() + count, [this] (int l, int r) { return beings[(size_t) l].depth < beings[(size_t) r].depth; });
        }
        return sorted[(size_t) i];
    }
    float morphOf (const Being& g) const   // 0 = Kaleidoskop-Blume, 1 = Qualle
    {
        float p = morphClock + g.morph; p -= std::floor (p);
        return p < .08f ? 0.f : (p < .25f ? ease ((p - .08f) / .17f) : (p < .6f ? 1.f : 0.f));   // ab .6 ist der Koerper unsichtbar
    }
    void forms (const Being& g, float& plant, float& shroom) const   // Stufe 3 und 4
    {
        float p = morphClock + g.morph; p -= std::floor (p);
        const float toPlant = ease ((p - .33f) / .17f), toShroom = ease ((p - .62f) / .17f), back = ease ((p - .88f) / .12f);
        plant = toPlant * (1.f - toShroom);
        shroom = toShroom * (1.f - back);
    }
    void input (ImVec2 a, ImVec2 b)
    {
        ImGuiIO& io = ImGui::GetIO();
        const bool over = ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect (a, b, false);   // nicht durch das Regler-Feld hindurch
        if (ImGui::IsMouseClicked (0)) { dragging = over && ! ImGui::IsAnyItemHovered(); moved = 0.f; }
        if (dragging)
        {
            const float k = 1.f / std::max (1.f, b.y - a.y);
            current.x += io.MouseDelta.x * k * .8f; current.y += io.MouseDelta.y * k * .8f;
            moved += std::abs (io.MouseDelta.x) + std::abs (io.MouseDelta.y);
            if (! ImGui::IsMouseDown (0)) { if (moved < 4.f) skip += .25f; dragging = false; }
        }
        if (! over || io.WantTextInput) return;
        if (io.MouseWheel != 0.f) speed = std::clamp (speed + io.MouseWheel * .2f, 0.f, 3.f);
        if (ImGui::IsMouseDoubleClicked (0)) { speed = 1.f; reset(); }
        if (ImGui::IsKeyPressed (ImGuiKey_R, false)) spinT = 0.f;
    }

    void tri (ImDrawList* dl, ImVec2 p0, ImU32 c0, ImVec2 p1, ImU32 c1, ImVec2 p2, ImU32 c2)
    {
        dl->PrimReserve (3, 3);
        const unsigned n = dl->_VtxCurrentIdx;
        dl->PrimWriteIdx ((ImDrawIdx) n); dl->PrimWriteIdx ((ImDrawIdx) (n + 1)); dl->PrimWriteIdx ((ImDrawIdx) (n + 2));
        dl->PrimWriteVtx (p0, uv, c0); dl->PrimWriteVtx (p1, uv, c1); dl->PrimWriteVtx (p2, uv, c2);
    }
    void glow (ImDrawList* dl, ImVec2 c, float r, Rgb tone, float al)
    {
        constexpr int n = 32;
        ImVec2 p (c.x + r, c.y);
        for (int i = 1; i <= n; ++i)
        {
            const float t = i * kTau / n;
            const ImVec2 q (c.x + std::cos (t) * r, c.y + std::sin (t) * r);
            tri (dl, c, col (tone, al), p, col (tone, 0.f), q, col (tone, 0.f));
            p = q;
        }
    }

    void sparkle (ImDrawList* dl, const Being& g, ImVec2 c, float R, float vis)
    {
        // wandernder Glanz
        const float t = clock * .7f + g.seed * 11.f;
        glow (dl, ImVec2 (c.x + std::cos (t) * R * .45f, c.y + std::sin (t * 1.3f) * R * .35f), R * .4f,
              iris (t * .15f), .2f * shimmer * vis);
        for (int i = 0; i < 14; ++i)   // funkelnde Sterne
        {
            const unsigned k = (unsigned) (g.seed * 997.f) + (unsigned) i;
            float al = std::max (0.f, std::sin (clock * (1.5f + 2.f * hash (k, 70)) + 6.283f * hash (k, 71)));
            al = al * al * al * al * vis * std::min (1.f, shimmer * (.8f + smHat));
            const float an = kTau * hash (k, 72), d = R * std::sqrt (hash (k, 73)), s = (3.f + 7.f * hash (k, 74)) * unit;
            const ImVec2 p (c.x + std::cos (an) * d, c.y + std::sin (an) * d);
            const ImU32 white = col ({ 230, 250, 255 }, al);
            dl->AddLine (ImVec2 (p.x - s, p.y), ImVec2 (p.x + s, p.y), white, 1.f);
            dl->AddLine (ImVec2 (p.x, p.y - s), ImVec2 (p.x, p.y + s), white, 1.f);
        }
    }

    void slime (ImDrawList* dl, ImVec2 p, float len, float wd, ImU32 c, float sway)   // zaeher Faden mit Tropfen
    {
        ImVec2 prev = p;
        for (int i = 1; i <= 8; ++i)
        {
            const float t = i / 8.f;
            const ImVec2 q (p.x + sway * t * t, p.y + len * t);
            dl->AddLine (prev, q, c, wd * (1.f - .75f * std::sin (kPi * t * .9f)));
            prev = q;
        }
        dl->AddCircleFilled (prev, wd * .75f, c, 10);
    }
    // sich verjuengender, plastisch schattierter Schlauch entlang einer Bezierkurve, nur bis "grow" gewachsen
    ImVec2 tube (ImDrawList* dl, ImVec2 p0, ImVec2 p1, ImVec2 p2, ImVec2 p3, float grow, float w0, float w1, Rgb dark, Rgb lit, float a, float& angle)
    {
        constexpr int n = 40;
        ImVec2 prev = p0, pl = p0, pm = p0, pr = p0;
        for (int i = 0; i <= n; ++i)
        {
            const float t = grow * i / n, q = 1.f - t, k = (float) i / n;
            const ImVec2 p (q * q * q * p0.x + 3 * q * q * t * p1.x + 3 * q * t * t * p2.x + t * t * t * p3.x,
                            q * q * q * p0.y + 3 * q * q * t * p1.y + 3 * q * t * t * p2.y + t * t * t * p3.y);
            float dx = p.x - prev.x, dy = p.y - prev.y;
            if (i == 0) { dx = p1.x - p0.x; dy = p1.y - p0.y; }
            const float len = std::max (.001f, std::sqrt (dx * dx + dy * dy)), wd = (w0 + (w1 - w0) * k) * (1.f + .07f * std::sin (k * 40.f));
            const ImVec2 l (p.x - dy / len * wd, p.y + dx / len * wd), rr (p.x + dy / len * wd, p.y - dx / len * wd);
            if (i)
            {
                const ImU32 d = col (dark, a), h = col (lit, a);
                tri (dl, pl, d, pm, h, p, h); tri (dl, pl, d, p, h, l, d);
                tri (dl, pm, h, pr, d, rr, d); tri (dl, pm, h, rr, d, p, h);
                angle = std::atan2 (dy, dx);
                const auto mixP = [] (ImVec2 u, ImVec2 v, float t) { return ImVec2 (u.x + (v.x - u.x) * t, u.y + (v.y - u.y) * t); };
                for (float f : { .22f, .5f, .76f }) dl->AddLine (mixP (pl, pr, f), mixP (l, rr, f), col (f == .5f ? lit : dark, .55f * a), 1.f);
                if (i % 3 == 0) dl->AddLine (l, rr, col (dark, .6f * a), 1.f);
                if (i % 2) { const ImVec2 out = mixP (rr, l, 1.5f); dl->AddLine (l, ImVec2 (out.x + dx * .6f / len * wd, out.y + dy * .6f / len * wd), col (lit, .6f * a), 1.f); }
            }
            prev = p; pl = l; pm = p; pr = rr;
        }
        return prev;
    }

    // ---- Stufe 3: fleischfressende Pflanze, Haelse schieben sich aus der Mitte und recken sich ----
    void flytrap (ImDrawList* dl, const Being& g, ImVec2 c, float R, float vis, float w)
    {
        const unsigned id = (unsigned) (g.seed * 5003.f);
        const float sway = -g.sx * R * 2.f;
        const int heads = 3 + (int) (hash (id, 7) * 3.f);
        for (int i = 0; i < 6; ++i)   // Blaetter mit Rippen
        {
            const float grow = ease (w * 1.6f - .08f * i), an = i * kTau / 6.f + .4f + .12f * std::sin (g.own * .3f + i);
            const float len = R * (.7f + .5f * hash (id, i + 90)) * grow, cs = std::cos (an), sn = std::sin (an);
            const auto pt = [&] (float t, float side) {
                const float wd = side * len * .2f * std::sin (kPi * t) * (1.f + .12f * std::sin (t * 40.f)), bend = len * .2f * t * t * std::sin (g.own * .5f + i);
                return ImVec2 (c.x + cs * len * t - sn * (wd + bend), c.y + sn * len * t + cs * (wd + bend)); };
            for (int k = 0; k < 14; ++k)
            {
                const float t0 = k / 14.f, t1 = (k + 1) / 14.f;
                for (float side : { -1.f, 1.f })
                {
                    tri (dl, pt (t0, 0), col ({ 110, 135, 50 }, .8f * vis), pt (t0, side), col ({ 40, 40, 25 }, .8f * vis), pt (t1, side), col ({ 40, 40, 25 }, .8f * vis));
                    tri (dl, pt (t0, 0), col ({ 110, 135, 50 }, .8f * vis), pt (t1, side), col ({ 40, 40, 25 }, .8f * vis), pt (t1, 0), col ({ 110, 135, 50 }, .8f * vis));
                    dl->AddLine (pt (t0, side), pt (t1, side), col ({ 175, 60, 70 }, .8f * vis), 1.f);
                    if (k % 2) dl->AddLine (pt (t0, 0), pt (std::min (1.f, t0 + .14f), side * .85f), col ({ 185, 205, 110 }, .5f * vis), 1.f);
                }
                dl->AddLine (pt (t0, 0), pt (t1, 0), col ({ 205, 220, 130 }, .7f * vis), R * .012f);
            }
            ImVec2 prev = pt (1.f, 0);   // eingerollte Ranke an der Spitze
            for (int k = 1; k <= 28; ++k)
            {
                const float t = k / 28.f, u = an + t * 9.f * (i % 2 ? 1.f : -1.f), rr = len * .2f * (1.f - t);
                const ImVec2 q (prev.x + std::cos (u) * rr * .25f, prev.y + std::sin (u) * rr * .25f);
                dl->AddLine (prev, q, col ({ 160, 185, 85 }, .8f * vis), 1.f);
                prev = q;
            }
        }
        for (int h = 0; h < heads; ++h)
        {
            const float grow = ease ((w - .1f * h) / (1.f - .1f * h));   // nacheinander
            if (grow <= 0.f) continue;
            const float a = vis * ease (grow * 4.f);
            const float dir = -kPi * .5f + (h - (heads - 1) * .5f) * 1.05f + .35f * std::sin (g.own * .31f + h * 2.f);
            const float reach = R * (1.f + .8f * hash (id, h + 10)) * (1.f + .18f * std::sin (g.own * .47f + h * 1.7f));   // strecken
            const float coil = std::sin (g.own * .53f + h * 2.6f) * R * .7f;
            const float cs = std::cos (dir), sn = std::sin (dir);
            const ImVec2 p1 (c.x + cs * reach * .3f - sn * coil, c.y + sn * reach * .3f + cs * coil);
            const ImVec2 p2 (c.x + cs * reach * .75f + sn * coil + sway * .4f, c.y + sn * reach * .75f - cs * coil);
            const ImVec2 p3 (c.x + cs * reach + sway * .7f, c.y + sn * reach + std::sin (g.own * .8f + h) * R * .15f);
            float axis0 = dir;
            const ImVec2 p = tube (dl, c, p1, p2, p3, grow, R * .11f, R * .045f, { 38, 48, 18 }, { 150, 172, 70 }, a, axis0);
            const float size = R * (.3f + .2f * hash (id, h + 20)) * (.35f + .65f * grow);
            const float ready = ease ((grow - .65f) / .35f);   // erst gestreckt geht das Maul auf
            const float open = .04f + ready * std::max (0.f, (.5f + .35f * std::sin (g.own * (.4f + .2f * h) + h * 3.f)) * (1.f - g.env));
            for (int side = -1; side <= 1; side += 2)
            {
                const float axis = axis0 + side * open;
                const auto edge = [&] (int k) {
                    const float t = k / 20.f, u = axis + side * .6f * std::sin (t * kPi);
                    return ImVec2 (p.x + std::cos (u) * size * 1.5f * t, p.y + std::sin (u) * size * 1.5f * t); };
                const ImVec2 mid (p.x + std::cos (axis) * size * .75f, p.y + std::sin (axis) * size * .75f);
                ImVec2 prev = edge (0);
                for (int k = 1; k <= 20; ++k)
                {
                    const ImVec2 q = edge (k);
                    tri (dl, p, col ({ 60, 0, 20 }, a), prev, col ({ 190, 25, 65 }, a), q, col ({ 190, 25, 65 }, a));
                    tri (dl, mid, col ({ 240, 90, 120 }, .7f * a), prev, col ({ 190, 25, 65 }, 0.f), q, col ({ 190, 25, 65 }, 0.f));
                    dl->AddLine (prev, q, col ({ 140, 168, 58 }, a), size * .09f);
                    // Adernetz und Druesen
                    const ImVec2 v (p.x + (q.x - p.x) * .55f + (mid.x - p.x) * .2f, p.y + (q.y - p.y) * .55f + (mid.y - p.y) * .2f);
                    if (k % 2) { dl->AddBezierQuadratic (p, v, q, col ({ 110, 0, 45 }, .7f * a), 1.f);
                                 dl->AddLine (v, edge (std::max (0, k - 2)), col ({ 110, 0, 45 }, .45f * a), 1.f); }
                    dl->AddCircleFilled (v, size * (.012f + .022f * hash (id, k + h * 5)), col ({ 255, 170, 165 }, .85f * a), 6);
                    if (k < 20)   // feine, lange Wimpernzaehne
                    {
                        const float out = axis - side * (1.25f - .5f * k / 20.f), tl = size * (.22f + .22f * hash (id, k + h * 13)) * ready;
                        const ImVec2 tip (q.x + std::cos (out) * tl, q.y + std::sin (out) * tl);
                        dl->AddTriangleFilled (ImVec2 (q.x - size * .03f, q.y), ImVec2 (q.x + size * .03f, q.y), tip, col ({ 242, 232, 196 }, a));
                        dl->AddLine (q, ImVec2 (q.x - std::cos (out) * tl * .35f, q.y - std::sin (out) * tl * .35f), col ({ 242, 232, 196 }, .7f * a), 1.f);
                    }
                    prev = q;
                }
                slime (dl, mid, size * (.3f + .8f * hash (id, h + 30)) * ooze * ready, size * .05f, col ({ 220, 232, 170 }, .45f * a), sway * .2f);
            }
        }
    }

    // ---- Stufe 4: triefende Pilze, quellen aus der Mitte, Huete entfalten sich ----
    void fungus (ImDrawList* dl, const Being& g, ImVec2 c, float R, float vis, float w)
    {
        const unsigned id = (unsigned) (g.seed * 4001.f);
        const int num = 4 + (int) (hash (id, 1) * 4.f);
        glow (dl, c, R * .7f * ease (w * 2.f), { 150, 40, 60 }, .6f * vis);   // Myzelherd
        for (int i = 0; i < 11; ++i)   // verzweigtes Myzel
        {
            const auto branch = [&] (const auto& self, ImVec2 p, float an, float len, int depth) -> void {
                an += .25f * std::sin (g.own * .4f + an * 3.f);
                const ImVec2 q (p.x + std::cos (an) * len, p.y + std::sin (an) * len);
                dl->AddLine (p, q, col ({ 235, 205, 195 }, .18f * (float) depth * vis), .5f + .35f * (float) depth);
                if (depth > 1) { self (self, q, an - .55f, len * .7f, depth - 1); self (self, q, an + .5f, len * .72f, depth - 1); }
                else dl->AddCircleFilled (q, R * .012f, col ({ 255, 220, 190 }, .6f * vis), 6); };
            branch (branch, c, i * kTau / 11.f, R * .36f * ease (w * 1.5f), 4);
        }
        for (int i = num - 1; i >= 0; --i)
        {
            const float delay = .07f * i, grow = ease ((w - delay) / (1.f - delay));
            if (grow <= 0.f) continue;
            const float a = vis * ease (grow * 4.f), sc = i ? .35f + .4f * hash (id, i + 2) : 1.f;
            const float dir = -kPi * .5f + (i ? (i % 2 ? 1.f : -1.f) * (.35f + .3f * ((i + 1) / 2)) : 0.f);
            const float len = R * (.7f + .9f * sc), bend = -g.sx * R * 1.5f + std::sin (g.own * .4f + i * 2.f) * R * .22f;
            const ImVec2 end (c.x + std::cos (dir) * len + bend, c.y + std::sin (dir) * len);
            float angle = dir;
            const ImVec2 top = tube (dl, c, ImVec2 (c.x + std::cos (dir) * len * .55f, c.y + std::sin (dir) * len * .25f),
                                     ImVec2 (end.x - bend * .5f, end.y + len * .45f), end, grow, R * .15f * sc, R * .08f * sc,
                                     { 120, 80, 75 }, { 240, 218, 190 }, a, angle);
            const float unfold = ease ((grow - .45f) / .55f);   // erst Knospe, dann Schirm
            const float W = R * sc * (.14f + .75f * unfold) * (1.f + .05f * std::sin (g.own * 1.1f + i)), H = R * sc * (.3f + .28f * unfold);
            const float tilt = std::clamp (angle + kPi * .5f, -1.f, 1.f) * .7f, ct = std::cos (tilt), st = std::sin (tilt);
            const auto at = [&] (float x, float y) { return ImVec2 (top.x + x * ct - y * st, top.y + x * st + y * ct); };
            ImVec2 rim[41], dome[41];
            for (int k = 0; k <= 40; ++k)
            {
                const float t = k / 40.f, an = kPi + t * kPi, wob = 1.f + .07f * std::sin (t * 19.f + g.own * .7f + i);
                dome[k] = at (std::cos (an) * W * wob, std::sin (an) * H * wob);
                rim[k]  = at (std::cos (an) * W * wob, std::sin (t * kPi) * H * .3f * unfold + .06f * H * std::sin (t * 25.f - g.own * 1.5f));
            }
            const ImVec2 crown = at (-W * .25f, -H * .6f);
            for (int k = 0; k < 40; ++k)
            {
                tri (dl, top, col ({ 55, 6, 22 }, a), rim[k], col ({ 205, 140, 120 }, a), rim[k + 1], col ({ 205, 140, 120 }, a));
                dl->AddLine (top, rim[k], col ({ 80, 12, 30 }, .75f * a), 1.f);
                const ImVec2 half ((rim[k].x + rim[k + 1].x) * .5f, (rim[k].y + rim[k + 1].y) * .5f);
                dl->AddLine (ImVec2 ((top.x + half.x) * .5f, (top.y + half.y) * .5f), half, col ({ 250, 200, 175 }, .6f * a), 1.f);   // Zwischenlamellen
                tri (dl, crown, col ({ 250, 120, 95 }, a), dome[k], col ({ 115, 0, 34 }, a), dome[k + 1], col ({ 115, 0, 34 }, a));
                dl->AddLine (rim[k], rim[k + 1], col ({ 255, 185, 165 }, .7f * a), R * .018f * sc);
            }
            for (int k = 1; k < 40; k += 2)   // Riefen auf dem Hut
                dl->AddBezierQuadratic (crown, ImVec2 ((crown.x + dome[k].x) * .5f, std::min (crown.y, dome[k].y)), dome[k], col ({ 255, 150, 120 }, .35f * a), 1.f);
            const ImVec2 neck (top.x - st * H * .75f, top.y + ct * H * .75f);   // Spitzen-Manschette
            ImVec2 lace;
            for (int k = 0; k <= 16; ++k)
            {
                const float t = k / 16.f - .5f;
                const ImVec2 q (neck.x + t * W * .9f, neck.y + H * (.3f - t * t) + H * .05f * std::sin (k * 2.3f + g.own));
                dl->AddLine (neck, q, col ({ 245, 225, 210 }, .5f * a * unfold), 1.f);
                if (k) dl->AddLine (lace, q, col ({ 255, 240, 225 }, .85f * a * unfold), 1.2f);
                dl->AddCircleFilled (q, R * sc * .012f, col ({ 255, 240, 225 }, a * unfold), 5);
                lace = q;
            }
            dl->AddBezierQuadratic (at (-W * .6f, -H * .35f), at (-W * .4f, -H * .9f), at (0.f, -H * .85f), col ({ 255, 235, 225 }, .45f * a), R * .035f * sc);   // nasser Glanz
            for (int k = 0; k < 27; ++k)   // Perlwarzen
            {
                const ImVec2 d = dome[2 + (k * 7) % 37];
                const float t = .3f + .55f * hash (id, k + i * 9);
                const ImVec2 q (top.x + (d.x - top.x) * t, top.y + (d.y - top.y) * t);
                const float rr = R * sc * (.01f + .03f * hash (id, k + 40)) * unfold;
                dl->AddCircleFilled (q, rr, col ({ 238, 214, 160 }, .9f * a), 10);
                dl->AddCircleFilled (ImVec2 (q.x - rr * .3f, q.y - rr * .3f), rr * .35f, col ({ 255, 255, 245 }, a), 6);
            }
            for (int k = 0; k < 6; ++k)   // es trieft
            {
                float t = g.own * (.035f + .06f * hash (id, k + 50)) + hash (id, k + 60 + i); t -= std::floor (t);
                slime (dl, rim[2 + k * 7], R * sc * (.15f + 1.2f * t) * ooze * unfold, R * .065f * sc, col ({ 160, 6, 30 }, .8f * a * (1.f - t * t)), -g.sx * R * t);
            }
        }
        for (int k = 0; k < 30; ++k)   // Sporen
        {
            float t = g.own * (.04f + .04f * hash (id, k + 70)) + hash (id, k + 80); t -= std::floor (t);
            dl->AddCircleFilled (ImVec2 (c.x + (hash (id, k + 90) - .5f) * R * 2.6f + std::sin (g.own * .7f + k) * R * .15f, c.y - t * R * 2.f),
                                 R * .015f, col ({ 255, 205, 150 }, std::sin (kPi * t) * vis * ease ((w - .6f) / .4f)), 6);
        }
    }

    // pralle Blutsaecke: fuellen sich langsam, haengen schwer, platzen
    void bloodSacs (ImDrawList* dl, const Being& g, ImVec2 c, float R, float vis)
    {
        const unsigned id = (unsigned) (g.seed * 6007.f);
        const int num = 1 + (int) (hash (id, 1) * 3.f);
        for (int i = 0; i < num; ++i)
        {
            float t = g.own * (.025f + .035f * hash (id, i + 2)) + hash (id, i + 8); t -= std::floor (t);
            const float burst = std::clamp ((t - .88f) / .12f, 0.f, 1.f), fill = ease (std::min (1.f, t / .88f));
            const float a = std::min (1.f, sacs) * vis * (1.f - burst), r = R * (.07f + .2f * fill * std::min (1.5f, sacs)) * (1.f + .5f * burst);
            const ImVec2 root (c.x + (hash (id, i + 14) - .5f) * R * 1.1f, c.y + R * (.15f + .25f * hash (id, i + 20)));
            const float swing = -g.sx * R * 2.5f + std::sin (g.own * .9f + i * 2.f) * R * .09f;
            const ImVec2 m (root.x + swing, root.y + R * (.1f + .95f * fill * fill));
            ImVec2 pt[25];
            for (int k = 0; k <= 24; ++k)   // Tropfenform: unten schwer, oben lang gezogen
            {
                const float an = k * kTau / 24.f, sn = std::sin (an), up = std::max (0.f, -sn);
                const float wob = 1.f + .07f * std::sin (an * 3.f + g.own * 2.f + i);
                pt[k] = ImVec2 (m.x + std::cos (an) * r * wob * (1.f - .6f * up * up), m.y + sn * r * wob * (1.f + .7f * up * up));
            }
            for (int s = -1; s <= 1; ++s)   // Sehnen bis zum Koerper
                dl->AddBezierQuadratic (ImVec2 (root.x + s * r * .5f, root.y), ImVec2 (root.x, (root.y + m.y) * .5f), ImVec2 (pt[18].x + s * r * .2f, pt[18].y),
                                        col ({ 130, 8, 26 }, .85f * a), R * .025f);
            const ImVec2 core (m.x, m.y + r * .25f);
            for (int k = 0; k < 24; ++k)
                tri (dl, core, col ({ 70, 0, 8 }, .97f * a), pt[k], col ({ 180, 14, 34 }, .9f * a), pt[k + 1], col ({ 180, 14, 34 }, .9f * a));
            for (int k = 2; k < 11; k += 3)   // gespannte Adern
                dl->AddBezierQuadratic (pt[18], ImVec2 (pt[k].x, m.y - r * .3f), pt[k], col ({ 75, 10, 60 }, .7f * a), std::max (1.f, R * .012f));
            dl->AddCircleFilled (ImVec2 (m.x - r * .38f, m.y - r * .1f), r * .13f, col ({ 255, 215, 215 }, .65f * a), 10);
            if (burst > 0.f)   // Platzen
                for (int k = 0; k < 28; ++k)
                {
                    const float an = kTau * hash (id, k + 30 + i), v = r * (.7f + 2.6f * hash (id, k + 60)) * burst;
                    const ImVec2 p (m.x + std::cos (an) * v, m.y + std::sin (an) * v + R * 1.4f * burst * burst);
                    dl->AddCircleFilled (p, R * (.01f + .04f * hash (id, k + 90)) * (1.f - .6f * burst), col ({ 170, 0, 20 }, std::min (1.f, sacs) * vis * (1.f - burst)), 8);
                }
        }
    }

    // Silikonfleisch: Beulen, Perlen, Klammern, Nadeln, Haare, Spritzer
    void meat (ImDrawList* dl, const Being& g, ImVec2 c, float R, float vis)
    {
        const float a = std::min (1.f, flesh) * vis;
        const unsigned id = (unsigned) (g.seed * 7919.f);
        const auto at = [&] (float an, float d) { return ImVec2 (c.x + std::cos (an) * d * R, c.y + std::sin (an) * d * R); };
        const auto blob = [&] (ImVec2 p, float r, Rgb edge, Rgb top, float al) {   // weich modelliert, nass glaenzend
            const ImVec2 hi (p.x - r * .3f, p.y - r * .35f);
            ImVec2 prev;
            for (int k = 0; k <= 18; ++k)
            {
                const float an = k * kTau / 18.f, w = 1.f + .14f * std::sin (an * 3.f + g.own + r);
                const ImVec2 q (p.x + std::cos (an) * r * w, p.y + std::sin (an) * r * w);
                if (k) tri (dl, hi, col (top, al), prev, col (edge, al), q, col (edge, al));
                prev = q;
            }
            dl->AddCircleFilled (hi, r * .13f, col ({ 255, 240, 235 }, .75f * al), 8);
        };
        const int lumps = 3 + (int) (flesh * 5.f * hash (id, 1));
        for (int i = 0; i < lumps; ++i)   // Geschwuere mit gelbem Kopf, pochen einzeln
        {
            const ImVec2 p = at (kTau * hash (id, i + 2) + .2f * std::sin (g.own * .3f + i), .25f + .5f * hash (id, i + 12));
            const float r = R * (.05f + .11f * hash (id, i + 22)) * (1.f + .15f * std::sin (g.own * 2.f + i) + .3f * g.env);
            glow (dl, p, r * 1.9f, { 120, 0, 20 }, .6f * a);
            blob (p, r, { 150, 40, 55 }, { 245, 170, 160 }, .92f * a);
            if (i % 3 == 0) blob (p, r * .4f, { 190, 120, 40 }, { 255, 235, 140 }, a);
        }
        // Wulstnaht mit Metallklammern
        const float a0 = kTau * hash (id, 40);
        ImVec2 prev = at (a0, .65f);
        for (int i = 1; i <= 10; ++i)
        {
            const float t = i / 10.f;
            const ImVec2 p = at (a0 + t * 2.4f, .65f - .45f * std::sin (t * kPi) + .04f * std::sin (t * 17.f + g.own));
            dl->AddLine (prev, p, col ({ 90, 0, 16 }, a), R * .045f);
            const ImVec2 m ((p.x + prev.x) * .5f, (p.y + prev.y) * .5f);
            const float nx = -(p.y - prev.y) * .45f, ny = (p.x - prev.x) * .45f;
            dl->AddLine (ImVec2 (m.x - nx, m.y - ny), ImVec2 (m.x + nx, m.y + ny), col ({ 190, 195, 205 }, a), std::max (1.f, R * .012f));
            prev = p;
        }
        // Perlen und Glasperlen in Trauben
        const ImVec2 nest = at (kTau * hash (id, 41), .55f);
        for (int i = 0; i < 16; ++i)
        {
            const float an = i * 2.4f, d = R * .045f * std::sqrt ((float) i), r = R * (.018f + .018f * hash (id, i + 50));
            const ImVec2 p (nest.x + std::cos (an) * d, nest.y + std::sin (an) * d);
            dl->AddCircleFilled (p, r, col ({ 225, 210, 205 }, a), 10);
            dl->AddCircleFilled (ImVec2 (p.x - r * .3f, p.y - r * .3f), r * .4f, col (iris (i * .07f + g.own * .1f), a), 6);
        }
        for (int i = 0; i < 6; ++i)   // Stecknadeln
        {
            const float an = kTau * hash (id, i + 70);
            const ImVec2 p = at (an, 1.f + .08f * hash (id, i + 80));
            dl->AddLine (at (an, .65f), p, col ({ 200, 205, 215 }, .85f * a), 1.2f);
            dl->AddCircleFilled (p, R * .022f, col ({ 240, 235, 230 }, a), 8);
        }
        for (int i = 0; i < 36; ++i)   // Kunsthaar
        {
            const float an = kTau * hash (id, 90) + i * .025f, len = .35f + .6f * hash (id, i + 100);
            const ImVec2 p0 = at (an, .7f), p2 (p0.x - g.sx * R * 2.f + std::sin (g.own + i) * R * .1f, p0.y + len * R);
            dl->AddBezierQuadratic (p0, at (an, 1.05f), p2, col ({ 35, 12, 14 }, .75f * a), 1.f);
        }
        if (g.env > .15f)   // Fontaene beim Ruck
        {
            const float t = 1.f - g.env, dir = kTau * hash (id, 120);
            for (int i = 0; i < 40; ++i)
            {
                const float an = dir + (hash (id, i + 130) - .5f) * 1.1f, v = .6f + 2.2f * hash (id, i + 170);
                ImVec2 p = at (an, .4f + v * t), q = at (an, .4f + v * t * .82f);
                p.y += R * 1.6f * t * t; q.y += R * 1.6f * t * t * .7f;
                const ImU32 red = col ({ 200, 0, 22 }, g.env * a);
                dl->AddLine (q, p, red, R * .014f);
                dl->AddCircleFilled (p, R * (.008f + .025f * hash (id, i + 210)), red, 8);
            }
        }
    }

    void face (ImDrawList* dl, const Being& g, ImVec2 c, float R, float vis)
    {
        // Blickrichtung: viele drehen sich weg
        const float yaw = turning * (1.7f * std::sin (g.own * .13f + g.seed * 20.f) + .5f * std::sin (g.own * .31f + g.seed * 7.f));
        const float a = std::min (1.f, gore) * vis * ease ((1.35f - std::abs (yaw)) / .4f);
        if (a < .02f) return;
        const float turn = std::sin (yaw), sq = std::max (.3f, std::cos (yaw));
        c.x += turn * R * .5f;
        const unsigned id = (unsigned) (g.seed * 9973.f);
        const float sway = -std::clamp (g.sx * 4.f, -.8f, .8f) * R;
        const ImU32 goo = col ({ 135, 4, 18 }, .65f * a), dark = col ({ 25, 0, 6 }, .9f * a);
        const auto drip = [&] (int i) { const float t = g.own * (.05f + .08f * hash (id, i)) + hash (id, i + 10); return t - std::floor (t); };

        // schlaffes, ausgefranstes Maul
        const float mw = R * .33f * sq, mh = R * (.05f + .16f * g.env);
        const ImVec2 m (c.x, c.y + R * .2f);
        ImVec2 lip[24];
        for (int i = 0; i < 24; ++i)
        {
            const float an = i * kTau / 24.f, wob = 1.f + .18f * std::sin (an * 3.f + g.own * 1.3f) + .1f * std::sin (an * 5.f - g.own);
            const float sag = std::max (0.f, std::sin (an));
            lip[i] = ImVec2 (m.x + std::cos (an) * mw * wob, m.y + std::sin (an) * mh * wob + sag * R * .07f * std::sin (g.own * .6f + i));
        }
        for (int i = 0; i < 24; ++i) tri (dl, m, dark, lip[i], goo, lip[(i + 1) % 24], goo);
        for (int i = 0; i < 24; ++i) dl->AddLine (lip[i], lip[(i + 1) % 24], goo, R * .045f);
        for (int i = 0; i < 6; ++i)   // krumme, truebe Stummelzaehne
        {
            const ImVec2 p = lip[13 + i * 2];
            dl->AddTriangleFilled (ImVec2 (p.x - R * .022f, p.y), ImVec2 (p.x + R * .022f, p.y),
                                   ImVec2 (p.x + R * .02f * (hash (id, i + 30) - .5f), p.y + R * (.03f + .07f * hash (id, i + 36))), col ({ 190, 165, 120 }, .75f * a));
        }
        for (int i = 0; i < 4; ++i)
            slime (dl, lip[2 + i * 3], R * ooze * (.15f + .9f * drip (i)), R * .045f, col ({ 140, 6, 22 }, .6f * a * (1.f - drip (i))), sway * drip (i));

        // quellende Augen mit schweren Lidern
        const int eyes = 1 + (int) (hash (id, 50) * 3.f);
        const ImVec2 mouse = ImGui::GetIO().MousePos;
        for (int i = 0; i < eyes; ++i)
        {
            const float er = eyeSize * R * (.09f + .09f * hash (id, i + 51));
            const ImVec2 e (c.x + (i - (eyes - 1) * .5f) * R * .36f * sq, c.y - R * (.06f + .18f * hash (id, i + 54)) + std::sin (g.own * 1.1f + i * 2.f) * R * .05f);
            float gx = std::sin (g.own * .37f + i + g.seed * 30.f) + turn, gy = .5f + .5f * std::sin (g.own * .23f + i * 3.f);
            if (hash (id, 57) < .3f) { gx = mouse.x - e.x; gy = mouse.y - e.y; }   // nur manche starren zur Maus
            const float d = std::max (.001f, std::sqrt (gx * gx + gy * gy));
            const ImVec2 iris0 (e.x + gx / d * er * .35f * sq, e.y + gy / d * er * .35f);
            const float lid = .25f + .3f * std::sin (g.own * (.5f + .2f * i) + i * 4.f) + (std::sin (g.own * .9f + i * 4.f) > .95f ? 1.f : 0.f);

            glow (dl, e, er * 1.8f, { 90, 0, 16 }, .8f * a);   // entzuendete Hoehle
            const auto rim = [&] (float an) {
                const float wob = 1.f + .09f * std::sin (an * 2.f + g.own + i) + .06f * std::sin (an * 5.f - g.own * 1.4f);
                const float droop = 1.f + .28f * std::max (0.f, std::sin (an));
                return ImVec2 (e.x + std::cos (an) * er * sq * wob, e.y + std::sin (an) * er * wob * droop); };
            for (int k = 0; k < 24; ++k)
                tri (dl, e, col ({ 205, 190, 145 }, a), rim (k * kTau / 24.f), col ({ 130, 45, 40 }, .85f * a), rim ((k + 1) * kTau / 24.f), col ({ 130, 45, 40 }, .85f * a));
            glow (dl, iris0, er * .62f, { 70, 45, 0 }, a);
            dl->AddCircleFilled (iris0, er * (.17f + .14f * g.env), dark, 14);
            dl->AddCircleFilled (ImVec2 (iris0.x - er * .18f, iris0.y - er * .2f), er * .07f, col ({ 255, 245, 230 }, .7f * a), 8);
            // Oberlid haengt darueber
            const float cut = std::clamp (lid, .1f, 1.f);
            ImVec2 prevTop = rim (kPi), prevLow = prevTop;
            for (int k = 1; k <= 12; ++k)
            {
                const ImVec2 top = rim (kPi + k * kPi / 12.f);
                const ImVec2 low (top.x, top.y + (e.y - top.y + er * 1.25f) * cut * std::sin (k * kPi / 12.f));
                const ImU32 skin = col ({ 95, 8, 28 }, .95f * a);
                tri (dl, prevTop, skin, top, skin, low, skin); tri (dl, prevTop, skin, low, skin, prevLow, skin);
                dl->AddLine (prevLow, low, goo, er * .16f);
                prevTop = top; prevLow = low;
            }
            slime (dl, rim (kPi * .5f), er * ooze * (.4f + 3.f * drip (i + 5)), er * .22f, col ({ 145, 10, 24 }, .65f * a * (1.f - drip (i + 5))), sway * drip (i + 5));
        }
    }

    // ------------------------------------------------------------ Wasser
    void water (ImDrawList* dl, ImVec2 a, ImVec2 b)
    {
        const float w = b.x - a.x, h = b.y - a.y;
        const Rgb clean = mix ({ 14, 62, 108 }, { 56, 24, 104 }, .5f + .5f * std::sin (clock * .05f));
        const Rgb topC = mix (clean, { 70, 6, 22 }, std::min (1.f, gore * .6f));
        const Rgb lowC = mix ({ 3, 6, 28 }, { 14, 3, 30 }, .5f + .5f * std::sin (clock * .037f + 2.f));
        dl->AddRectFilledMultiColor (a, b, col (topC, 1.f), col (mix (topC, lowC, .35f), 1.f), col (lowC, 1.f), col (lowC, 1.f));
        for (int i = 0; i < 6; ++i)   // diffuse, wabernde Lichtschleier ohne harte Kanten
        {
            const float al = (.035f + .02f * std::sin (clock * .3f + i * 1.9f) + .02f * smBass) * light;
            ImVec2 pl, pm, pr; float pa = 0.f;
            for (int k = 0; k <= 12; ++k)
            {
                const float t = k / 12.f;
                const float x = a.x + w * (hash (i, 30) + .12f * t + .035f * std::sin (clock * .17f + t * 4.f + i * 2.f));
                const float wd = w * (.03f + .08f * hash (i, 31)) * (.6f + t), y = a.y + h * t;
                const float na = al * (1.f - t) * (1.f - t);
                const ImVec2 l (x - wd, y), m (x, y), rr (x + wd, y);
                if (k)
                {
                    const Rgb c { 130, 190, 235 };
                    const ImU32 z = col (c, 0.f), c0 = col (c, pa), c1 = col (c, na);
                    tri (dl, pl, z, pm, c0, m, c1); tri (dl, pl, z, m, c1, l, z);
                    tri (dl, pm, c0, pr, z, rr, z); tri (dl, pm, c0, rr, z, m, c1);
                }
                pl = l; pm = m; pr = rr; pa = na;
            }
        }
        for (int i = 0; i < 16 && shimmer > 0.f; ++i)   // weiche treibende Lichtflecken
        {
            const float x = hash (i, 32) + .05f * std::sin (clock * .23f + i), y = hash (i, 33) * .7f + .04f * std::sin (clock * .31f + i * 3.f);
            const float p = .5f + .5f * std::sin (clock * .8f + i * 2.3f);
            glow (dl, ImVec2 (a.x + x * w, a.y + y * h), h * (.05f + .08f * hash (i, 34)), { 120, 190, 220 }, .07f * p * shimmer * light);
        }
        for (int i = 0; i < 9; ++i)   // Wellenlinien: Stroemung
        {
            ImVec2 prev;
            for (int k = 0; k <= 60; ++k)
            {
                const float t = k / 60.f;
                const ImVec2 p (a.x + w * t, a.y + h * (.06f + .11f * i + .035f * std::sin (t * 7.f + flow * .5f + i) + .02f * std::sin (t * 17.f - flow * .8f + i * 3.f)));
                if (k) dl->AddLine (prev, p, col (iris (i * .07f + t * .3f + clock * .02f), .09f * std::sin (kPi * t)), 1.2f * unit);
                prev = p;
            }
        }
    }
    void snow (ImDrawList* dl, ImVec2 a, float w, float h)   // Schwebeteilchen rasen vorbei: man schwimmt vorwaerts
    {
        const ImVec2 eye (a.x + w * .5f + camVX * h * .9f, a.y + h * .5f + camVY * h * .9f);
        for (int i = 0; i < 220; ++i)
        {
            float z = hash (i, 95) - travel * 2.f; z -= std::floor (z);
            z = .06f + .94f * z;
            const float x = (hash (i, 96) - .5f) * w * .22f, y = (hash (i, 97) - .5f) * h * .22f;
            const ImVec2 p (eye.x + x / z, eye.y + y / z), q (eye.x + x / (z + .025f), eye.y + y / (z + .025f));
            const float al = std::min (1.f, camera) * (1.f - z) * ease (z / .15f) * .7f;
            const ImU32 c = col ({ 235, 190, 180 }, al);
            dl->AddLine (q, p, c, (1.f - z) * 2.5f * unit);
            dl->AddCircleFilled (p, (1.f - z) * 2.8f * unit, c, 6);
        }
    }
    void bubbles (ImDrawList* dl, ImVec2 a, float w, float h)
    {
        for (int i = 0; i < 90; ++i)
        {
            float y = hash (i, 41) - clock * (.012f + .03f * hash (i, 42)); y -= std::floor (y);
            const float x = hash (i, 43) + .012f * std::sin (clock * .9f + i);
            const float r = (1.f + 5.f * hash (i, 44) * hash (i, 45)) * unit * (1.f + .5f * smHat * hash (i, 46));
            const ImVec2 p (a.x + x * w, a.y + y * h);
            const Rgb tone = iris (hash (i, 47) * .3f + .45f);
            dl->AddCircle (p, r, col (tone, .2f + .45f * smHat), 12, 1.f);
            dl->AddCircleFilled ({ p.x - r * .35f, p.y - r * .35f }, r * .22f, col ({ 255, 255, 255 }, .45f), 6);
        }
    }

    // ------------------------------------------------------------ das Wesen: eine Form, zwei Gestalten
    void creature (ImDrawList* dl, const Being& g, ImVec2 centre, float R, float m, float roll)
    {
        const float clock = g.own;                                      // eigene Uhr
        const float smPunch = std::max (g.env, this->smPunch * g.seed);  // eigener Puls
        const Kind kd = kind (g);
        const int rings = kd.rings, last = rings - 1;
        const float spread = 5.f / (float) last;                          // viele Ringe liegen dichter
        const int n = g.n, steps = n * (soft > .15f ? 8 : (R > 110.f && rings < 9 ? 20 : 12));
        const float fl = g.own * .8f + g.seed * 40.f, near = std::clamp (g.depth * 1.25f, .3f, 1.f) * fade, lw = std::clamp (R / 200.f, .45f, 1.6f) * (1.f + 1.5f * soft);
        const float spin = clock * .07f * (g.n % 2 ? -1.f : 1.f) + g.seed * 6.f;
        // Schwimmstoss: die Glocke zieht sich im Takt zusammen
        const float stroke = std::pow (std::max (0.f, std::sin (clock * (.6f + 1.8f * g.seed))), 4.f) * .9f + smPunch;
        const float squeeze = 1.f - .14f * stroke, stretch = 1.f + .2f * stroke;
        const float bloomPulse = 1.f + .14f * smPunch + .09f * smBass + .04f * std::sin (clock * 1.6f + g.seed * 9.f);
        const float tilt = g.lean * m + roll * m, ct = std::cos (tilt), st = std::sin (tilt);
        const Rgb deep { 10, 20, 60 };
        const float skinny = std::min (.85f, flesh * .6f);
        const auto tone = [&] (float t) {
            static const Rgb skin[4] = { { 236, 170, 150 }, { 222, 62, 112 }, { 150, 30, 40 }, { 232, 205, 92 } };   // Haut, Pink, Wunde, Fettgelb
            const Rgb meaty = skin[(int) (std::abs (t * 5.f + g.seed * 7.f)) % 4];
            return mix (mix (mix (deep, { 40, 0, 6 }, std::min (1.f, gore)),
                                                  mix (iris (g.hue + t + fl * .02f), mix ({ 120, 0, 14 }, { 255, 70, 60 }, hash ((unsigned) (t * 50.f), 90)), std::min (1.f, gore * .75f)),
                                                  .35f + .65f * near), mix (deep, meaty, near), skinny); };

        const auto screen = [&] (V3 p) {
            const float s = R / (1.f - .16f * p.z);
            const float x = p.x * s, y = p.y * s * kd.tall;
            ImVec2 o (centre.x + x * ct - y * st, centre.y + x * st + y * ct);
            // Brechung: das Wasser verbiegt alles, was man sieht
            const float amp = 7.f * unit * refraction;
            const float wx = std::sin (o.y / (38.f * unit) + clock * 1.9f), wy = std::sin (o.x / (47.f * unit) - clock * 1.4f);
            o.x += wx * amp; o.y += wy * amp * .7f;
            // schwere Ausbeulung: ein Teil des Koerpers sackt prall nach unten
            const float dx = p.x - .45f * std::sin (g.seed * 40.f + g.own * .11f);
            const float full = .5f + .5f * std::sin (g.own * .27f + g.seed * 13.f);
            if (p.y > -.25f) o.y += sacs * R * .75f * full * full * std::exp (-dx * dx * 11.f) * std::min (1.f, p.y + .25f);
            return o; };
        const auto stage = [m] (float layer) { return ease (m * 1.6f - layer * .12f); };   // Schicht fuer Schicht umklappen

        // Ring l an der Stelle th: in der Blume ein flacher Kranz, in der Qualle ein Reif der Glocke
        const auto ringAt = [&] (int l, float th) {
            const float u = n * th, lf = (float) l * spread;
            const float wig = .2f * std::sin (fl * .5f + lf * 1.3f) * std::cos (u + lf) + .11f * std::sin (fl * .31f - lf) * std::cos (2.f * u)
                            + (.05f + .08f * smBass) * std::cos (3.f * u + fl);
            const float an = th + spin + .5f / n * std::sin (2.f * u) * std::sin (fl * .4f + lf);
            const float fr = (.13f + .145f * lf) * (1.f + wig) * bloomPulse
                             * (1.f + .13f * std::sin (2.f * th + g.seed * 30.f + clock * .9f) + .08f * std::sin (3.f * th - clock * 1.7f));   // schief und beulig
            const V3 flower { std::cos (an) * fr, std::sin (an) * fr, 0.f };
            const float phi = .3f + .26f * lf, edge = lf / 5.f;
            const float rb = .82f * std::sin (phi) * (1.f + wig * (.08f + .4f * edge * edge)) * (1.f + (squeeze - 1.f) * (.3f + .7f * edge));
            const float z = std::sin (an) * rb;
            const V3 bell { std::cos (an) * rb, -.8f * std::cos (phi) * stretch + .12f + z * .27f + wig * .12f * edge, z };
            return lerp (flower, bell, stage (lf)); };
        const V3 apex = lerp ({ 0, 0, 0 }, { 0, -.8f * stretch + .12f, 0 }, stage (0));

        glow (dl, centre, R * 1.9f, tone (.1f), (.13f + .12f * smPunch) * near);

        // Faeden: Bluetenboegen <-> Tentakel
        const int sectors = std::max (3, (int) std::lround ((float) n * kd.tentacles));
        const int arcs = sectors * 2;
        for (int k = 0; k < arcs; ++k)
        {
            const int sector = k / 2;
            const float side = k % 2 ? 1.f : -1.f, base = sector * kTau / sectors + spin, sw = side * (.55f + .4f * std::sin (fl * .37f)) * kPi / sectors;
            const float an = base + side * .5f * kPi / sectors;
            const V3 c1 { std::cos (base + sw * 2.2f) * .4f, std::sin (base + sw * 2.2f) * .4f, 0 };
            const float r2 = .8f + .15f * std::sin (fl * .6f);
            const V3 c2 { std::cos (base + sw * 2.f) * r2, std::sin (base + sw * 2.f) * r2, 0 };
            const V3 c3 { std::cos (base) * 1.08f * bloomPulse, std::sin (base) * 1.08f * bloomPulse, 0 };
            const V3 root = ringAt (last, sector * kTau / sectors + side * .25f * kTau / sectors);
            const float len = kd.length * (1.3f + 1.1f * hash ((unsigned) k, (unsigned) (g.seed * 999.f)));
            const int seg = sectors > 24 ? 16 : 26;
            const auto pt = [&] (int s) {
                const float t = (float) s / seg, q = 1.f - t;
                const V3 petal { 3 * q * q * t * c1.x + 3 * q * t * t * c2.x + t * t * t * c3.x, 3 * q * q * t * c1.y + 3 * q * t * t * c2.y + t * t * t * c3.y, 0 };
                const float wave = std::sin (clock * 2.4f - t * 7.f + k * .9f) * .17f * t + std::sin (clock * 1.1f - t * 3.f + sector) * .12f * t;
                const V3 tail { root.x * (1.f - .35f * std::sin (t * 2.4f)) + wave - g.lean * t * t * .7f, root.y + t * len * (2.f - stretch), root.z * (1.f - .3f * t) };
                V3 p = lerp (petal, tail, stage (2.f + 2.f * t));
                p.x -= trail * std::clamp ((g.lx + (g.sx - g.lx) * t) * 5.f, -1.f, 1.f) * t * t;
                p.y -= trail * std::clamp ((g.ly + (g.sy - g.ly) * t) * 4.f, -.8f, .8f) * t * t;
                return p; };
            const Rgb c = tone (.5f + .03f * sector);
            ImVec2 prev = screen (pt (0));
            for (int s = 1; s <= seg; ++s)
            {
                const ImVec2 p = screen (pt (s));
                const float t = (float) s / seg;
                dl->AddLine (prev, p, col (c, (.8f - .55f * t * m) * near), (1.5f - .9f * t * m) * lw);
                prev = p;
            }
            for (int j = 0; j < 3 && soft < .5f; ++j)   // wandernde Lichtperlen
            {
                float q = j / 3.f + fl * .05f + k * .07f; q -= std::floor (q);
                const ImVec2 p = screen (pt ((int) (q * seg)));
                dl->AddCircleFilled (p, (1.f + 2.2f * (1.f - q) + 1.8f * smPunch) * lw, col ({ 255, 248, 225 }, std::sin (kPi * q) * near), 8);
            }
        }

        // Flaechen und Konturen, von aussen nach innen
        for (int l = last; l >= 0; --l)
        {
            const float lf = (float) l * spread;
            const Rgb t0 = tone (lf * .19f), t1 = tone (lf * .19f + .4f);
            const float ml = stage (lf);
            const float outer = (.72f - .05f * lf) * (1.f - ml) + (.12f + .075f * lf) * ml, inner = .28f * (1.f - ml) + .04f * ml;
            ImVec2 o0 = screen (ringAt (l, 0.f)), i0 = screen (l ? ringAt (l - 1, 0.f) : apex);
            for (int i = 1; i <= steps; ++i)
            {
                const float th = i * kTau / steps;
                const ImVec2 o1 = screen (ringAt (l, th)), i1 = screen (l ? ringAt (l - 1, th) : apex);
                tri (dl, i0, col (t1, inner * near), o0, col (t0, outer * near), o1, col (t0, outer * near));
                tri (dl, i0, col (t1, inner * near), o1, col (t0, outer * near), i1, col (t1, inner * near));
                dl->AddLine (o0, o1, col (mix (t0, { 255, 255, 255 }, .45f), near * (l == last ? 1.f : .85f - .3f * ml)), (1.7f + 1.6f * smPunch) * lw * (l == last ? 1.f + .5f * ml : 1.f));
                o0 = o1; i0 = i1;
            }
        }
        if (R > 45.f && soft < .35f)
            for (int l = 1; l < rings; ++l)   // Filigran: innere Konturen und Edelsteine
            {
                const Rgb t = tone ((float) l * spread * .19f + .5f);
                ImVec2 prev;
                for (int i = 0; i <= steps; ++i)
                {
                    const float th = i * kTau / steps;
                    const V3 p = lerp (ringAt (l - 1, th), ringAt (l, th), .7f);
                    const ImVec2 q = screen (p);
                    if (i) dl->AddLine (prev, q, col (t, .6f * near), .8f);
                    prev = q;
                }
                for (int k = 0; k < n * 2; ++k)
                {
                    const ImVec2 q = screen (ringAt (l, k * kPi / n));
                    const float r = (1.8f + 2.8f * (k % 2) + 3.f * smHat) * lw;
                    dl->AddQuadFilled ({ q.x - r, q.y }, { q.x, q.y - r }, { q.x + r, q.y }, { q.x, q.y + r }, col (mix (t, { 255, 255, 255 }, .6f), .9f * near));
                    dl->AddLine (q, screen (ringAt (l - 1, k * kPi / n)), col (t, .4f * near), .8f);
                }
            }

        // Mundarme: kleiner Stern in der Mitte <-> lange gekraeuselte Schleier
        for (int k = 0; k < 5; ++k)
        {
            const float an = k * kTau / 5.f - spin * 1.5f;
            constexpr int seg = 22;
            ImVec2 l0, r0;
            for (int s = 0; s <= seg; ++s)
            {
                const float t = (float) s / seg, curl = std::sin (clock * 1.7f - t * 9.f + k * 2.f);
                const V3 star { std::cos (an + t * 2.2f) * t * .34f, std::sin (an + t * 2.2f) * t * .34f, 0 };
                const V3 veil { std::cos (an) * .16f * (1.f + t) + curl * .14f * t - g.lean * t * t * .5f, -.12f + t * 1.6f, std::sin (an) * .2f };
                V3 p = lerp (star, veil, stage (1.f));
                p.x -= trail * std::clamp (g.sx * 5.f, -1.f, 1.f) * t * t;
                const float wd = (.015f + .08f * m) * (1.f - t) * (1.f + .55f * m * std::sin (t * 28.f - clock * 4.f + k));
                const ImVec2 l1 = screen ({ p.x - wd, p.y, p.z }), r1 = screen ({ p.x + wd, p.y, p.z });
                if (s)
                {
                    const ImU32 f = col (tone (.25f + t * .3f), (.34f - .22f * t) * near);
                    tri (dl, l0, f, r0, f, r1, f); tri (dl, l0, f, r1, f, l1, f);
                    const ImU32 e = col (mix (tone (.25f), { 255, 255, 255 }, .5f), .7f * (1.f - t) * near);
                    dl->AddLine (l0, l1, e, .9f * lw); dl->AddLine (r0, r1, e, .9f * lw);
                }
                l0 = l1; r0 = r1;
            }
        }
        glow (dl, screen (lerp (apex, { 0, -.25f, 0 }, m)), R * (.3f + .1f * smBass), { 255, 236, 200 }, .45f * near);
    }

    static constexpr int kHist = 128;
    std::array<ImVec2, kHist> history {};
    int frame = 0;
    int follow = 0;
    float followT = 0, camX = 0, camY = 0, camVX = 0, camVY = 0, stride = 0, travel = 0;
    std::array<Being, kMax> beings {};
    std::array<int, kMax> sorted {};
    ImVec2 uv, current { 0, 0 };
    float soft = 0, fade = 1;
    unsigned spawns = 0;
    float aspect = 1.78f, unit = 1, clock = 0, flow = 0, morphClock = 0, skip = 0, spinT = 99, moved = 0;
    float punch = 0, smPunch = 0, smBass = 0, smMid = 0, smHat = 0, pkBass = 0, pkMid = 0;
    bool ready = false, dragging = false, kickHeld = false;
};
}
