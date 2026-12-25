#pragma once
// Spurzeile + Wellenform wie TrackRow.h / Lane.h, mit Dear ImGui
#include "Track.h"
#include <imgui.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <string>

namespace mp::ui
{
constexpr float kHeight = 120, kLeftW = 312, kNow = .25f, kVuW = 34, kSeekH = 8;
constexpr const char* kTrackDrag = "TRACK";   // Inhalt: Nummer der gezogenen Spur (int)

struct Meter
{
    float lv = 0, pk = 0, mx = 0; bool clip = false; int hold = 0;
    void update (float p)
    {
        lv = std::max (p, lv * .88f); mx = std::max (mx, p); clip = clip || p >= 1.f;
        if (p >= pk) { pk = p; hold = 60; } else if (--hold < 0) pk *= .95f;
    }
    void reset() { mx = pk = 0; clip = false; }
};
struct RowState   // eine pro Spur, lebt in der App
{
    Meter meter; float bg[3] { 1, 1, 1 }; double bgT = 0, o0 = 0, wheelT = 0;
    bool wasPlaying = false, seekDrag = false, wheelResume = false; char bpm[8] = "110";
};
struct Actions   // was früher die Engine gemacht hat
{
    std::function<void (Track&)> chooseFile, toggle, redetect;
    std::function<void (int from, int onto)> move;   // Spur 'from' an die Stelle von Spur 'onto'
};

inline ImU32 rgb (int r, int g, int b, int a = 255) { return ImGui::GetColorU32 (IM_COL32 (r, g, b, a)); }
inline void text (ImDrawList* dl, float x, float y, ImU32 c, const char* s) { dl->AddText (ImVec2 (x, y), c, s); }
inline void box (ImDrawList* dl, float x, float y, float w, float h, ImU32 c, float round = 0) { dl->AddRectFilled ({ x, y }, { x + w, y + h }, c, round); }
inline float unit (float v) { return std::clamp ((20.f * std::log10 (std::max (v, 1e-6f)) + 60.f) / 66.f, 0.f, 1.f); }
inline std::string timeStr (double s) { char b[24]; std::snprintf (b, sizeof b, "%d:%04.1f", (int) s / 60, std::fmod (s, 60.0)); return b; }

inline bool button (const char* label, ImVec2 pos, float w, bool on = false, ImU32 onCol = 0)
{
    ImGui::SetCursorScreenPos (pos);
    if (on) ImGui::PushStyleColor (ImGuiCol_Button, onCol);
    const bool hit = ImGui::Button (label, { w, 22 });
    if (on) ImGui::PopStyleColor();
    return hit;
}

// Flacher Fader wie im Controls-Feld: Name, Fader, Wert. Klicken/ziehen = Wert, Doppelklick = Grundwert.
// labelW > 0: feste Namensspalte, damit die Fader buendig stehen
inline void control (const char* name, std::atomic<float>& p, float mn, float mx, float def, const char* fmt,
                     ImVec2 pos, ImVec2 size, float scale = 1, float labelW = 0)
{
    auto* dl = ImGui::GetWindowDrawList(); auto* font = ImGui::GetFont();
    constexpr float fs = 13.f;
    auto width = [font] (const char* t) { return font->CalcTextSizeA (13.f, 1e9f, 0.f, t).x; };
    const float lw = labelW > 0 ? labelW : std::min (width (name) + 6, size.x * .40f);
    const float vw = std::min (labelW > 0 ? 32.f : 40.f, size.x * .30f);
    const float fx = pos.x + lw, fw = std::max (10.f, size.x - lw - vw);

    static ImGuiID held = 0;   // nach Doppelklick nicht gleich wieder ziehen
    float v = p.load();
    ImGui::PushID (name);
    ImGui::SetCursorScreenPos ({ fx, pos.y }); ImGui::InvisibleButton ("fader", { fw, size.y });
    const ImGuiID id = ImGui::GetItemID();
    const bool active = ImGui::IsItemActive(), hot = active || ImGui::IsItemHovered();
    if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked (0)) { p = v = def; held = id; }
    if (! active && held == id) held = 0;
    if (active && held != id) p = v = mn + (mx - mn) * std::clamp ((ImGui::GetIO().MousePos.x - fx) / fw, 0.f, 1.f);
    ImGui::PopID();

