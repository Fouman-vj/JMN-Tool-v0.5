#pragma once
// Raumansicht wie Space.h: jede Spur ist ein drehender Koerper. X = Pan, Y = Filter (oben Bass weg, unten Hoehen weg), Tiefe = Effekt, Groesse = Pegel.
#include "Engine.h"
#include "imgui.h"
#include "MasterPathGeo.h"
#include "FileDialog.h"
#include "RoomDraw.h"
#include "CodePanel.h"
#include <SDL.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <filesystem>
#include <string>
#include <vector>

struct Room
{
    static constexpr float DZ = .12f, ZD = .08f, BK = .34f, VZ = .5f, kVP = .74f, kDustNear = -.3f, kPanCutDb = 6.f;
    static constexpr int kDust = 90, kLoops = 5;
    struct V3 { float x = 0, y = 0, z = 0; }; struct Pt { float x, y, s; };

    V3 pos[mp::kTracks]; int drag = -1, sel = 0; bool moved = false; float ox = 0, oy = 0; ImVec2 dragStart;
    ImVec2 o; float Wd = 1, Hd = 1, HW = 1, HH = 1;
    mp::MasterPathGeo::PathFn path; float pw = 0, ph = 0;
    int mode = 0;          // 0 Reverb, 1 Echo, 2 Flanger, 3 Reverb + Echo
    float zoom = 29.f;
    CodePanel code;

    Room()
    {
        layout();
        std::srand (7);
        for (auto& p : dust) { p.x = rnd() * 2.4f - 1.2f; p.y = rnd() * 2.2f - 1.1f; p.z = kDustNear + rnd() * (1.f - kDustNear); p.v = .012f + rnd() * .03f; p.r = rnd(); p.c = std::rand() % mp::kFreq; p.a = .35f + rnd() * .65f; p.ph = rnd() * 6.28f; }
    }

    void layout()
    {
        static const float Y[3] = { -.09f, 0.f, .09f }, Z[3] = { 0.f, .03f, .06f };
        for (int i = 0; i < mp::kTracks; ++i) pos[i] = { -.82f + 1.64f * i / (mp::kTracks - 1), Y[i % 3], Z[(i + 1) % 3] };
    }

    static float S (float z) { return 1.f / (1.f + z * (1.f / BK - 1.f)); }
    Pt P (float x, float y, float z) const { const float s = S (z), v = Hd * kVP; return { o.x + Wd / 2 + x * HW * s, o.y + v + (Hd / 2 - y * HH - v) * s, s }; }
    ImVec2 unproject (ImVec2 p, float z) const { const float s = S (z), v = Hd * kVP; return { (p.x - o.x - Wd / 2) / (HW * s), (Hd / 2 - v - (p.y - o.y - v) / s) / HH }; }

    void apply (mp::Engine& eng, int i)
    {
        const V3 p = pos[i]; auto& t = *eng.tracks[(size_t) i];
        const float f = std::round (std::max (0.f, (p.z - ZD) / (1 - ZD)) * 100) / 100;
        t.pan = std::round (p.x * 100) / 100;
        t.killLow  = p.y >  DZ ? std::round (( p.y - DZ) / (1 - DZ) * 90) : 0.f;
        t.killHigh = p.y < -DZ ? std::round (100 - (-p.y - DZ) / (1 - DZ) * 90) : 100.f;
        eng.fxHall[(size_t) i] = (mode == 0 || mode == 3) ? f : 0.f;
        t.fxDecay = (mode == 1 || mode == 3) ? f : 0.f;
        eng.fxFlanger[(size_t) i] = mode == 2 ? f : 0.f;
        // zur Seite geschobene Spuren etwas leiser, ohne einen selbst gesetzten Gain zu verlieren
        const float cur = t.trimDb.load();
        if (std::abs (cur - panTrim[(size_t) i]) > .01f) panOff[(size_t) i] = 0.f;
        const float base = cur - panOff[(size_t) i], want = -std::round (kPanCutDb * std::sqrt (std::abs (t.pan.load())) * 10.f) / 10.f;
        const float trim = mp::jlimit (-24.f, 12.f, base + want);
        panOff[(size_t) i] = trim - base; panTrim[(size_t) i] = trim; t.trimDb = trim;
    }

    // Gegenstueck zu apply(): Koerper dorthin setzen, wo Pan, Filter und Effekt der Spur stehen (nur Achsen, die nicht schon passen)
    void follow (mp::Engine& eng, int i)
    {
        V3& p = pos[i]; auto& t = *eng.tracks[(size_t) i];
        const float pan = t.pan.load(), lo = t.killLow, hi = t.killHigh;
        if (std::abs (pan - std::round (p.x * 100) / 100) > .005f) p.x = mp::jlimit (-1.f, 1.f, pan);
        const float wantLo = p.y >  DZ ? std::round (( p.y - DZ) / (1 - DZ) * 90) : 0.f;
        const float wantHi = p.y < -DZ ? std::round (100 - (-p.y - DZ) / (1 - DZ) * 90) : 100.f;
        if (std::abs (lo - wantLo) > .5f || std::abs (hi - wantHi) > .5f)
            p.y = lo > 0 ? mp::jlimit (-1.f, 1.f, DZ + lo / 90 * (1 - DZ)) : hi < 100 ? -mp::jlimit (-1.f, 1.f, DZ + (100 - hi) / 90 * (1 - DZ)) : 0.f;
        const float hall = eng.fxHall[(size_t) i], echo = t.fxDecay, flang = eng.fxFlanger[(size_t) i], fx = std::max ({ hall, echo, flang });
        const float wantFx = std::round (std::max (0.f, (p.z - ZD) / (1 - ZD)) * 100) / 100;
        if (std::abs (fx - wantFx) > .005f) p.z = fx > 0 ? ZD + fx * (1 - ZD) : 0.f;
    }

    // Datei hineinziehen: auf eine Kugel oder einen Koerper = diese Spur, sonst die erste freie. main ruft das bei SDL_DROPFILE auf.
    bool drop (mp::Engine& eng, const std::string& file)
    {
        const ImVec2 m = ImGui::GetIO().MousePos;
        int i = chipAt (m); if (i < 0) i = hit (m);
        if (i < 0) for (int k = 0; k < mp::kTracks; ++k) if (! eng.tracks[(size_t) k]->hasAudio()) { i = k; break; }
        if (i < 0) i = sel;
        sel = i; return eng.loadFile (i, file);
    }

