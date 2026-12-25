#pragma once
// Mixer-Tab: Space, Synth, Voice und Master, im gleichen Look wie der Synth-Tab.
// Nach Room.h einbinden (Engine).
#include "Engine.h"
#include "imgui.h"
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <string>

class MixerTab
{
public:
    void draw (mp::Engine& eng)
    {
        dl = ImGui::GetWindowDrawList();
        const ImVec2 p0 = ImGui::GetCursorScreenPos(), avail = ImGui::GetContentRegionAvail();
        const float W = std::max (700.f, avail.x), H = std::max (420.f, avail.y), helpH = 22;
        const float colW = W / 4;
        help = "Click or drag a fader, double-click to reset. M = mute, S = solo (only this channel).";

        static constexpr const char* names[4] = { "Space", "Synth", "Voice", "Master" };
        static constexpr const char* info[4] = { "All tracks with their effects.", "The synth.", "Voice played directly (button D). On a track it belongs to Space.", "Everything together, same as Master in Space." };

        for (int n = 0; n < 4; ++n)
        {
            ImGui::PushID (n);
            const float x = p0.x + n * colW;
            const ImVec2 lo (x + 3, p0.y + 26), hi (x + colW - 3, p0.y + H - helpH - 3);
            dl->AddRectFilled ({ x + 3, p0.y + 2 }, { x + colW - 3, p0.y + 23 }, kWell, 4.f);
            dl->AddRectFilled ({ x + 3, p0.y + 21 }, { x + colW - 3, p0.y + 23 }, kLabel);
            text ({ x + colW * .5f, p0.y + 11 }, kInk, names[n], 15);
            dl->AddRectFilled (lo, hi, kPanel, 6.f);
            if (ImGui::IsMouseHoveringRect (lo, hi)) help = std::string (names[n]) + ": " + info[n];

            mp::MixChannel* c = n < mp::kMixBuses ? &eng.mix[(size_t) n] : nullptr;
            const float fx = lo.x + 8, fw = hi.x - lo.x - 16;
            float y = lo.y + 12;

            // Lautstaerke in dB; ganz links = aus
            std::atomic<float>& gain = c != nullptr ? c->gain : eng.masterVol;
            const float top = c != nullptr ? 6.f : 0.f, def = c != nullptr ? 0.f : 20.f * std::log10 (.9f);
            const float g = gain.load();
            float db = g > 0.f ? mp::jlimit (kOff, top, 20.f * std::log10 (g)) : kOff;
            char val[24];
            if (db <= kOff) std::snprintf (val, sizeof val, "off"); else std::snprintf (val, sizeof val, "%.1f dB", db);
            if (row ("Level", val, db, kOff, top, def, { fx, y }, fw)) gain = db <= kOff ? 0.f : std::pow (10.f, db / 20.f);
            y += 26;

            if (c != nullptr)
            {
                float pan = c->pan.load();
                const int pc = (int) std::lround (std::abs (pan) * 100);
                if (pc == 0) std::snprintf (val, sizeof val, "M"); else std::snprintf (val, sizeof val, "%s%d", pan < 0 ? "L" : "R", pc);
                if (row ("Pan", val, pan, -1.f, 1.f, 0.f, { fx, y }, fw)) c->pan = std::abs (pan) < .04f ? 0.f : pan;
                y += 28;
                const float bw = (fw - 6) / 2;
                toggle ("M", c->mute, { fx, y }, bw, IM_COL32 (220, 80, 70, 255));
                toggle ("S", c->solo, { fx + bw + 6, y }, bw, IM_COL32 (240, 190, 70, 255));
            }
            y = lo.y + 100;

            // Pegelanzeige, rot kurz vor Vollausschlag
            const float pk = c != nullptr ? c->peak.take() : eng.mixMaster.take();
            level[n] = std::max (pk, level[n] * std::pow (.88f, ImGui::GetIO().DeltaTime * 30.f));
            const ImVec2 mlo (fx, y), mhi (fx + fw, hi.y - 26);
            dl->AddRectFilled (mlo, mhi, kWell, 4.f);
            const float h = mhi.y - mlo.y - 8;
            auto yOf = [&] (float d) { return mhi.y - 4 - h * mp::jlimit (0.f, 1.f, (d - kOff) / (6.f - kOff)); };
            for (int d : { 0, -6, -12, -24, -36, -48 })
            {
                dl->AddLine ({ mlo.x + 30, yOf ((float) d) }, { mhi.x - 4, yOf ((float) d) }, IM_COL32 (135, 142, 165, 64));
                char t[8]; std::snprintf (t, sizeof t, "%d", d);
                text ({ mlo.x + 16, yOf ((float) d) }, kLabel, t, 12);
            }
            const float ldb = level[n] > 0 ? 20.f * std::log10 (level[n]) : kOff;
            const float cx = (mlo.x + 30 + mhi.x - 4) * .5f, half = std::min (22.f, (mhi.x - mlo.x - 40) * .5f);
            if (ldb > kOff) dl->AddRectFilled ({ cx - half, yOf (ldb) }, { cx + half, mhi.y - 4 }, level[n] > .9f ? IM_COL32 (255, 0, 0, 255) : kAccent);
            if (ldb > kOff) std::snprintf (val, sizeof val, "%.1f dB", ldb); else std::snprintf (val, sizeof val, "-inf");
            text ({ (lo.x + hi.x) * .5f, hi.y - 13 }, kInk, val, 14);
            ImGui::PopID();
        }

        dl->AddText ({ p0.x + 6, p0.y + H - helpH + 2 }, kInk, help.c_str());
        ImGui::SetCursorScreenPos (p0); ImGui::Dummy ({ W, H });
    }

private:
    static constexpr ImU32 kPanel = IM_COL32 (21, 22, 26, 255), kWell = IM_COL32 (10, 11, 14, 255), kInk = IM_COL32 (230, 232, 240, 255),
                           kLabel = IM_COL32 (105, 112, 130, 255), kAccent = IM_COL32 (140, 150, 172, 255);
    static constexpr float kOff = -60.f;