    const float th = std::min (size.y, 16.f), top = pos.y + (size.y - th) * .5f, x1 = fx + fw;
    auto posOf = [&] (float val) { return fx + fw * std::clamp ((val - mn) / (mx - mn), 0.f, 1.f); };
    dl->AddRectFilled ({ fx, top }, { x1, top + th }, rgb (29, 30, 33), 2.5f);
    const float from = mn < 0 ? posOf (0) : fx + 1, px = std::clamp (posOf (v), fx + 1, x1 - 1);
    if (std::abs (px - from) > .5f)
        dl->AddRectFilled ({ std::min (from, px), top + 2 }, { std::max (from, px), top + th - 2 }, hot ? rgb (100, 104, 112) : rgb (84, 88, 94), 1.5f);
    dl->AddRectFilled ({ px - 1, top + 1 }, { px + 1, top + th - 1 }, rgb (220, 221, 224, hot ? 255 : 215), 1);
    dl->AddRect ({ fx, top }, { x1, top + th }, rgb (255, 255, 255, 18), 2.5f);

    char val[24]; std::snprintf (val, sizeof val, fmt, v * scale);
    const float ty = std::floor (pos.y + (size.y - fs) * .5f), nw = width (name), tw = width (val);
    const float ns = nw > lw - 3 ? fs * (lw - 3) / nw : fs;
    dl->AddText (font, ns, { pos.x, ty }, rgb (185, 191, 210), name);
    dl->AddText (font, fs, { std::floor (pos.x + size.x - tw), ty }, rgb (230, 232, 238), val);
}

