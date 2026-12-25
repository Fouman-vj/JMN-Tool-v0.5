#pragma once
// Synth-Tab fuer das ImGui-GUI: Module, Kabel, Monitore, Drehregler fuer die Tonhoehe. Kabel von Buchse zu Buchse ziehen.
#include "Synth.h"
#include "imgui.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

class SynthTab
{
public:
    explicit SynthTab (mp::syn::Synth& s) : eng (s) { load (patch); }

    void draw()
    {
        dl = ImGui::GetWindowDrawList();
        ImGui::SetNextItemWidth (180);
        if (ImGui::Combo ("Patch", &patch, kPatches)) load (patch);
        ImGui::SameLine(); ImGui::Checkbox ("Dim cables", &dim);

        const ImVec2 p0 = ImGui::GetCursorScreenPos(), avail = ImGui::GetContentRegionAvail();
        const float W = std::max (900.f, avail.x), H = std::max (700.f, avail.y);
        const float keyH = mp::jlimit (58.f, 90.f, H / 12), helpH = 22, monH = mp::jlimit (70.f, 120.f, H / 8);

        computeMonitors();
        help = "Drag a cable from an output (dark box) to an input. Right-click a jack to unplug it.";
        drawMonitors (p0, W, monH);
        layout ({ p0.x, p0.y + monH }, W, H - monH - helpH - keyH);
        handleCables();
        drawJacks();
        drawCables();
        dl->AddText ({ p0.x + 6, p0.y + H - keyH - helpH + 4 }, kInk, help.c_str());
        pitchKnob ({ p0.x, p0.y + H - keyH }, W, keyH);

        ImGui::SetCursorScreenPos (p0); ImGui::Dummy ({ W, H });
    }

    // Jeden Frame aufrufen, wenn der Tab nicht sichtbar ist: keine haengenden Noten
    void hidden()
    {
        if (! hold) release();   // mit Hold klingt der Ton auch in anderen Tabs weiter
        from = -1;
    }

private:
    static constexpr ImU32 kPanel = IM_COL32 (21, 22, 26, 255), kWell = IM_COL32 (10, 11, 14, 255), kInk = IM_COL32 (230, 232, 240, 255),
                           kLabel = IM_COL32 (105, 112, 130, 255), kAccent = IM_COL32 (140, 150, 172, 255);
    static constexpr const char* kPatches = "Bass\0FM + LFO\0Empty (no cables)\0Sequence\0Basic\0";

    struct Jack { ImVec2 pos; int id; bool out; const char* label; float half; };
    using Ports = std::vector<std::pair<int, const char*>>;

    // Zentriert auf ganze Pixel (scharfe Schrift); wird nur kleiner, wenn maxW nicht reicht
    void text (ImVec2 centre, ImU32 c, const char* t, float size = 14.f, float maxW = 0.f)
    {
        float w = ImGui::GetFont()->CalcTextSizeA (size, FLT_MAX, 0.f, t).x;
        if (maxW > 0 && w > maxW) { size *= maxW / w; w = maxW; }
        dl->AddText (ImGui::GetFont(), size, { std::floor (centre.x - w * .5f), std::floor (centre.y - size * .5f) }, c, t);
    }