    void draw (mp::Engine& eng)
    {
        namespace rd = mp::rd;
        pushStyle();

        if (! samplesReady) initSamples (eng);
        const ImVec2 org = ImGui::GetCursorScreenPos(), avail = ImGui::GetContentRegionAvail();
        const float fullW = std::max (400.f, avail.x), fullH = std::max (300.f, avail.y);
        auto* g = ImGui::GetWindowDrawList(); const auto& io = ImGui::GetIO(); const ImVec2 m = io.MousePos;
        g->AddRectFilled (org, { org.x + fullW, org.y + fullH }, rd::u32 (rd::kBg));
        constexpr float kRow = 34, kHead = 76, kBar = 44;
        o = { org.x, org.y + kHead }; Wd = fullW; Hd = std::max (100.f, fullH - kHead - kBar); HW = (Wd / 2 - 6) * 1.15f; HH = Hd / 2 - 6;
        barY = org.y + fullH - kBar; headX = org.x; headY = org.y;
        const float dt = std::min (.05f, std::max (.001f, io.DeltaTime)), tm = (float) ImGui::GetTime(), kf = dt * 60.f;

        meters (eng, kf, dt);
        // Beim Wechsel in diese Ansicht nur die Regler ablesen, nichts am Ton veraendern. Wird hier eine Spur geladen, kommt sie in die Mitte (wie in Space).
        const int frameNo = ImGui::GetFrameCount(); const bool entered = frameNo > lastFrame + 1; lastFrame = frameNo;
        for (int i = 0; i < mp::kTracks; ++i)
        {
            auto d = eng.tracks[(size_t) i]->getData(); const void* key = d.get();
            if (entered) { if (key) follow (eng, i); }
            else if (key != loaded[(size_t) i] && key) { pos[i] = {}; apply (eng, i); }
            loaded[(size_t) i] = key;
        }

        header (eng, org, fullW, kRow);

        // ---------------- Buehne
        ImGui::SetCursorScreenPos (o);
        ImGui::InvisibleButton ("raum", { Wd, Hd }, ImGuiButtonFlags_MouseButtonLeft);
        const bool hovered = ImGui::IsItemHovered(), activated = ImGui::IsItemActivated();
        g->PushClipRect (o, { o.x + Wd, o.y + Hd }, true);
        g->AddRectFilled (o, { o.x + Wd, o.y + Hd }, rd::u32 (rd::kWell));
        dustStep (eng, dt, tm);
        dustDraw (g, false, tm);
        floor (g);
        rd::textC (g, 12, P (-1, 0, .5f).x + 14, P (-1, 0, .5f).y - 12, rd::u32 (rd::kDim), "L");
        rd::textC (g, 12, P (1, 0, .5f).x - 14, P (1, 0, .5f).y - 12, rd::u32 (rd::kDim), "R");

        if (! path || pw != Wd || ph != Hd) { pw = Wd; ph = Hd; path = mp::MasterPathGeo::make ({ Wd, Hd }, mp::MasterPathGeo::uEndForNow (.5f), Hd * kVP, BK); }
        std::array<int, mp::kTracks> ord; for (int i = 0; i < mp::kTracks; ++i) ord[(size_t) i] = i;
        std::sort (ord.begin(), ord.end(), [this] (int a, int b) { return pos[a].z > pos[b].z; });
        const bool hot = mClip;
        const double W = 8.0 * std::pow (60.0, (29.0 - zoom) / 100.0);   // sichtbare Sekunden
        bool masterDone = false; const float R0 = std::min (HW, HH) * .24f;
        bool anySolo = false; for (auto& t : eng.tracks) anySolo |= t->solo.load();
        for (int i : ord)
        {
            if (! masterDone && pos[i].z < VZ) { scope.draw (g, eng, o, Wd, Hd, Wd / W, path, hot); masterDone = true; }
            body (g, eng, i, R0, anySolo, tm, kf);
        }
        if (! masterDone) scope.draw (g, eng, o, Wd, Hd, Wd / W, path, hot);
        dustDraw (g, true, tm);
        nowLine (g);
        table (g, eng);
        {
            float s; mp::Vec v; path (.5f, v, s);
            rd::text (g, 11.5f, { o.x + v.x + 8, o.y + v.y + s * 1.f + Hd * .2f - 16 }, rd::u32 (hot ? rd::kClip : rd::kMaster, .85f),
                      "MASTER " + rd::dbText (mLv) + " dB" + (hot ? "  CLIP  Peak " + rd::dbText (mMx) + " dB" : std::string()));
        }
        bool any = false; for (auto& t : eng.tracks) any |= t->hasAudio();
        if (! any) rd::textC (g, 15, o.x + Wd / 2, o.y + 12, rd::u32 (rd::kInk, .8f), "Noch keine Songs geladen - oben auf einen Kreis klicken, um eine Datei in die Spur zu laden.");
        g->PopClipRect();

        // ---------------- Maus auf der Buehne
        const int h = hovered ? hit (m) : -1;
        if (activated && h >= 0)
        {
            drag = sel = h; moved = false; dragStart = m; const ImVec2 a = unproject (m, pos[h].z); ox = pos[h].x - a.x; oy = pos[h].y - a.y;
        }
        if (drag >= 0)
        {
            if (std::hypot (m.x - dragStart.x, m.y - dragStart.y) >= 5) moved = true;
            if (ImGui::IsMouseDown (0))
            {
                if (moved) { const ImVec2 a = unproject (m, pos[drag].z); pos[drag].x = mp::jlimit (-1.f, 1.f, a.x + ox); pos[drag].y = mp::jlimit (-1.f, 1.f, a.y + oy); apply (eng, drag); }
            }
            else { if (! moved) toggle (eng, drag); drag = -1; }
        }
        if (h >= 0 && ImGui::IsMouseDoubleClicked (0)) { drag = -1; load (eng, h); }
        if (hovered && io.MouseWheel != 0)
        {
            const int k = h >= 0 ? h : sel; sel = k; auto& t = *eng.tracks[(size_t) k]; const float d = io.MouseWheel > 0 ? 1.f : -1.f;
            if (io.KeyAlt) { const bool own = std::abs (t.trimDb.load() - panTrim[(size_t) k]) < .01f; t.trimDb = mp::jlimit (-24.f, 12.f, t.trimDb.load() + d); if (own) panTrim[(size_t) k] = t.trimDb.load(); }
            else if (io.KeyShift) { const float v = t.vol.load(); t.vol = d > 0 ? std::min (1.f, std::max (v * 1.0593f, v + .005f)) : std::max (0.f, std::min (v / 1.0593f, v - .005f)); }
            else { pos[k].z = mp::jlimit (0.f, 1.f, pos[k].z + io.MouseWheel * .08f); apply (eng, k); }
        }

        bar (eng, org, fullW, kBar);
        links (g, eng, tm);
        keys (eng);
        code.init();   // MIDI-Port schon beim Start anlegen, damit der Browser ihn findet

        ImGui::SetCursorScreenPos (org); ImGui::Dummy ({ fullW, fullH });
        popStyle();
    }

private:
    static void pushStyle()
    {
        ImGui::PushStyleColor (ImGuiCol_Button, ImVec4 (.17f, .19f, .24f, 1)); ImGui::PushStyleColor (ImGuiCol_ButtonHovered, ImVec4 (.24f, .27f, .34f, 1)); ImGui::PushStyleColor (ImGuiCol_ButtonActive, ImVec4 (.30f, .34f, .43f, 1));
        ImGui::PushStyleColor (ImGuiCol_FrameBg, ImVec4 (.11f, .13f, .17f, 1)); ImGui::PushStyleColor (ImGuiCol_FrameBgHovered, ImVec4 (.16f, .18f, .24f, 1)); ImGui::PushStyleColor (ImGuiCol_SliderGrab, ImVec4 (.55f, .62f, .75f, 1));
        ImGui::PushStyleVar (ImGuiStyleVar_FrameRounding, 4.f);
    }
    static void popStyle() { ImGui::PopStyleVar(); ImGui::PopStyleColor (6); }