inline void lane (Track& tr, RowState& s, ImVec2 p, float w, float h, double win, double sr)
{
    auto* dl = ImGui::GetWindowDrawList(); auto& io = ImGui::GetIO();
    const float vuX = w - kVuW, mid = h * .5f;
    ImGui::SetCursorScreenPos (p); ImGui::InvisibleButton ("lane", { w, h });
    const float mx = io.MousePos.x - p.x, my = io.MousePos.y - p.y, clickX = io.MouseClickedPos[0].x - p.x;
    const double pps = w / win, len = tr.effLength();
    auto seekBar = [&] { tr.seekEff (std::clamp (len * mx / vuX, 0.0, len)); };

    // ---- Maus: Ziehen = Scrubben, Leiste unten = Springen, Rad = Scrollen
    if (ImGui::IsItemActivated())
    {
        if (mx > vuX) s.meter.reset();
        else if (tr.hasAudio())
        {
            s.wasPlaying = tr.playing; s.o0 = tr.effPos(); if (s.wasPlaying) tr.pause();
            s.seekDrag = my >= h - kSeekH; if (s.seekDrag) seekBar();
        }
    }
    if (ImGui::IsItemActive() && tr.hasAudio() && clickX <= vuX)
    {
        if (s.seekDrag) seekBar();
        else tr.seekEff (std::clamp (s.o0 - (mx - clickX) / pps, 0.0, len));
    }
    if (ImGui::IsItemDeactivated()) { s.seekDrag = false; if (s.wasPlaying) tr.start (tr.posSec / tr.rate()); s.wasPlaying = false; }
    const bool hover = ImGui::IsItemHovered();
    ImGui::SetItemKeyOwner (ImGuiKey_MouseWheelY);   // Rad nicht an die Liste weitergeben
    const float wheel = std::abs (io.MouseWheelH) > std::abs (io.MouseWheel) ? io.MouseWheelH : io.MouseWheel;
    if (hover && wheel != 0 && tr.hasAudio())
    {
        if (tr.playing) { tr.pause(); s.wheelResume = true; }
        tr.seekEff (std::clamp (tr.posSec / tr.rate() - wheel * 75.0 / pps, 0.0, len));
        s.wheelT = ImGui::GetTime();
    }
    if (s.wheelResume && ImGui::GetTime() - s.wheelT > .22) { s.wheelResume = false; tr.start (tr.posSec / tr.rate()); }

    const double vp = tr.effPos(), lo = vp - win * kNow;
    if (hover && ImGui::IsMouseDoubleClicked (0) && tr.hasAudio() && my < h - kSeekH && mx < vuX)
    {
        const double b = (lo + mx / pps) * tr.rate();
        io.KeyShift ? tr.setEnd (b) : tr.setCue (b);
    }

    // ---- Zeichnen
    dl->PushClipRect (p, { p.x + w, p.y + h }, true);
    box (dl, p.x, p.y, w, h, rgb (12, 13, 17));
    const double beat = 60.0 / std::max (20.f, tr.playBpm.load());
    if (beat * pps >= 6)
        for (int k = std::max (0, (int) std::ceil (lo / beat)); k * beat <= lo + win; ++k)
            box (dl, p.x + (float) ((k * beat - lo) * pps), p.y, k % 4 == 0 ? 1.5f : 1.f, h, rgb (130, 140, 165, k % 4 == 0 ? 150 : 65));

    const auto d = tr.getData();
    if (d && d->numSamples() > 0)
    {
        const auto& P = d->peaks; const double r = tr.rate(), cue = tr.cue, end = tr.endSec, spp = r * d->sr / pps;
        const auto* Lv = &P.lv[0]; for (auto& v : P.lv) if (v.bs <= spp) Lv = &v;
        const float k = std::min (8.f, .95f / std::max (.02f, P.peak)) * mid;
        if (nowMs() - s.bgT > 70) { tr.bandGains (sr, s.bg); s.bgT = nowMs(); }
        const float gl = s.bg[0], gm = s.bg[1], gh = s.bg[2];
        for (int x = 0; x < (int) w; ++x)
        {
            const double tau = lo + x / pps; if (tau < 0) continue;
            double pos = tau * r; if (pos >= end) pos = cue + std::fmod (pos - cue, std::max (.05, end - cue));
            float a = 1, b = -1, l = 0, m = 0, hi = 0, sq = 0; int cn = 0;
            const bool raw = spp < 32;   // stark gezoomt: direkt aus den Samples
            if (raw)
            {
                const double f = pos * d->sr;
                for (int i = (int) f, i1 = std::max (i + 1, (int) (f + spp)); i <= i1 && i < d->numSamples(); ++i)
                { const float v = .5f * (d->ch[0][(size_t) i] + d->ch[1][(size_t) i]); a = std::min (a, v); b = std::max (b, v); }
            }
            else
            {
                const int n = (int) Lv->mn.size(), i0 = (int) (pos * d->sr / Lv->bs);
                const int i1 = std::min (n - 1, std::max (i0, (int) ((pos + r / pps) * d->sr / Lv->bs)));
                for (int i = i0; i <= i1; ++i, ++cn)
                {
                    const size_t q = (size_t) i;
                    a = std::min (a, Lv->mn[q]); b = std::max (b, Lv->mx[q]); l = std::max (l, Lv->bl[q]); m = std::max (m, Lv->bm[q]); hi = std::max (hi, Lv->bh[q]); sq += Lv->sq[q];
                }
            }
            if (a > b) continue;
            const float e = l * l + m * m + hi * hi;
            const float sc = e > 1e-12f ? std::sqrt ((gl * gl * l * l + gm * gm * m * m + gh * gh * hi * hi) / e) : gm;
            const float u = std::sqrt (l * gl * P.nl), v = std::sqrt (m * gm * P.nm), z = std::sqrt (hi * gh * P.nh), sum = u + v + z;
            const float mix = sum > .02f ? (v * .5f + z) / sum : .5f;   // 0 = Tiefen, 1 = Höhen
            const float hue = mix < .5f ? mix * 250.f : 125.f + (mix - .5f) * 190.f;
            const float y1 = std::max (0.f, mid - b * k * sc), y2 = std::min (h, mid - a * k * sc);
            const bool clip = s.meter.clip && x <= w * kNow && std::max (b, -a) * sc * tr.vol >= .999f;
            const ImU32 c = clip ? rgb (240, 60, 60) : raw ? rgb (170, 190, 215) : ImGui::GetColorU32 (ImColor::HSV (hue / 360.f, .69f, .84f).Value);
            box (dl, p.x + x, p.y + y1, 1, std::max (1.f, y2 - y1), c);
            const float rms = std::sqrt (sq / std::max (1, cn)) * k * sc;
            if (rms > .6f) box (dl, p.x + x, p.y + mid - rms, 1, rms * 2, rgb (255, 255, 255, 56));
        }
        const float xs = (float) ((cue / r - lo) * pps), xe = (float) ((end / r - lo) * pps);
        const ImU32 yc = rgb (255, 200, 60);
        if (xs > 0) box (dl, p.x, p.y, std::min (w, xs), h, rgb (15, 16, 21, 158));
        box (dl, p.x + xs, p.y, 2, h, yc); dl->AddTriangleFilled ({ p.x + xs, p.y }, { p.x + xs + 12, p.y }, { p.x + xs, p.y + 12 }, yc);
        box (dl, p.x + xe - 2, p.y, 2, h, yc); dl->AddTriangleFilled ({ p.x + xe, p.y }, { p.x + xe, p.y + 12 }, { p.x + xe - 12, p.y }, yc);

        char info[320]; std::snprintf (info, sizeof info, "%s - %d %%", d->name.c_str(), (int) std::lround (r * 100));
        text (dl, p.x + 6, p.y + 2, rgb (150, 156, 168), info);
        const std::string t = timeStr (vp) + " / " + timeStr (len);
        text (dl, p.x + vuX - ImGui::CalcTextSize (t.c_str()).x - 6, p.y + 2, rgb (150, 156, 168), t.c_str());
    }
    else text (dl, p.x + 8, p.y + 3, rgb (150, 156, 168), "Empty - load a file or drag it into the window");

    // Jetzt-Linie und Positionsleiste
    const float nx = std::round (p.x + w * kNow);
    box (dl, nx - 1, p.y, 3, h, rgb (15, 16, 21, 115)); box (dl, nx, p.y, 1, h, rgb (235, 238, 245));
    if (len > 0)
    {
        const float y = p.y + h - 3, px = (float) std::clamp (vp / len, 0.0, 1.0) * vuX;
        box (dl, p.x, y, vuX, 1, rgb (150, 156, 168, 90)); box (dl, p.x, y, px, 1, rgb (235, 238, 245));
        dl->AddCircleFilled ({ p.x + px, y }, 2.5f, rgb (235, 238, 245));
    }
    // VU-Meter
    const float x = p.x + vuX, top = p.y + 11, vh = h - 38; const auto& me = s.meter;
    box (dl, x, p.y, kVuW, h, rgb (12, 13, 17, 217));
    box (dl, x + 3, p.y + 3, 28, 5, me.clip ? rgb (240, 60, 60) : rgb (55, 60, 72), 2);
    const float lh = vh * unit (me.lv);
    box (dl, x + 11, top + vh - lh, 12, lh, rgb (70, 200, 110));
    box (dl, x + 11, top + vh - vh * unit (me.pk) - 1, 12, 2, rgb (235, 238, 245));
    char db[12]; std::snprintf (db, sizeof db, "%.1f", 20 * std::log10 (std::max (me.mx, 1e-6f)));
    text (dl, x + 3, p.y + h - 27, rgb (150, 156, 168), db);
    std::snprintf (db, sizeof db, "%.1f", 20 * std::log10 (std::max (tr.vol.load(), 1e-6f)) + tr.trimDb);
    text (dl, x + 3, p.y + h - 14, rgb (235, 238, 245), db);
    dl->PopClipRect();
}