    void layout (ImVec2 a, float W, float H)
    {
        using namespace mp::syn;
        jacks.clear();
        // Sechs Spalten im Signalfluss mit je 4 Modulen. Fader ueberall gleich hoch,
        // jedes Modul so hoch wie seine Fader brauchen, der Rest wird in der Spalte verteilt.
        constexpr float headH = 24, baseH = 70;       // Titel und Buchsen
        constexpr int kMostFaders = 12;               // Spalte "Effects"
        const float colW = W / 6, colH = H - headH;
        float x = a.x, y = a.y, extra = 0;
        const float step = mp::jlimit (14.f, 22.f, (colH - 4 * baseH) / kMostFaders);
        auto column = [&] (int n, const char* title, ImU32 colour, int faders)
        {
            extra = (colH - 4 * baseH - faders * step) / 4;
            x = a.x + n * colW; y = a.y + headH;
            dl->AddRectFilled ({ x + 3, a.y + 2 }, { x + colW - 3, a.y + headH - 1 }, kWell, 4.f);
            dl->AddRectFilled ({ x + 3, a.y + headH - 3 }, { x + colW - 3, a.y + headH - 1 }, colour);
            text ({ x + colW * .5f, a.y + 11 }, kInk, title, 15, colW - 10);
        };
        auto add = [&] (const char* title, const char* info, std::initializer_list<int> ks, Ports ins, Ports outs)
        {
            const float rowH = baseH + (float) ks.size() * step + extra;
            const ImVec2 lo (x + 3, y + 3), hi (x + colW - 3, y + rowH - 3);
            y += rowH;
            dl->AddRectFilled (lo, hi, kPanel, 6.f);
            const float cx = (lo.x + hi.x) * .5f;
            text ({ cx, lo.y + 12 }, kInk, title, 15);
            if (ImGui::IsMouseHoveringRect (lo, hi)) help = std::string (title) + ": " + info;
            int row = 0;
            for (int k : ks) param (k, { lo.x + 6, lo.y + 22 + row++ * step }, hi.x - lo.x - 12, step - 2);
            const float jw = (hi.x - lo.x) / std::max (1, (int) (ins.size() + outs.size())), half = std::min (30.f, jw * .5f - 1); int i = 0;
            for (auto& j : ins)  jacks.push_back ({ { lo.x + jw * i++ + jw * .5f, hi.y - 28 }, j.first, false, j.second, half });
            for (auto& j : outs) jacks.push_back ({ { lo.x + jw * i++ + jw * .5f, hi.y - 28 }, j.first, true, j.second, half });
        };

        column (0, "Control", kLabel, 5);
        add ("Keyboard", "Sends pitch and gate from the pitch knob or MIDI.", {}, {}, { { kPitch, "Pitch" }, { kGate, "Gate" } });
        add ("Sequencer", "Plays 8 steps by itself. Mutate changes the melody.", { Bpm, Chance, Range }, {}, { { SeqPit, "Pitch" }, { SeqGate, "Gate" } });
        add ("Sample & hold", "Freezes In on each clock. Without a cable on In it uses noise.", { ShSlew }, { { ShIn, "In" }, { ShClk, "Clock" } }, { { ShO, "Out" } });
        add ("Clock divider", "Lets one gate through for every few.", { DivN }, { { DivIn, "In" } }, { { DivO, "Out" } });

        column (1, "Sources", kLabel, 8);
        add ("Oscillator 1", "Main tone: saw and square.", { Tune1, PW, FmAmt1 }, { { Pit1, "Pitch" }, { Fm1, "FM" } }, { { Saw1, "Saw" }, { Sqr1, "Square" } });
        add ("Oscillator 2", "Second tone: triangle and square.", { Tune2, Fine2, FmAmt2 }, { { Pit2, "Pitch" }, { Fm2, "FM" } }, { { Tri2, "Triangle" }, { Sqr2, "Square" } });
        add ("Noise", "White noise for wind and percussion.", {}, {}, { { NoiseO, "Out" } });
        add ("Sub oscillator", "Low tone under the others, sine to square.", { SubTune, SubShape }, { { SubPit, "Pitch" } }, { { SubO, "Out" } });

        column (2, "Shaping", kLabel, 6);
        add ("Ring mod", "Multiplies A and B for metallic sounds.", {}, { { RingA, "A" }, { RingB, "B" } }, { { RingO, "Out" } });
        add ("Wavefolder", "Folds the wave to add harmonics.", { FoldAmt }, { { FoldIn, "In" }, { FoldCv, "Mod" } }, { { FoldO, "Out" } });
        add ("Filter", "Low-pass: removes high frequencies.", { Cut, Res, CvAmt }, { { VcfIn, "In" }, { VcfCv, "Mod" } }, { { VcfO, "Out" } });
        add ("Distortion", "Makes the sound rough and loud.", { Drive, Tone }, { { DistIn, "In" } }, { { DistO, "Out" } });

        column (3, "Modulation", kLabel, 10);
        add ("Envelope 1", "Shape of each note, usually for the filter.", { A1, D1, S1, R1 }, { { Gate1, "Gate" } }, { { Env1O, "Out" } });
        add ("Envelope 2", "Shape of each note, usually for loudness.", { A2, D2, S2, R2 }, { { Gate2, "Gate" } }, { { Env2O, "Out" } });
        add ("LFO", "Slow wave for modulation.", { Rate }, {}, { { LfoO, "Out" } });
        add ("LFO 2", "Second slow wave, triangle.", { Rate2 }, {}, { { Lfo2O, "Out" } });

        column (4, "Effects", kLabel, 12);
        add ("Phaser", "Swirling, sweeping effect.", { PhsRate, PhsDepth, PhsFb }, { { PhsIn, "In" } }, { { PhsO, "Out" } });
        add ("Delay", "Repeats the signal.", { Time, Fdbk, Mix_ }, { { DelIn, "In" } }, { { DelO, "Out" } });
        add ("Reverb", "Places the sound in a room.", { RevSize, RevDamp, RevMix }, { { RevIn, "In" } }, { { RevO, "Out" } });
        add ("Chorus", "Thickens the sound.", { ChoRate, ChoDepth, ChoMix }, { { ChoIn, "In" } }, { { ChoO, "Out" } });

        column (5, "Amp & out", kLabel, 8);
        add ("Amplifier", "Controls loudness, usually from an envelope.", { Gain }, { { VcaIn, "In" }, { VcaCv, "Mod" } }, { { VcaO, "Out" } });
        add ("Output", "You hear whatever arrives here.", { Vol }, { { MainIn, "In" } }, {});
        add ("Mixer", "Adds three signals with their own level.", { LvlA, LvlB, LvlC }, { { MixA, "A" }, { MixB, "B" }, { MixC, "C" } }, { { MixO, "Out" } });
        add ("Compressor", "Evens out loud and quiet parts.", { Thresh, Ratio, Makeup }, { { CompIn, "In" } }, { { CompO, "Out" } });
    }