    void text (ImVec2 centre, ImU32 c, const char* t, float size)
    {
        const float w = ImGui::GetFont()->CalcTextSizeA (size, FLT_MAX, 0.f, t).x;
        dl->AddText (ImGui::GetFont(), size, { std::floor (centre.x - w * .5f), std::floor (centre.y - size * .5f) }, c, t);
    }

    // Eine Zeile wie im Synth: Name, flacher Fader, Wert
    bool row (const char* name, const char* val, float& v, float lo, float hi, float def, ImVec2 at, float w)
    {
        const float lw = 42, vw = 58, cy = at.y + 10;
        const ImVec2 p (at.x + lw, at.y), size (w - lw - vw, 20);
        ImGui::SetCursorScreenPos (p);
        ImGui::InvisibleButton (name, size);
        const float old = v;
        const bool active = ImGui::IsItemActive(), hot = active || ImGui::IsItemHovered();
        if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked (0)) { v = def; holdReset = ImGui::GetItemID(); }
        if (! active && holdReset == ImGui::GetItemID()) holdReset = 0;
        if (active && holdReset != ImGui::GetItemID()) v = lo + (hi - lo) * mp::jlimit (0.f, 1.f, (ImGui::GetIO().MousePos.x - p.x) / size.x);

        const float th = 16.f, top = p.y + (size.y - th) * .5f, x0 = p.x, x1 = p.x + size.x;
        auto posOf = [&] (float q) { return x0 + size.x * mp::jlimit (0.f, 1.f, (q - lo) / (hi - lo)); };
        dl->AddRectFilled ({ x0, top }, { x1, top + th }, IM_COL32 (29, 30, 33, 255), 2.5f);
        const float from = def == 0.f && lo == -1.f ? posOf (0.f) : x0 + 1.f, px = mp::jlimit (x0 + 1.f, x1 - 1.f, posOf (v));   // Pan fuellt ab der Mitte
        if (std::abs (px - from) > .5f)
            dl->AddRectFilled ({ std::min (from, px), top + 2 }, { std::max (from, px), top + th - 2 }, hot ? IM_COL32 (100, 104, 112, 255) : IM_COL32 (84, 88, 94, 255), 1.5f);
        dl->AddRectFilled ({ px - 1, top + 1 }, { px + 1, top + th - 1 }, IM_COL32 (220, 221, 224, hot ? 255 : 215), 1.f);
        dl->AddRect ({ x0, top }, { x1, top + th }, IM_COL32 (255, 255, 255, 18), 2.5f);

        dl->AddText (ImGui::GetFont(), 14, { std::floor (at.x), std::floor (cy - 7) }, IM_COL32 (185, 191, 210, 255), name);
        const float tw = ImGui::GetFont()->CalcTextSizeA (14, FLT_MAX, 0.f, val).x;
        dl->AddText (ImGui::GetFont(), 14, { std::floor (at.x + w - tw), std::floor (cy - 7) }, kInk, val);
        return v != old;
    }

    void toggle (const char* label, std::atomic<bool>& v, ImVec2 p, float w, ImU32 on)
    {
        ImGui::SetCursorScreenPos (p);
        if (ImGui::InvisibleButton (label, { w, 22 })) v = ! v.load();
        dl->AddRectFilled (p, { p.x + w, p.y + 22 }, v.load() ? on : ImGui::IsItemHovered() ? IM_COL32 (44, 46, 52, 255) : IM_COL32 (29, 30, 33, 255), 2.5f);
        dl->AddRect (p, { p.x + w, p.y + 22 }, IM_COL32 (255, 255, 255, 18), 2.5f);
        text ({ p.x + w * .5f, p.y + 11 }, v.load() ? kWell : kInk, label, 14);
    }

    ImDrawList* dl = nullptr;
    std::string help;
    float level[4] {};
    ImGuiID holdReset = 0;
};