// Eine komplette Spurzeile an der aktuellen Cursorposition
inline void trackRow (Track& tr, RowState& s, const Actions& act, ImU32 accent, bool anySolo, double winSeconds, double sampleRate, std::atomic<float>& hall)
{
    ImGui::PushID (tr.index);
    s.meter.update (tr.meterPeak.exchange (0.f));
    const bool faded = tr.mute || (anySolo && ! tr.solo);
    if (faded) ImGui::PushStyleVar (ImGuiStyleVar_Alpha, ImGui::GetStyle().Alpha * .6f);
    auto* dl = ImGui::GetWindowDrawList();
    const ImVec2 o = ImGui::GetCursorScreenPos(); const float W = ImGui::GetContentRegionAvail().x;
    const float lx = o.x + 12, rx = lx + kLeftW + 12, rw = std::max (100.f, o.x + W - 8 - rx);
    box (dl, o.x, o.y + 1, W, kHeight - 2, rgb (32, 35, 43), 6);
    box (dl, lx - 5, o.y + 1, kLeftW + 10, kHeight - 2, rgb (15, 16, 21, 115), 5);
    box (dl, rx - 3, o.y + 1, rw + 6, kHeight - 2, rgb (15, 16, 21, 115), 5);
    box (dl, o.x, o.y + 1, 5, kHeight - 2, accent);

    // Zeile a: Name (Laufschrift wenn zu lang) + File
    const float nw = kLeftW - 39, ya = o.y + 4, yb = ya + 25;
    const std::string nm = tr.name.empty() ? "Track " + std::to_string (tr.index + 1) : tr.name.substr (0, tr.name.rfind ('.'));
    const float tw = ImGui::CalcTextSize (nm.c_str()).x, per = tw + 48;
    const float ph = (float) std::fmod (ImGui::GetTime(), 1.5 + per / 45), off = tw > nw - 27 && ph > 1.5f ? (ph - 1.5f) * 45 : 0;
    box (dl, lx, ya, nw, 22, rgb (32, 35, 43), 3);
    // Namensfeld = Griff zum Verschieben der Spur
    ImGui::SetCursorScreenPos ({ lx, ya }); ImGui::InvisibleButton ("grip", { nw, 22 });
    if (ImGui::IsItemHovered()) ImGui::SetMouseCursor (ImGuiMouseCursor_Hand);
    if (ImGui::BeginDragDropSource())
    {
        ImGui::SetDragDropPayload (kTrackDrag, &tr.index, sizeof tr.index);
        ImGui::TextUnformatted (nm.c_str());
        ImGui::EndDragDropSource();
    }
    for (int k = 0; k < 3; ++k) box (dl, lx + 6, ya + 7 + k * 4.f, 10, 1.5f, rgb (150, 156, 168));
    dl->PushClipRect ({ lx + 22, ya }, { lx + nw - 5, ya + 22 }, true);
    text (dl, lx + 22 - off, ya + 4, rgb (230, 232, 238), nm.c_str());
    if (tw > nw - 27) text (dl, lx + 22 - off + per, ya + 4, rgb (230, 232, 238), nm.c_str());
    dl->PopClipRect();
    if (button ("File", { lx + kLeftW - 36, ya }, 36) && act.chooseFile) act.chooseFile (tr);

    // Zeile b: M S Play |< [ ] R BPM Auto
    if (button ("M", { lx + 10, yb }, 26, tr.mute, rgb (240, 60, 60))) tr.mute = ! tr.mute;
    if (button ("S", { lx + 39, yb }, 26, tr.solo, rgb (200, 150, 30))) tr.solo = ! tr.solo;
    if (button (tr.playing ? "||###play" : ">###play", { lx + 68, yb }, 26, tr.playing, accent) && act.toggle) act.toggle (tr);
    if (button ("|<", { lx + 97, yb }, 26) && tr.hasAudio()) { const double p = tr.cue / tr.rate(); if (tr.playing) tr.start (p); else tr.seekEff (p); }
    if (button ("[", { lx + 126, yb }, 26) && tr.hasAudio()) tr.setCue (tr.wrapFile (tr.posSec));
    if (button ("]", { lx + 155, yb }, 26) && tr.hasAudio()) tr.setEnd (tr.posSec);
    if (button ("R", { lx + 184, yb }, 26)) if (auto d = tr.getData()) { tr.cue = 0; tr.endSec = d->length; }
    ImGui::SetCursorScreenPos ({ lx + 213, yb + 1 }); ImGui::SetNextItemWidth (52);
    ImGui::InputText ("##bpm", s.bpm, sizeof s.bpm, ImGuiInputTextFlags_CharsDecimal);
    if (ImGui::IsItemDeactivatedAfterEdit()) { std::string v = s.bpm; std::replace (v.begin(), v.end(), ',', '.'); const double b = std::atof (v.c_str()); tr.setOrigBpm (b > 0 ? b : 110); }
    if (! ImGui::IsItemActive()) std::snprintf (s.bpm, sizeof s.bpm, "%.1f", tr.bpm.load());
    ImGui::BeginDisabled (! act.redetect);
    if (button ("Auto", { lx + 268, yb }, 44)) act.redetect (tr);
    ImGui::EndDisabled();

    // Fader links: links EQ, rechts Gain und Kills
    auto side = [&] (int col, int row, const char* n, std::atomic<float>& p, float mn, float mx, float def, const char* f)
    { control (n, p, mn, mx, def, f, { lx + col * 160.f, o.y + 53 + row * 22.f }, { 152, 20 }, 1, 44); };
    side (0, 0, "Hi", tr.eqHigh, -24, 12, 0, "%.1f");   side (1, 0, "Gain", tr.trimDb, -24, 12, 0, "%.1f");
    side (0, 1, "Mid", tr.eqMid, -24, 12, 0, "%.1f");   side (1, 1, "Kill Hi", tr.killHigh, 0, 100, 100, "%.0f");
    side (0, 2, "Low", tr.eqLow, -24, 12, 0, "%.1f");   side (1, 2, "Kill Lo", tr.killLow, 0, 100, 0, "%.0f");

    // Slider über der Wellenform
    const float cw = (rw + 14) / 6;
    auto slide = [&] (int i, const char* n, std::atomic<float>& p, float mn, float mx, float def, const char* f, float scale)
    { control (n, p, mn, mx, def, f, { rx + i * cw, ya }, { cw - 10, 22 }, scale); };
    slide (0, "Level", tr.vol, 0, 1, .8f, "%.0f %%", 100);   slide (1, "Pan", tr.pan, -1, 1, 0, "%+.0f", 100);
    slide (2, "BPM", tr.playBpm, 20, 300, tr.bpm, "%.1f", 1); slide (3, "Flanger", tr.fxFlanger, 0, 1, 0, "%.0f %%", 100);
    slide (4, "Decay", tr.fxDecay, 0, 1, 0, "%.0f %%", 100);  slide (5, "Reverb", hall, 0, 1, 0, "%.0f %%", 100);

    lane (tr, s, { rx, o.y + 26 }, rw, kHeight - 30, winSeconds, sampleRate);

    ImGui::SetCursorScreenPos (o); ImGui::Dummy ({ W, kHeight });
    if (ImGui::BeginDragDropTarget())   // andere Spur hierher gezogen
    {
        if (const ImGuiPayload* p = ImGui::AcceptDragDropPayload (kTrackDrag))
            if (act.move) act.move (*static_cast<const int*> (p->Data), tr.index);
        ImGui::EndDragDropTarget();
    }
    if (faded) ImGui::PopStyleVar();
    ImGui::PopID();
}
}