    // Flacher Fader wie in VJ: klicken/ziehen = Wert, Doppelklick = Grundwert. skew < 1 spreizt den unteren Bereich.
    bool fader (const char* id, float& v, float lo, float hi, float def, float skew, ImVec2 p, ImVec2 size)
    {
        ImGui::SetCursorScreenPos (p);
        ImGui::InvisibleButton (id, size);
        const float old = v;
        const bool active = ImGui::IsItemActive(), hot = active || ImGui::IsItemHovered();
        if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked (ImGuiMouseButton_Left)) { v = def; holdReset = ImGui::GetItemID(); }
        if (! active && holdReset == ImGui::GetItemID()) holdReset = 0;
        if (active && holdReset != ImGui::GetItemID())
            v = lo + (hi - lo) * std::pow (mp::jlimit (0.f, 1.f, (ImGui::GetIO().MousePos.x - p.x) / size.x), 1.f / skew);

        const float th = std::min (size.y, 16.f), top = p.y + (size.y - th) * .5f, x0 = p.x, x1 = p.x + size.x;
        auto posOf = [&] (float val) { return x0 + size.x * std::pow (mp::jlimit (0.f, 1.f, (val - lo) / (hi - lo)), skew); };
        dl->AddRectFilled ({ x0, top }, { x1, top + th }, IM_COL32 (29, 30, 33, 255), 2.5f);
        const float from0 = lo < 0.f ? posOf (0.f) : x0 + 1.f, px = mp::jlimit (x0 + 1.f, x1 - 1.f, posOf (v));
        if (std::abs (px - from0) > .5f)
            dl->AddRectFilled ({ std::min (from0, px), top + 2 }, { std::max (from0, px), top + th - 2 }, hot ? IM_COL32 (100, 104, 112, 255) : IM_COL32 (84, 88, 94, 255), 1.5f);
        dl->AddRectFilled ({ px - 1, top + 1 }, { px + 1, top + th - 1 }, IM_COL32 (220, 221, 224, hot ? 255 : 215), 1.f);
        dl->AddRect ({ x0, top }, { x1, top + th }, IM_COL32 (255, 255, 255, 18), 2.5f);
        return v != old;
    }

    // Eine Zeile: Name, Fader, Wert. Positive grosse Bereiche sind logarithmisch gespreizt.
    void param (int i, ImVec2 at, float w, float h)
    {
        const auto& P = mp::syn::kParams[i];
        float v = eng.p[(size_t) i].load();
        const float skew = (P.lo >= 0 && P.hi > 3) ? std::log (.5f) / std::log ((std::sqrt (std::max (.05f, P.lo) * P.hi) - P.lo) / (P.hi - P.lo)) : 1.f;
        // Spalten so breit wie der laengste Name bzw. Wert, damit die Schrift nicht schrumpft
        auto width = [] (const char* t) { return ImGui::GetFont()->CalcTextSizeA (14.f, FLT_MAX, 0.f, t).x; };
        float longest = 0; for (const auto& q : mp::syn::kParams) longest = std::max (longest, width (q.name));
        const float lw = std::min (longest + 6, w * .40f), vw = std::min (width ("20000 Hz") + 4, w * .32f);
        ImGui::PushID (i);
        if (fader ("fader", v, P.lo, P.hi, P.def, skew, { at.x + lw, at.y }, { w - lw - vw, h })) eng.p[(size_t) i] = v;
        if (ImGui::IsItemHovered() || ImGui::IsItemActive()) help = std::string (P.name) + ": click or drag to change, double-click to reset.";
        ImGui::PopID();

        char val[32];
        const float av = std::abs (v);
        std::snprintf (val, sizeof val, "%.*f %s", P.unit[0] == 'x' || av >= 100 ? 0 : av >= 10 ? 1 : 2, v, P.unit);
        const float cy = at.y + h * .5f;
        // Name linksbuendig; wird nur kleiner, wenn die Spalte nicht reicht
        const float nw = width (P.name), fs = nw > lw - 4 ? 14.f * (lw - 4) / nw : 14.f;
        dl->AddText (ImGui::GetFont(), fs, { std::floor (at.x), std::floor (cy - fs * .5f) }, IM_COL32 (185, 191, 210, 255), P.name);
        // Werte rechtsbuendig: alle enden an derselben Kante
        const float tw = width (val), vs = tw > vw - 2 ? 14.f * (vw - 2) / tw : 14.f;
        dl->AddText (ImGui::GetFont(), vs, { std::floor (at.x + w - tw * vs / 14.f), std::floor (cy - vs * .5f) }, kInk, val);
    }

    int jackAt (ImVec2 m) const
    {
        for (size_t i = 0; i < jacks.size(); ++i)
            if (std::hypot (m.x - jacks[i].pos.x, m.y - jacks[i].pos.y) < 16) return (int) i;
        return -1;
    }

    void handleCables()
    {
        const ImVec2 m = ImGui::GetIO().MousePos;
        hover = ImGui::IsWindowHovered() ? jackAt (m) : -1;
        if (hover >= 0)
        {
            const Jack& j = jacks[(size_t) hover];
            help = std::string (j.label) + (j.out ? " (output): drag to an input, right-click to unplug all its cables." : " (input): right-click to unplug.");
            if (ImGui::IsMouseClicked (0)) from = hover;
            if (ImGui::IsMouseClicked (1))
            {
                if (j.out) for (int i = 0; i < mp::syn::NumIn; ++i) eng.cable[i][j.id] = false;
                else for (int o = 0; o < mp::syn::NumOut; ++o) eng.cable[j.id][o] = false;
            }
        }
        if (from >= 0 && ! ImGui::IsMouseDown (0))
        {
            const int to = jackAt (m);
            if (to >= 0 && jacks[(size_t) from].out != jacks[(size_t) to].out)
            {
                const Jack &a = jacks[(size_t) from], &b = jacks[(size_t) to];
                eng.cable[a.out ? b.id : a.id][a.out ? a.id : b.id] = true;
            }
            from = -1;
        }
    }

    void drawJacks()
    {
        for (int b = 0; b < mp::syn::NumOut; ++b) shown[b] = std::max (eng.level[b].load(), shown[b] * decay (.8f));
        for (const Jack& j : jacks)
        {
            const ImVec2 c = j.pos;
            if (j.out) dl->AddRectFilled ({ c.x - j.half, c.y - 14 }, { c.x + j.half, c.y + 25 }, kWell, 4.f);   // Ausgaenge: dunkles Feld
            if (from >= 0 && jacks[(size_t) from].out != j.out) dl->AddCircle (c, 13, kInk, 0, 1.5f);
            dl->AddCircleFilled (c, 10, j.out ? kAccent : kLabel);
            dl->AddCircleFilled (c, 5, kWell);
            if (j.out) dl->AddCircleFilled (c, 3, IM_COL32 (220, 221, 224, (int) (255 * shown[j.id])));
            text ({ c.x, c.y + 18 }, kInk, j.label, 14, j.half * 2);
        }
    }

    void cable (ImVec2 a, ImVec2 b, int colour, float alpha)
    {
        const float sag = 20.f + std::hypot (b.x - a.x, b.y - a.y) * .08f;
        float r, g, bl; ImGui::ColorConvertHSVtoRGB (std::fmod (colour * .137f, 1.f), .7f, .95f, r, g, bl);
        // colour kann beim Ziehen von einem Eingang eine Eingangs-ID sein: nicht ueber shown[] hinaus lesen
        const float level = colour < mp::syn::NumOut ? shown[colour] : 0.f;
        dl->AddBezierCubic (a, { a.x, a.y + sag }, { b.x, b.y + sag }, b,
                            ImGui::ColorConvertFloat4ToU32 ({ r, g, bl, alpha * (.7f + .3f * level) }), 2.5f);
    }

    void drawCables()
    {
        for (int i = 0; i < (int) jacks.size(); ++i) if (! jacks[(size_t) i].out) for (int o = 0; o < (int) jacks.size(); ++o)
        {
            const Jack &in = jacks[(size_t) i], &out = jacks[(size_t) o];
            if (! out.out || ! eng.cable[in.id][out.id]) continue;
            // Maus auf einer Buchse: nur deren Kabel hervorheben
            const float alpha = hover >= 0 ? (hover == i || hover == o ? 1.f : .1f) : (dim ? .2f : .85f);
            cable (out.pos, in.pos, out.id, alpha);
        }
        if (from >= 0) cable (jacks[(size_t) from].pos, ImGui::GetIO().MousePos, jacks[(size_t) from].id, 1.f);
    }

    // Abklingfaktor, der fuer 30 Bilder/s gedacht war, auf die echte Bildrate umrechnen
    static float decay (float per30) { return std::pow (per30, ImGui::GetIO().DeltaTime * 30.f); }

    void computeMonitors()
    {
        constexpr int N = 1024, M = mp::syn::Synth::kScope;
        const int start = (eng.scopePos.load() - 2 * N + M) % M;
        for (int i = 0; i < 2 * N; ++i) wave[(size_t) i] = eng.scope[(size_t) ((start + i) % M)].load();
        // FFT (Radix 2) mit Hann-Fenster ueber die neuesten N Samples
        constexpr float twoPi = 6.2831853f;
        std::array<std::complex<float>, N> f;
        for (int i = 0; i < N; ++i) f[(size_t) i] = wave[(size_t) (N + i)] * (.5f - .5f * std::cos (twoPi * (float) i / N));
        for (int i = 1, j = 0; i < N; ++i)
        {
            int bit = N >> 1; for (; j & bit; bit >>= 1) j ^= bit; j ^= bit;
            if (i < j) std::swap (f[(size_t) i], f[(size_t) j]);
        }
        for (int len = 2; len <= N; len <<= 1)
        {
            const auto wl = std::polar (1.f, -twoPi / (float) len);
            for (int i = 0; i < N; i += len)
            {
                std::complex<float> tw (1.f, 0.f);
                for (int j = 0; j < len / 2; ++j, tw *= wl)
                { const auto u = f[(size_t) (i + j)], v = f[(size_t) (i + j + len / 2)] * tw; f[(size_t) (i + j)] = u + v; f[(size_t) (i + j + len / 2)] = u - v; }
            }
        }
        const float fall = .05f * ImGui::GetIO().DeltaTime * 30.f;
        for (int n = 0; n < 48; ++n)   // logarithmisch verteilte Baender
        {
            const int lo = (int) std::pow (512.f, (float) n / 48.f), hi = std::max (lo + 1, (int) std::pow (512.f, (float) (n + 1) / 48.f));
            float m = 0; for (int i = lo; i < hi; ++i) m = std::max (m, std::abs (f[(size_t) i]));
            const float db = std::max (-72.f, 20.f * std::log10 (std::max (1e-9f, m * 4.f / N)));
            band[(size_t) n] = std::max (std::min (1.f, (db + 72.f) / 72.f), band[(size_t) n] - fall);
        }
        float pk = 0; for (int i = N; i < 2 * N; ++i) pk = std::max (pk, std::abs (wave[(size_t) i]));
        vu = std::max (pk, vu * decay (.85f));
    }

    void drawMonitors (ImVec2 a, float W, float H)
    {
        auto box = [&] (float x0, float x1, const char* title)
        {
            const ImVec2 lo (a.x + x0 + 3, a.y + 3), hi (a.x + x1 - 3, a.y + H - 3);
            dl->AddRectFilled (lo, hi, kWell, 4.f);
            dl->AddText (ImGui::GetFont(), 14, { lo.x + 6, lo.y + 2 }, IM_COL32 (165, 171, 188, 255), title);
            return std::pair<ImVec2, ImVec2> ({ lo.x + 4, lo.y + 17 }, { hi.x - 4, hi.y - 4 });
        };
        const float x1 = W * .40f, x2 = x1 + W * .33f, x3 = W - 54;
        const auto sc = box (0, x1, "Waveform"), sp = box (x1, x2, "Spectrum (low to high)"), sq = box (x2, x3, "Sequencer steps"), lv = box (x3, W, "Level");

        // Oszilloskop, Start am steigenden Nulldurchgang (stehendes Bild)
        const float cy = (sc.first.y + sc.second.y) * .5f, sw = sc.second.x - sc.first.x, sh = sc.second.y - sc.first.y;
        const ImU32 grid = IM_COL32 (135, 142, 165, 64);
        dl->AddLine ({ sc.first.x, cy }, { sc.second.x, cy }, grid);
        for (int i = 1; i < 8; ++i) dl->AddLine ({ sc.first.x + sw * i / 8.f, sc.first.y }, { sc.first.x + sw * i / 8.f, sc.second.y }, grid);
        int t = 1; while (t < 1024 && ! (wave[(size_t) t - 1] < 0.f && wave[(size_t) t] >= 0.f)) ++t;
        std::array<ImVec2, 1024> pts;
        for (int i = 0; i < 1024; ++i)
            pts[(size_t) i] = { sc.first.x + sw * i / 1023.f, cy - mp::jlimit (-1.f, 1.f, wave[(size_t) (t + i)]) * sh * .48f };
        dl->AddPolyline (pts.data(), 1024, kAccent, 0, 1.5f);

        const float bw = (sp.second.x - sp.first.x) / 48.f;
        for (int n = 0; n < 48; ++n)
            dl->AddRectFilled ({ sp.first.x + bw * n, sp.second.y - (sp.second.y - sp.first.y) * band[(size_t) n] }, { sp.first.x + bw * (n + 1) - 1, sp.second.y }, kAccent);

        const float qw = (sq.second.x - sq.first.x) / 8.f;
        for (int n = 0; n < 8; ++n)
        {
            const float h = 3.f + (sq.second.y - sq.first.y - 3.f) * eng.seqView[n].load();
            dl->AddRectFilled ({ sq.first.x + qw * n + 1, sq.second.y - h }, { sq.first.x + qw * (n + 1) - 1, sq.second.y },
                               n == eng.stepNow.load() ? kInk : IM_COL32 (135, 142, 165, 128));
        }
        // Ausgangspegel, rot kurz vor Vollausschlag
        const float mh = (lv.second.y - lv.first.y) * std::min (1.f, vu);
        dl->AddRectFilled ({ lv.first.x + 4, lv.second.y - mh }, { lv.second.x - 4, lv.second.y }, vu > .9f ? IM_COL32 (255, 0, 0, 255) : kAccent);
    }

    void release() { if (held >= 0) { eng.noteOff (held); held = -1; } }

    // Tonhoehe: nach oben/unten ziehen oder Mausrad, Doppelklick = C4. Der Ton klingt beim Ziehen, mit Hold dauernd.
    void pitchKnob (ImVec2 a, float W, float H)
    {
        constexpr int kLo = 24, kHi = 96, kDef = 60;   // C1..C7
        const float r = H * .42f;
        const ImVec2 c (a.x + W * .5f, a.y + H * .5f);

        ImGui::SetCursorScreenPos ({ c.x - r, c.y - r });
        ImGui::InvisibleButton ("pitch", { r * 2, r * 2 });
        const bool active = ImGui::IsItemActive(), hot = active || ImGui::IsItemHovered();
        if (ImGui::IsItemActivated()) dragPos = (float) note;
        if (active) dragPos = mp::jlimit ((float) kLo, (float) kHi, dragPos - ImGui::GetIO().MouseDelta.y * .25f);
        if (active) note = (int) std::lround (dragPos);
        if (ImGui::IsItemHovered())
        {
            help = "Pitch: drag up or down, or use the mouse wheel. Double-click: C4.";
            const float wheel = ImGui::GetIO().MouseWheel;
            if (wheel != 0.f) note = std::min (kHi, std::max (kLo, note + (wheel > 0 ? 1 : -1)));
            if (ImGui::IsMouseDoubleClicked (0)) { note = kDef; dragPos = (float) kDef; }
        }

        const int want = (hold || active) ? note : -1;
        if (want != held)
        {
            if (want >= 0) eng.noteOn (want);
            release();
            held = want;
        }

        // Skala von 135 bis 405 Grad
        const float a0 = 2.3561945f, a1 = 7.0685835f, av = a0 + (a1 - a0) * (float) (note - kLo) / (float) (kHi - kLo);
        dl->AddCircleFilled (c, r * .72f, hot ? IM_COL32 (44, 46, 52, 255) : IM_COL32 (29, 30, 33, 255));
        dl->PathArcTo (c, r * .9f, a0, a1); dl->PathStroke (IM_COL32 (255, 255, 255, 40), 0, 3.f);
        dl->PathArcTo (c, r * .9f, a0, av); dl->PathStroke (kAccent, 0, 3.f);
        dl->AddLine ({ c.x + std::cos (av) * r * .25f, c.y + std::sin (av) * r * .25f },
                     { c.x + std::cos (av) * r * .68f, c.y + std::sin (av) * r * .68f }, kInk, 2.5f);

        static const char* names[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        char label[16];
        std::snprintf (label, sizeof label, "%s%d", names[note % 12], note / 12 - 1);
        text ({ c.x - r - 34, c.y }, kInk, label, 18);
        ImGui::SetCursorScreenPos ({ c.x + r + 14, c.y - ImGui::GetFrameHeight() * .5f });
        ImGui::Checkbox ("Hold", &hold);
    }

    void load (int id)
    {
        using namespace mp::syn;
        for (auto& row : eng.cable) for (auto& c : row) c = false;
        auto plug = [this] (std::initializer_list<std::pair<int, int>> list) { for (auto c : list) eng.cable[c.first][c.second] = true; };
        if (id == 3)
            plug ({ { Pit1, SeqPit }, { Pit2, SeqPit }, { Gate1, SeqGate }, { Gate2, SeqGate }, { FoldIn, Saw1 }, { VcfIn, FoldO }, { VcfIn, Sqr2 },
                    { VcfCv, Env1O }, { VcaIn, VcfO }, { VcaCv, Env2O }, { PhsIn, VcaO }, { DelIn, PhsO }, { MainIn, DelO } });
        if (id < 2)
            plug ({ { Pit1, kPitch }, { Pit2, kPitch }, { VcfIn, Saw1 }, { VcfIn, Sqr2 }, { VcfCv, Env1O }, { Gate1, kGate },
                    { Gate2, kGate }, { VcaIn, VcfO }, { VcaCv, Env2O }, { DelIn, VcaO }, { MainIn, DelO } });
        if (id == 4)   // nur das Noetigste: Tonhoehe -> Oszillator -> Verstaerker (mit Huellkurve) -> Ausgang
            plug ({ { Pit1, kPitch }, { Gate2, kGate }, { VcaIn, Saw1 }, { VcaCv, Env2O }, { MainIn, VcaO } });
        if (id == 1) plug ({ { Fm1, Tri2 }, { VcfCv, LfoO } });
        eng.p[FmAmt1] = id == 1 ? .25f : 0.f;
    }

    mp::syn::Synth& eng;
    ImDrawList* dl = nullptr;
    std::vector<Jack> jacks; std::string help;
    std::array<float, 2048> wave {}; std::array<float, 48> band {}; float shown[mp::syn::NumOut] {}, vu = 0;
    int patch = 4, hover = -1, from = -1, note = 60, held = -1;
    float dragPos = 60.f;
    bool dim = false, hold = false;
    ImGuiID holdReset = 0;   // nach Doppelklick nicht gleich wieder ziehen
};