    struct Dust { float x, y, z, v, r, a, ph; int c = 0, t = -1; };
    struct Circ { float x = 0, y = 0, r = -1; };
    std::array<Dust, kDust> dust; std::array<Circ, mp::kTracks> scr;
    std::array<std::array<float, mp::kFreq>, mp::kTracks> tLv {}, tSlow {}, tImp {}; std::array<float, mp::kTracks> tAct {};
    std::array<float, mp::kTracks> lv {}, pk {}, mx {}, sizeS {}, clipFlash {}, panOff {}, panTrim {};
    std::array<const void*, mp::kTracks> loaded {}; int lastFrame = -10;
    float mLv = 0, mPk = 0, mMx = 0, lvSlow = 0, impulse = 0, pkHold = 0; bool mClip = false;
    std::array<float, mp::kTracks> clipAge {}; float mClipAge = 0;
    std::array<std::string, mp::kSamples> names; bool samplesReady = false;
    std::array<int, kLoops> loopPos { -1, -1, -1, -1, -1 }; int nextLoop = 0; std::array<int, mp::kSamples> taps {}; std::array<double, mp::kSamples> tapT {};
    float barY = 0, headX = 0, headY = 0, linkPhase = 0; bool bracketDown[2] { false, false };
    mp::rd::Scope scope;

    static float rnd() { return (float) std::rand() / (float) RAND_MAX; }
    static const char* slotLabel (int i) { static const char* K[mp::kSamples] = { "Q", "W", "E", "R", "T", "Z", "U", "I", "O", "P", "\xc3\x9c", "\xc2\xa8" }; return K[i]; }
    static std::string stem (const std::string& n) { const auto d = n.rfind ('.'); return d == std::string::npos ? n : n.substr (0, d); }
    static const char* audioFilter() { return "Audio | *.wav *.mp3 *.flac"; }

    void toggle (mp::Engine& eng, int i) { auto& t = *eng.tracks[(size_t) i]; if (! t.hasAudio()) return; if (t.playing) t.pause(); else t.start (t.effPos()); }
    void load (mp::Engine& eng, int i) { const std::string f = mp::chooseFile ("Song in Spur laden", audioFilter()); if (! f.empty()) eng.loadFile (i, f); }

    static constexpr float kChip = mp::kTracks > 16 ? 28.f : 32.f;   // Abstand der Nummern-Kreise
    static constexpr float kChipR = kChip < 32.f ? 12.5f : 14.f;
    ImVec2 chip (int i) const { return { headX + 10 + 56 + i * kChip + 14, headY + 17 }; }
    ImVec2 sampleC (int i) const { return { headX + 84 + i * 32.f + 14, barY + 22 }; }
    static bool inC (ImVec2 m, ImVec2 c, float r) { return std::hypot (m.x - c.x, m.y - c.y) <= r; }
    int chipAt (ImVec2 m) const { for (int i = 0; i < mp::kTracks; ++i) if (inC (m, chip (i), kChip / 2)) return i; return -1; }
    int hit (ImVec2 m) const
    {
        auto in = [&] (int i) { const Circ& s = scr[(size_t) i]; return s.r > 0 && std::hypot (m.x - s.x, m.y - s.y) <= s.r + 3; };
        if (in (sel)) return sel; int b = -1; float bz = 9; for (int i = 0; i < mp::kTracks; ++i) if (in (i) && pos[i].z < bz) { b = i; bz = pos[i].z; } return b;
    }

    void meters (mp::Engine& eng, float kf, float dt)
    {
        const float decay = std::pow (.9f, kf);
        for (int i = 0; i < mp::kTracks; ++i)
        {
            const float p = eng.roomPeak[(size_t) i].take();
            lv[(size_t) i] = std::max (p, lv[(size_t) i] * decay); pk[(size_t) i] = std::max (p, pk[(size_t) i] - dt * .25f); mx[(size_t) i] = std::max (mx[(size_t) i], p);
            // rote Peak-Anzeige 3 s nach dem letzten Clipping zuruecksetzen
            float& since = clipAge[(size_t) i];
            since = p >= .999f ? 0.f : since + dt;
            if (since > 3.f && mx[(size_t) i] >= .999f) mx[(size_t) i] = p;
            if (! eng.tracks[(size_t) i]->hasAudio()) mx[(size_t) i] = 0;
        }
        const float p = eng.roomMaster.take();
        mLv = std::max (p, mLv * decay); mPk = std::max (p, mPk - dt * .25f); mMx = std::max (mMx, p); if (p >= .999f) mClip = true;
        mClipAge = p >= .999f ? 0.f : mClipAge + dt;
        if (mClip && mClipAge > 3.f) { mClip = false; mMx = p; }
    }

    void header (mp::Engine& eng, ImVec2 org, float fullW, float kRow)
    {
        namespace rd = mp::rd;
        auto* g = ImGui::GetWindowDrawList(); const ImVec2 m = ImGui::GetIO().MousePos;
        rd::text (g, 13, { org.x + 14, org.y + 10 }, rd::u32 (rd::kInk, .8f), "Tracks");
        for (int i = 0; i < mp::kTracks; ++i)
        {
            const ImVec2 c = chip (i); auto& t = *eng.tracks[(size_t) i]; const bool has = t.hasAudio();
            // dunkle Flaeche, Spurfarbe als Ring, weisse Ziffer: auf jeder Farbe lesbar (auch Gelb und Gruen)
            if (has) g->AddCircleFilled (c, kChipR, rd::u32 (rd::dark (rd::roomColour (i), 1.4f)));
            g->AddCircle (c, kChipR - 1, rd::u32 (rd::roomColour (i), has ? 1.f : .6f), 0, has ? 2.f : 1.5f);
            if (i == sel) g->AddCircle (c, kChipR + 1.5f, rd::u32 (rd::kInk), 0, 2.f);
            const std::string num = std::to_string (i + 1);
            for (float dx : { 0.f, .6f }) rd::textC (g, 17, c.x + dx, c.y, rd::u32 ({ 1, 1, 1 }, has ? 1.f : .85f), num);   // zweimal = etwas fetter
            ImGui::PushID (i); ImGui::SetCursorScreenPos ({ c.x - 14, c.y - 14 });
            if (ImGui::InvisibleButton ("chip", { 28, 28 })) { sel = i; if (! has) load (eng, i); else toggle (eng, i); }
            if (ImGui::IsItemHovered())
            {
                if (ImGui::IsMouseClicked (1) && has) { sel = i; t.pause(); t.setData (nullptr); }
                if (ImGui::IsMouseDoubleClicked (0)) { sel = i; load (eng, i); }
                if (has) { auto d = t.getData(); if (d) ImGui::SetTooltip ("%s\nRechtsklick: entfernen, Doppelklick: andere Datei", d->name.c_str()); }
            }
            ImGui::PopID();
        }
        float x = org.x + 10 + 56 + mp::kTracks * kChip + 10;
        auto label = [&] (const char* s, float w) { rd::text (g, 13, { x, org.y + 10 }, rd::u32 (rd::kInk), s); x += w; ImGui::SetCursorScreenPos ({ x, org.y + 5 }); ImGui::SetNextItemWidth (100); };
        label ("Depth", 46); ImGui::SetNextItemWidth (120);
        if (ImGui::Combo ("##mode", &mode, "Reverb\0Echo\0Flanger\0Reverb + Echo\0")) for (int i = 0; i < mp::kTracks; ++i) apply (eng, i);
        x += 130; label ("Master", 52); float mv = eng.masterVol.load(); if (ImGui::SliderFloat ("##master", &mv, 0, 1, "")) eng.masterVol = mv;
        x += 110; label ("Zoom", 40); ImGui::SliderFloat ("##zoom", &zoom, 0, 100, ""); if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked (0)) zoom = 29;
        x += 110;
        const float mw = 130, u = rd::levelToUnit (mLv), up = rd::levelToUnit (mPk);
        for (int i = 0; i < 22; ++i)
        {
            const float f = (i + .5f) / 22, sw = mw / 22;
            const rd::Col c = f < .68f ? rd::bright (rd::kOk, .25f) : f < .8f ? rd::kWarn : f < .92f ? rd::Col { .94f, .54f, .14f } : rd::kClip;
            g->AddRectFilled ({ x + i * sw + 1, org.y + 10 }, { x + (i + 1) * sw - 1, org.y + 24 }, rd::u32 (f <= u ? c : rd::kWell));
        }
        g->AddRectFilled ({ x + std::min (mw - 2, up * mw), org.y + 8 }, { x + std::min (mw - 2, up * mw) + 2, org.y + 26 }, rd::u32 (rd::kInk));
        ImGui::SetCursorScreenPos ({ x, org.y + 6 }); if (ImGui::InvisibleButton ("meter", { mw, 22 })) { mClip = false; mMx = 0; }
        x += mw + 10;
        const std::string txt = rd::dbText (mLv) + " dB \xc2\xb7 Peak " + rd::dbText (mMx) + " dB";
        if (x + rd::textSize (13, txt).x < org.x + fullW - 8) rd::text (g, 13, { x, org.y + 10 }, rd::u32 (mClip ? rd::kClip : rd::kInk), txt);
        ImGui::SetCursorScreenPos ({ org.x + fullW - 100, org.y + kRow + 4 }); if (ImGui::Button ("Rearrange", { 90, 24 })) { layout(); for (int i = 0; i < mp::kTracks; ++i) apply (eng, i); }
        (void) m;
        g->AddRectFilled ({ org.x, org.y + kRow }, { org.x + fullW, org.y + kRow + 1 }, rd::u32 (rd::kGrid, .25f));
        g->PushClipRect (org, { org.x + fullW - 108, org.y + 76 }, true);
        const rd::Col help { .76f, .79f, .85f };
        rd::text (g, 14, { org.x + 12, org.y + kRow + 5 }, rd::u32 (help), "Klick = Start/Stopp \xc2\xb7 Doppelklick = Datei \xc2\xb7 ziehen: links/rechts = Pan, oben/unten = Frequenz");
        rd::text (g, 14, { org.x + 12, org.y + kRow + 23 }, rd::u32 (help), "Mausrad = Tiefe (FX) \xc2\xb7 Shift+Rad = Pegel \xc2\xb7 Alt+Rad = Gain \xc2\xb7 Pfeiltasten = fein");
        g->PopClipRect();
    }

    void floor (ImDrawList* g)
    {
        namespace rd = mp::rd;
        const Pt a = P (-1, -1, 0), b = P (1, -1, 0), c = P (1, -1, 1), d = P (-1, -1, 1);
        const ImU32 n = rd::u32 (rd::kPanel, .3f), f = rd::u32 (rd::kPanel, 0.f);
        rd::quad (g, { a.x, a.y }, { b.x, b.y }, { c.x, c.y }, { d.x, d.y }, n, n, f, f);
        for (int k = 0; k <= 8; ++k)
        {
            const float x = -1 + k * .25f, z = k / 8.f;
            const Pt p0 = P (x, -1, 0), p1 = P (x, -1, 1), q0 = P (-1, -1, z), q1 = P (1, -1, z);
            g->AddLine ({ p0.x, p0.y }, { p1.x, p1.y }, rd::u32 (rd::kGrid, .11f));
            g->AddLine ({ q0.x, q0.y }, { q1.x, q1.y }, rd::u32 (rd::kGrid, .13f * (1 - z * .7f)));
        }
    }

    // 0 = still, 1 = hoerbar (ab etwa -32 dB voll, unter -48 dB nichts)
    static float sounding (float level) { return std::min (1.f, mp::rd::levelToUnit (level) * 3.f); }

    void dustStep (mp::Engine& eng, float dt, float tm)
    {
        const float lvM = std::min (1.f, mLv);
        lvSlow += (lvM - lvSlow) * .06f; impulse = std::max (impulse * .8f, mp::jlimit (0.f, 1.f, (lvM - lvSlow) * 5.f));
        std::vector<int> act;
        for (int i = 0; i < mp::kTracks; ++i)
        {
            float top = 0; auto& t = *eng.tracks[(size_t) i];
            for (int k = 0; k < mp::kFreq; ++k)
            {
                const float db = 20.f * std::log10 (eng.bandLv[(size_t) i][(size_t) k].load() + 1e-6f) + 3.f * k, v = mp::jlimit (0.f, 1.f, (db + 56.f) / 46.f);
                float& l = tLv[(size_t) i][(size_t) k]; float& s = tSlow[(size_t) i][(size_t) k]; float& im = tImp[(size_t) i][(size_t) k];
                l += (v - l) * .5f; s += (v - s) * .06f; im = std::max (im * .8f, mp::jlimit (0.f, 1.f, (v - s) * 5.f)); top = std::max (top, l);
            }
            tAct[(size_t) i] = std::max (tAct[(size_t) i] * .97f, top);
            if (t.hasAudio() && t.playing) act.push_back (i);
        }
        for (auto& p : dust)
        {
            p.z -= p.v * (1 + lvM * 3 + impulse * 8) * dt; p.x += std::sin (tm * .35f + p.ph) * .0006f; p.y += std::cos (tm * .3f + p.ph * 1.3f) * .0006f;
            if (p.z < kDustNear) { p.z += 1.f - kDustNear; p.x = rnd() * 2.4f - 1.2f; p.y = rnd() * 2.2f - 1.1f; p.c = std::rand() % mp::kFreq; if (! act.empty()) p.t = act[(size_t) std::rand() % act.size()]; }
            if (! act.empty() && (p.t < 0 || tAct[(size_t) p.t] < .02f || (p.z > .8f && rnd() < .03f))) p.t = act[(size_t) std::rand() % act.size()];
        }
        std::sort (dust.begin(), dust.end(), [] (const Dust& a, const Dust& b) { return a.z > b.z; });
    }
    void dustDraw (ImDrawList* g, bool front, float tm)
    {
        namespace rd = mp::rd;
        static const float bandSize[mp::kFreq] = { 1.f, .9f, .78f, .66f, .55f, .45f, .36f, .28f };
        const float ref = std::min (Wd, Hd * 1.7f), lvM = std::min (1.f, mLv);
        for (auto& p : dust)
        {
            if ((p.z < 0.f) != front) continue;
            const Pt q = P (p.x, p.y, p.z); const float bl = std::pow (std::max (0.f, 1 - p.z), 1.3f);
            const float b2 = p.t >= 0 ? tLv[(size_t) p.t][(size_t) p.c] : 0.f, bi = p.t >= 0 ? tImp[(size_t) p.t][(size_t) p.c] : 0.f;
            const float rad = std::min (ref * .1f, ref * (.007f + .05f * p.r * p.r) * bandSize[p.c] * 1.6f * q.s * (1.f + bl * .6f) * (1.f + lvM * .1f + b2 * .5f + bi * .7f));
            const float a0 = std::min (.85f, (.16f + p.a * .22f) * (1.f - bl * .35f) * mp::jlimit (0.f, 1.f, (p.z - kDustNear) / .15f) * (.4f + b2 * 1.1f + bi * 1.2f));
            if (a0 < .01f || rad < .6f) continue;
            const float nr = 1.f - p.z, sf = mp::jlimit (0.f, 1.f, (nr - .2f) / .75f), soft = sf * sf * (3 - 2 * sf);
            const float op = .5f * std::min (1.f, a0 * (1.f + bi * .5f));
            rd::softDisc (g, { q.x, q.y }, rad, p.t >= 0 ? rd::bright (rd::roomColour (p.t), .25f) : rd::kDim, op * .55f, op * (.75f - .4f * soft), .75f - .35f * soft);
        }
    }

    void body (ImDrawList* g, mp::Engine& eng, int i, float R0, bool anySolo, float tm, float kf)
    {
        namespace rd = mp::rd;
        auto& t = *eng.tracks[(size_t) i]; scr[(size_t) i] = {}; if (! t.hasAudio()) { clipFlash[(size_t) i] = 0; return; }
        auto d = t.getData(); if (! d) return;
        const float level = lv[(size_t) i];
        sizeS[(size_t) i] += (rd::levelToUnit (level) - sizeS[(size_t) i]) * std::min (1.f, .2f * kf);
        // Puls: Anschlaege in den drei tiefen Baendern dieser Spur (Kick, Bass), Mitten etwas schwaecher
        const auto& im = tImp[(size_t) i];
        const float beat = std::min (1.f, std::max ({ im[0], im[1], im[2], .7f * im[3], .7f * im[4] })) * sounding (level);
        const V3 p = pos[i]; const Pt c = P (p.x, p.y, p.z); const float r = R0 * c.s * (.55f + .75f * sizeS[(size_t) i]) * (1.f + .25f * beat), f = std::max (0.f, (p.z - ZD) / (1 - ZD));
        const bool on = ! anySolo || t.solo; const rd::Col hc = rd::roomColour (i);
        const double len = d->length / std::max (1e-6, (double) t.rate());
        const auto rot = rd::Body::rotation (i, len > 1e-3 ? (float) (t.effPos() / len) : 0.f);
        const auto& shape = rd::Body::forTrack (i);
        float& cf = clipFlash[(size_t) i]; cf = (level >= .98f || pk[(size_t) i] >= .999f) ? 1.f : cf * std::pow (.965f, kf);
        scr[(size_t) i] = { c.x, c.y, r };
        const Pt fl = P (p.x, -1, p.z);
        rd::softDisc (g, { fl.x, fl.y }, r * 1.4f, { 0, 0, 0 }, on ? .8f : .45f, on ? .5f : .28f, .5f, .3f);
        if (i == sel) g->AddEllipse ({ fl.x, fl.y }, { r * 1.1f, r * .28f }, rd::u32 (rd::kInk, .9f), 0, 0, 1.5f);
        for (float y = c.y + r; y < fl.y; y += 8) g->AddLine ({ c.x, y }, { c.x, std::min (fl.y, y + 4) }, rd::u32 (hc, on ? .45f : .2f), 1.2f);
        g->AddEllipseFilled ({ fl.x, fl.y }, { 2.5f, 1.f }, rd::u32 (hc, on ? .45f : .2f));
        if (f > .02f && on && t.playing)
        {
            if (mode == 0 || mode == 3) for (int k = 0; k < 3; ++k)   // Hall-Ringe springen mit den Anschlaegen auf
            {
                const float rr = r * (1.15f + (k / 3.f + beat * .35f) * (.6f + 1.6f * f));
                g->AddCircle ({ c.x, c.y }, rr, rd::u32 (rd::bright (hc, .3f), beat * (1.f - k / 3.f) * .7f * std::min (1.f, f * 1.5f)), 0, 2.f);
            }
            if (mode == 1 || mode == 3) for (int j = 3; j >= 1; --j)
            {
                const Pt e = P (p.x, p.y, std::min (1.f, p.z + .06f * j)); const float rr = R0 * e.s * (.55f + .75f * sizeS[(size_t) i]);
                const float a = .5f * std::min (1.f, f * 1.5f) * (1 - .2f * j);
                shape.draw (g, { e.x, e.y }, rr * 1.15f, rd::Body::heightVariation (i), hc, a, hc, 0.f, rot);
            }
        }
        if (level > .003f) rd::softDisc (g, { c.x, c.y }, r * (1.25f + level * .8f), hc, std::min (1.f, level * 1.5f) * .5f, std::min (1.f, level * 1.5f) * .22f, .55f);
        const float hMul = rd::Body::heightVariation (i) * (.8f + .55f * sizeS[(size_t) i]) * (1.f + .2f * beat);
        rd::Col ic { 1, 1, 1 };
        if (t.trimDb.load() < 0) ic = { .29f, .64f, .88f };
        if (cf > .02f) ic = rd::mix (ic, rd::kClip, std::min (1.f, .35f + .65f * cf));
        const float ba = on ? 1.f : .35f;
        shape.draw (g, { c.x, c.y }, r * 1.15f, hMul, hc, ba * .8f, ic, ba * .45f, rot);
        if (r > 14)
        {
            const std::string base = stem (d->name); const auto sep = base.find (" - ");
            const float fs = mp::jlimit (11.f, 14.f, r * .22f), lh = fs * 1.25f; float y = c.y + r * .95f + lh * .5f;
            auto line = [&] (const std::string& s, float al) { rd::textC (g, fs, c.x, y, rd::u32 (rd::kInk, on ? al : al * .4f), s); y += lh; };
            if (sep != std::string::npos && sep > 0) { line (base.substr (0, sep), .8f); line (base.substr (sep + 3), .95f); } else line (base, .95f);
        }
        if (cf > .02f)
        {
            rd::softDisc (g, { c.x, c.y }, r * (1.35f + .45f * cf), rd::kClip, .55f * cf, .3f * cf, .6f);
            if (cf > .15f && r > 12) rd::textC (g, 13, c.x, c.y - r * 1.22f - 9, rd::u32 (rd::kClip, std::min (1.f, .35f + .65f * cf)), "CLIP");
        }
    }

    void nowLine (ImDrawList* g)
    {
        namespace rd = mp::rd;
        float s; mp::Vec v; path (.5f, v, s);
        const float level = std::min (1.f, mLv), hh = Hd * .2f, x = o.x + v.x, y = o.y + v.y;
        auto vline = [&] (float w, float a)
        {
            const ImU32 z = rd::u32 (rd::kAccent, 0), c = rd::u32 (rd::kAccent, a);
            rd::quad (g, { x - w / 2, y - hh }, { x + w / 2, y - hh }, { x + w / 2, y }, { x - w / 2, y }, z, z, c, c);
            rd::quad (g, { x - w / 2, y }, { x + w / 2, y }, { x + w / 2, y + hh }, { x - w / 2, y + hh }, c, c, z, z);
        };
        vline (9, .12f + .2f * level); vline (3, .3f + .3f * level); vline (1.2f, .7f + .3f * level);
        rd::softDisc (g, { x, y }, 9 + 8 * level, rd::kAccent, .6f + .4f * level, .3f, .5f);
        g->AddCircleFilled ({ x, y }, 2.f, IM_COL32 (255, 255, 255, 230));
    }

    ImVec2 pathStart() const { float s; mp::Vec v; path (0.f, v, s); return { o.x + v.x, o.y + v.y }; }

    void table (ImDrawList* g, mp::Engine& eng)
    {
        namespace rd = mp::rd;
        std::vector<int> rows; for (int i = 0; i < mp::kTracks; ++i) { auto& t = *eng.tracks[(size_t) i]; if (t.hasAudio() && t.playing) rows.push_back (i); }
        if (rows.empty()) return;
        const float tw = 744, rh = 17, hh = 24; const ImVec2 s0 = pathStart();
        const float px = std::max (o.x + 4, s0.x - 15), py = std::max (o.y + 4, s0.y - 11), th = hh + rows.size() * rh + 6;
        g->AddRectFilled ({ px, py }, { px + tw, py + th }, rd::u32 (rd::kBg, .86f), 6.f);
        g->AddRect ({ px, py }, { px + tw, py + th }, rd::u32 (rd::kGrid, .25f), 6.f);
        static const struct { const char* n; float x; } H[] = { { "TRACK", 29 }, { "LIVE", 150 }, { "dB", 214 }, { "PEAK", 249 }, { "LEVEL", 298 }, { "GAIN", 349 }, { "PAN", 397 }, { "FILTER", 430 }, { "FX", 532 }, { "TIMELINE", 566 } };
        for (auto& h : H) rd::text (g, 11, { px + h.x, py + 5 }, rd::u32 (rd::kDim), h.n);
        g->AddRectFilled ({ px + 6, py + hh - 3 }, { px + tw - 6, py + hh - 2 }, rd::u32 (rd::kGrid, .2f));
        float y = py + hh;
        for (int i : rows)
        {
            auto& t = *eng.tracks[(size_t) i]; auto d = t.getData(); if (! d) continue;
            const float level = lv[(size_t) i]; const ImU32 ink = rd::u32 (rd::kInk);
            auto cell = [&] (float x, const std::string& s, ImU32 c) { rd::text (g, 12, { px + x, y + 2 }, c, s); };
            g->AddCircleFilled ({ px + 15, y + 8 }, 4, rd::u32 (rd::roomColour (i)));
            if (clipFlash[(size_t) i] > .05f) g->AddCircle ({ px + 15, y + 8 }, 5.5f, rd::u32 (rd::kClip), 0, 1.5f);
            g->PushClipRect ({ px + 29, y }, { px + 147, y + rh }, true); cell (29, stem (d->name), ink); g->PopClipRect();
            g->AddRectFilled ({ px + 150, y + 6 }, { px + 204, y + 10 }, rd::u32 (rd::kWell));
            g->AddRectFilled ({ px + 150, y + 6 }, { px + 150 + 54 * rd::levelToUnit (level), y + 10 }, rd::u32 (level >= .98f ? rd::kClip : level >= .9f ? rd::kWarn : rd::bright (rd::kOk, .3f)));
            const float pkx = px + 150 + 54 * rd::levelToUnit (pk[(size_t) i]); g->AddRectFilled ({ pkx - 1, y + 4 }, { pkx + .5f, y + 12 }, ink);
            cell (208, rd::dbText (level), ink);
            cell (249, rd::dbText (mx[(size_t) i]), mx[(size_t) i] >= .999f ? rd::u32 (rd::kClip) : ink);
            const float tr = t.trimDb.load(), pn = t.pan.load(), fx = std::max ({ eng.fxHall[(size_t) i].load(), t.fxDecay.load(), eng.fxFlanger[(size_t) i].load() });
            cell (298, rd::dbText (t.vol.load()), ink);
            char b[32]; std::snprintf (b, sizeof b, "%+.1f", tr); cell (349, tr == 0 ? std::string ("0") : std::string (b), ink);
            cell (397, std::abs (pn) < .005f ? std::string ("M") : (pn < 0 ? "L" : "R") + std::to_string ((int) std::lround (std::abs (pn) * 100)), ink);
            const float kl = t.killLow.load(), kh = t.killHigh.load();
            cell (430, kl > 0 ? "Bass -" + std::to_string ((int) kl) : kh < 100 ? "H\xc3\xb6hen -" + std::to_string ((int) (100 - kh)) : std::string ("voll"), ink);
            cell (520, std::to_string ((int) std::lround (fx * 100)) + " %", ink);
            const double len = d->length / std::max (1e-6, (double) t.rate()), cur = std::max (0.0, std::min (len, (double) t.effPos()));
            const float fr = len > 0 ? (float) (cur / len) : 0.f, tx = px + 566, ty = y + 6;
            g->AddRectFilled ({ tx, ty }, { tx + 84, ty + 4 }, rd::u32 (rd::kWell), 2);
            g->AddRectFilled ({ tx, ty }, { tx + std::max (2.f, 84 * fr), ty + 4 }, rd::u32 (rd::roomColour (i)), 2);
            g->AddRectFilled ({ tx + 84 * fr - 1, ty - 2 }, { tx + 84 * fr + 1, ty + 6 }, ink);
            cell (658, rd::timeText (cur) + " / " + rd::timeText (len), ink);
            y += rh;
        }
    }

    // gestrichelte Linie vom Nummern-Kreis zum Anfang der Wellenform-Bahn; laeuft die Spur, wandern die Striche
    void links (ImDrawList* g, mp::Engine& eng, float)
    {
        namespace rd = mp::rd;
        const ImVec2 e = pathStart();
        linkPhase = std::fmod (linkPhase + std::min (ImGui::GetIO().DeltaTime * 45.f, 5.f), 14.f);
        for (int i = 0; i < mp::kTracks; ++i)
        {
            auto& t = *eng.tracks[(size_t) i]; if (! t.hasAudio()) continue;
            const ImVec2 a { chip (i).x, chip (i).y + 14 };
            constexpr int N = 48; ImVec2 pts[N + 1]; float cum[N + 1] = {};
            for (int k = 0; k <= N; ++k)
            {
                const float u = k / (float) N, v = 1 - u;
                pts[k] = { (v * v + 2 * v * u) * a.x + u * u * e.x, v * v * a.y + (2 * v * u + u * u) * e.y };
                if (k) cum[k] = cum[k - 1] + std::hypot (pts[k].x - pts[k - 1].x, pts[k].y - pts[k - 1].y);
            }
            const float L = cum[N]; if (L < 2) continue;
            auto at = [&] (float d) { int k = 1; while (k < N && cum[k] < d) ++k; const float dd = cum[k] - cum[k - 1], f = dd > 0 ? (d - cum[k - 1]) / dd : 0; return ImVec2 (pts[k - 1].x + (pts[k].x - pts[k - 1].x) * f, pts[k - 1].y + (pts[k].y - pts[k - 1].y) * f); };
            const bool run = t.playing;
            const float dash = run ? 8.f : 1.2f, per = run ? 14.f : 5.2f;
            const ImU32 col = rd::u32 (rd::roomColour (i), run ? .9f : .4f);
            for (float d = (run ? linkPhase : 0.f) - per; d < L; d += per)
            {
                const float d0 = std::max (0.f, d), d1 = std::min (L, d + dash); if (d1 - d0 < .3f) continue;
                if (rd::fits (g, 8)) g->AddLine (at (d0), at (d1), col, run ? 1.9f : 1.2f);
            }
            g->AddCircleFilled (e, run ? 3.f : 2.f, col);
        }
    }

    // ---------------- Samples unten
    float loopX (int p) const { return headX + Wd - 28 - p * 32.f; }
    bool isLoop (int s) const { for (int p : loopPos) if (p == s) return true; return false; }
    void releaseLoop (mp::Engine& eng, int s) { for (int& p : loopPos) if (p == s) p = -1; eng.sampleStop (s); }
    void sampleClicked (mp::Engine& eng, int s)
    {
        if (! eng.hasSample (s)) return;
        if (isLoop (s)) { if (eng.samplePlaying (s)) eng.sampleStop (s); else eng.samplePlay (s, true); return; }
        const double now = ImGui::GetTime();
        taps[(size_t) s] = now - tapT[(size_t) s] < .9 ? taps[(size_t) s] + 1 : 1; tapT[(size_t) s] = now;
        eng.samplePlay (s, false);
        if (taps[(size_t) s] >= 3)
        {
            taps[(size_t) s] = 0;
            int slot = -1; for (int p = 0; p < kLoops; ++p) if (loopPos[(size_t) p] < 0) { slot = p; break; }
            if (slot < 0) { slot = nextLoop; releaseLoop (eng, loopPos[(size_t) slot]); }
            nextLoop = (slot + 1) % kLoops; loopPos[(size_t) slot] = s; eng.samplePlay (s, true);
        }
    }

    void bar (mp::Engine& eng, ImVec2 org, float fullW, float kBar)
    {
        namespace rd = mp::rd;
        auto* g = ImGui::GetWindowDrawList();
        g->AddRectFilled ({ org.x, barY }, { org.x + fullW, barY + 1 }, rd::u32 (rd::kGrid, .25f));
        rd::text (g, 13, { org.x + 14, barY + 15 }, rd::u32 (rd::kInk, .8f), "Samples");
        int hv = -1;
        auto knob = [&] (int id, ImVec2 c, int s, bool filled, bool on, float alpha)
        {
            const rd::Col k = rd::roomColour (s);
            if (on) rd::softDisc (g, c, 21, k, .35f + .25f * std::min (1.f, mLv), .3f, .65f);
            if (filled) g->AddCircleFilled (c, 14, rd::u32 (rd::dark (k, 1.4f), alpha));
            g->AddCircle (c, 13, rd::u32 (k, filled ? alpha : .6f), 0, filled ? 2.f : 1.5f);
            if (on) g->AddCircle (c, 15.5f, rd::u32 (rd::kInk), 0, 2.f);
            for (float dx : { 0.f, .6f }) rd::textC (g, 17, c.x + dx, c.y, rd::u32 ({ 1, 1, 1 }, filled ? 1.f : .85f), slotLabel (s));
            ImGui::PushID (id); ImGui::SetCursorScreenPos ({ c.x - 14, c.y - 14 }); ImGui::InvisibleButton ("s", { 28, 28 });
            const bool h = ImGui::IsItemHovered(); ImGui::PopID(); return h;
        };
        for (int i = 0; i < mp::kSamples; ++i)
            if (knob (100 + i, sampleC (i), i, eng.hasSample (i), eng.samplePlaying (i), 1.f)) { hv = i; if (ImGui::IsMouseClicked (0)) sampleClicked (eng, i); }
        for (int p = 0; p < kLoops; ++p)
        {
            const int s = loopPos[(size_t) p]; if (s < 0) continue; const bool pl = eng.samplePlaying (s);
            if (knob (200 + p, { loopX (p), barY + 22 }, s, true, pl, pl ? 1.f : .4f))
            {
                if (ImGui::IsMouseClicked (0)) sampleClicked (eng, s);
                if (ImGui::IsMouseClicked (1)) releaseLoop (eng, s);
            }
        }
        const float after = org.x + 84 + mp::kSamples * 32.f + 10, endX = loopX (kLoops - 1) - 24;
        const std::string info = hv >= 0 ? names[(size_t) hv] : std::string();
        g->PushClipRect ({ after, barY }, { std::max (after, endX), barY + kBar }, true); rd::text (g, 14, { after, barY + 14 }, rd::u32 (rd::kInk), info); g->PopClipRect();
    }

    void keys (mp::Engine& eng)
    {
        const auto& io = ImGui::GetIO();
        if (io.WantTextInput || ! ImGui::IsWindowFocused (ImGuiFocusedFlags_RootAndChildWindows) || io.KeyCtrl || io.KeySuper || io.KeyAlt) return;
        static const ImGuiKey K[10] = { ImGuiKey_Q, ImGuiKey_W, ImGuiKey_E, ImGuiKey_R, ImGuiKey_T, ImGuiKey_Z, ImGuiKey_U, ImGuiKey_I, ImGuiKey_O, ImGuiKey_P };
        for (int i = 0; i < 10; ++i) if (ImGui::IsKeyPressed (K[i], false)) sampleClicked (eng, i);
        const Uint8* sdl = SDL_GetKeyboardState (nullptr);   // Ue und ¨ auf der Schweizer Tastatur
        const bool br[2] = { sdl[SDL_SCANCODE_LEFTBRACKET] != 0, sdl[SDL_SCANCODE_RIGHTBRACKET] != 0 };
        for (int i = 0; i < 2; ++i) { if (br[i] && ! bracketDown[i]) sampleClicked (eng, 10 + i); bracketDown[i] = br[i]; }
        V3& p = pos[sel]; const float d = io.KeyShift ? .01f : .03f; bool changed = false;
        auto step = [&] (ImGuiKey k, float& v, float by, float lo) { if (ImGui::IsKeyPressed (k)) { v = mp::jlimit (lo, 1.f, v + by); changed = true; } };
        step (ImGuiKey_LeftArrow, p.x, -d, -1); step (ImGuiKey_RightArrow, p.x, d, -1); step (ImGuiKey_UpArrow, p.y, d, -1); step (ImGuiKey_DownArrow, p.y, -d, -1);
        step (ImGuiKey_PageUp, p.z, d, 0); step (ImGuiKey_PageDown, p.z, -d, 0);
        if (changed) apply (eng, sel);
    }

    // ---- 12 Plaetze: Dateien aus <Benutzerdaten>/Mischpult/Samples, fehlende werden durch Grundsounds ersetzt
    static std::filesystem::path sampleFolder()
    {
        namespace fs = std::filesystem;
       #if defined(_WIN32)
        const char* a = std::getenv ("APPDATA"); return fs::path (a ? a : ".") / "Mischpult" / "Samples";
       #elif defined(__APPLE__)
        const char* h = std::getenv ("HOME"); return fs::path (h ? h : ".") / "Library" / "Mischpult" / "Samples";
       #else
        const char* h = std::getenv ("HOME"); return fs::path (h ? h : ".") / ".config" / "Mischpult" / "Samples";
       #endif
    }
    void initSamples (mp::Engine& eng)
    {
        namespace fs = std::filesystem; samplesReady = true;
        std::vector<fs::path> files; std::error_code ec;
        for (const auto& e : fs::directory_iterator (sampleFolder(), ec))
        {
            std::string x = e.path().extension().u8string(); for (auto& c : x) c = (char) std::tolower ((unsigned char) c);
            if (x == ".wav" || x == ".mp3" || x == ".flac") files.push_back (e.path());
        }
        std::sort (files.begin(), files.end());
        for (int i = 0; i < mp::kSamples; ++i)
        {
            if (i < (int) files.size())
            {
                auto s = eng.decode (files[(size_t) i].u8string(), 30); if (! s) continue;
                eng.setSample (i, s); names[(size_t) i] = files[(size_t) i].stem().u8string();
                names[(size_t) i].erase (0, names[(size_t) i].find_first_not_of ("0123456789 _-."));
            }
            else eng.setSample (i, synthSound (i, eng.sampleRate, names[(size_t) i]));
        }
    }
    static std::shared_ptr<const mp::Engine::Sound> synthSound (int k, double sr, std::string& name)
    {
        static const char* N[12] = { "Kick", "Snare", "Hihat zu", "Hihat offen", "Clap", "Tom", "Rim", "Bass", "Pluck", "Akkord", "Riser", "Zap" };
        static const float sec[12] = { .45f, .30f, .09f, .45f, .30f, .50f, .08f, .75f, .65f, 1.2f, .85f, .30f };
        name = N[k];
        const float tp = 6.2831853f; const int n = (int) (sec[k] * sr); std::vector<float> s ((size_t) n); float st = 0, peak = 1e-6f;
        uint32_t seed = 1234u + (uint32_t) k;
        auto noise = [&seed] { seed = seed * 1664525u + 1013904223u; return (float) (seed >> 8) / 8388608.f - 1.f; };
        for (int i = 0; i < n; ++i)
        {
            const float t = (float) (i / sr); float v = 0;
            switch (k)
            {
                case 0: st += tp * (45.f + 90.f * std::exp (-t * 25.f)) / (float) sr; v = std::sin (st) * std::exp (-t * 9.f); break;
                case 1: v = noise() * std::exp (-t * 16.f) * .8f + std::sin (tp * 190.f * t) * std::exp (-t * 22.f) * .6f; break;
                case 2: case 3: { const float q = noise(), x = q - st; st = q; v = x * std::exp (-t * (k == 2 ? 70.f : 9.f)); } break;
                case 4: { const float e = t < .036f ? std::exp (-std::fmod (t, .012f) * 250.f) : std::exp (-(t - .036f) * 22.f); v = noise() * e; } break;
                case 5: st += tp * (90.f + 70.f * std::exp (-t * 12.f)) / (float) sr; v = std::sin (st) * std::exp (-t * 7.f); break;
                case 6: v = std::sin (tp * 1700.f * t) * std::exp (-t * 120.f) + noise() * std::exp (-t * 200.f) * .4f; break;
                case 7: v = std::tanh (2.f * std::sin (tp * 55.f * t)) * std::exp (-t * 3.5f); break;
                case 8: { const float x = 2.f * (220.f * t - std::floor (220.f * t)) - 1.f; st += .15f * (x - st); v = st * std::exp (-t * 6.f); } break;
                case 9: v = (std::sin (tp * 220.f * t) + std::sin (tp * 277.18f * t) + std::sin (tp * 329.63f * t)) / 3.f * std::min (1.f, t * 20.f) * std::exp (-t * 2.2f); break;
                case 10: st += (.02f + .5f * t) * (noise() - st); v = st * t / .85f; break;
                default: st += tp * (80.f + 1800.f * std::exp (-t * 14.f)) / (float) sr; v = std::sin (st) * std::exp (-t * 8.f); break;
            }
            s[(size_t) i] = v; peak = std::max (peak, std::abs (v));
        }
        for (auto& v : s) v = v / peak * .8f;
        auto out = std::make_shared<mp::Engine::Sound>(); out->l = s; out->r = s; return out;
    }
};
