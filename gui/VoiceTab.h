#pragma once
// Stimmgenerator: Text -> Piper (natuerlich) oder espeak-ng (Roboter) -> Effekte -> WAV -> Spur.
// So laeuft die Stimme durch Spur-FX und Aufnahme wie jedes andere Sample.
// Erst nach Room.h einbinden (Engine und miniaudio).
#include "imgui.h"
#include "RoomDraw.h"   // Farben und Zeichenhilfen des Space
#include <SDL.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <future>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

class VoiceTab
{
public:
    // Jeden Frame aufrufen, auch wenn der Tab zu ist
    void update (mp::Engine& eng)
    {
        if (job.valid() && job.wait_for (std::chrono::seconds (0)) == std::future_status::ready)
        {
            const std::string error = job.get();
            if (cancelled) { cancelled = false; status = "Stopped"; return; }
            if (! error.empty()) { status = error; return; }
            if (target < 0)   // direkt: unveraendert in den Master (und damit in die Aufnahme)
            {
                const auto s = eng.decode (wavPath, 600);
                if (! s) { status = "Could not load the file"; return; }
                eng.setSample (mp::kVoiceSlot, s);
                eng.samplePlay (mp::kVoiceSlot, false);
                status = "Playing";
                return;
            }
            auto& t = *eng.tracks[(size_t) target];
            before = t.getData();
            eng.loadFile (target, wavPath.c_str());
            waiting = true; deadline = SDL_GetTicks() + 5000;
        }
        if (waiting)   // starten, sobald die neuen Daten in der Spur sind
        {
            auto& t = *eng.tracks[(size_t) target];
            const auto d = t.getData();
            if (d && d != before)
            {
                waiting = false;
                if (cancelled) { cancelled = false; status = "Stopped"; }
                else { t.start (0); status = "Playing on track " + std::to_string (target + 1); }
            }
            else if (SDL_TICKS_PASSED (SDL_GetTicks(), deadline)) { waiting = cancelled = false; status = "Track did not load the file"; }
        }
    }

    // Gleiche Farben und Bedienelemente wie im Space (Room.h / RoomDraw.h)
    void draw (mp::Engine& eng)
    {
        namespace rd = mp::rd;
        pushStyle();
        ImGui::BeginChild ("voice");
        const ImVec2 org = ImGui::GetCursorScreenPos();
        const float fullW = ImGui::GetContentRegionAvail().x;
        const float x0 = org.x + 14;
        float y = org.y + 10;

        label (x0, y, "Engine");
        place (x0 + kLabel, y, kFader); ImGui::Combo ("##engine", &engine, "Natural (Piper)\0Robot (espeak)\0");
        const bool natural = engine == 0;
        y += kStep;
        if (natural)
        {
            label (x0, y, "Voice"); place (x0 + kLabel, y, kFader);
            if (ImGui::BeginCombo ("##piper", piperVoices()[(size_t) piper].label))
            {
                for (int i = 0; i < (int) piperVoices().size(); ++i)
                    if (ImGui::Selectable (piperVoices()[(size_t) i].label, i == piper)) piper = i;
                ImGui::EndCombo();
            }
            y += kStep;
        }
        else
        {
            label (x0, y, "Language"); place (x0 + kLabel, y, kFader);
            ImGui::Combo ("##lang", &lang, "Deutsch\0English\0Francais\0Italiano\0Espanol\0");
            y += kStep;
            static const char* names[] = { "Man", "Deep man", "Woman", "Bright woman", "Whisper", "Croak", "Old synth" };
            label (x0, y, "Character");
            for (int i = 0; i < 7; ++i)
                if (chip (100 + i, { x0 + kLabel + 14 + i * 32.f, y + 11 }, rd::roomColour (i * 2), std::to_string (i + 1), true, i == character, names[i])) character = i;
            label (x0 + kLabel + 7 * 32.f + 8, y, names[character]);
            y += kStep + 8;
        }

        ImGui::SetCursorScreenPos ({ x0, y });
        ImGui::InputTextMultiline ("##text", text, sizeof text, { fullW - 28, 110 });
        y += 122;
        line (org.x, y, fullW); y += 10;

        // zwei Felder wie "Controls" in VJ, bei schmalem Fenster untereinander
        const float pw = std::min (360.f, fullW - 28), hdr = 28, rows = 5 * kRow;
        const bool wide = fullW >= 2 * pw + 38;
        const float x1 = wide ? x0 + pw + 10 : x0, y1 = wide ? y : y + hdr + rows + 10;
        panel ({ x0, y }, pw, hdr + rows, "Voice");
        panel ({ x1, y1 }, pw, hdr + rows, "Effects");
        float a = y + hdr;
        fader (x0, a, pw, "Speed", speed, 80, 400, 170, "%d wpm");
        fader (x0, a, pw, "Pitch", pitch, 0, 99, 50, "%d");
        fader (x0, a, pw, "Size", size, .6f, 1.6f, 1.f, "%.2f");
        ImGui::BeginDisabled (natural);
        fader (x0, a, pw, "Word gap", gap, 0, 50, 0, "%d x 10 ms");
        ImGui::EndDisabled();
        fader (x0, a, pw, "Loudness", volume, 10, 200, 100, "%d %%");

        float c = y1 + hdr;
        fader (x1, c, pw, "Robot", robot, 0.f, 1.f, 0.f, "%.2f");
        fader (x1, c, pw, "Lo-fi", crush, 0.f, 1.f, 0.f, "%.2f");
        fader (x1, c, pw, "Echo", echo, 0.f, .8f, 0.f, "%.2f");
        fader (x1, c, pw, "Echo time", echoMs, 50, 800, 250, "%d ms");
        label (x1 + 8, c, "Backwards", kVjLabel);
        ImGui::SetCursorScreenPos ({ x1 + 8 + kLw, c });
        const bool back = backwards;
        if (back) ImGui::PushStyleColor (ImGuiCol_Button, ImVec4 (.88f, .28f, .17f, 1.f));
        if (ImGui::Button ("Reverse", { pw - kLw - 16, kRow - 2 })) backwards = ! backwards;
        if (back) ImGui::PopStyleColor();
        y = y1 + hdr + rows + 10;

        // Ziel: runde Knoepfe wie "Tracks" und "Samples" im Space
        ImGui::BeginDisabled (busy());
        label (x0, y, "Play on");
        if (chip (200, { x0 + kLabel + 14, y + 11 }, rd::kMaster, "D", true, target < 0, "Direct (clean), recorded")) target = -1;
        for (int i = 0; i < mp::kTracks; ++i)
        {
            const bool used = eng.tracks[(size_t) i]->hasAudio();
            if (chip (201 + i, { x0 + kLabel + 52 + i * 32.f, y + 11 }, rd::roomColour (i), std::to_string (i + 1), used, i == target,
                      used ? "In use: speaking replaces it" : "Empty track")) target = i;
        }
        y += kStep + 14;
        ImGui::SetCursorScreenPos ({ x0, y });
        if (ImGui::Button ("Speak", { 160, 24 }) && text[0] != 0) generate();
        ImGui::EndDisabled();
        ImGui::SameLine(); if (ImGui::Button ("Stop", { 90, 24 })) stop (eng);
        ImGui::SameLine(); if (ImGui::Button ("Reset", { 90, 24 })) reset();
        if (! wavPath.empty())
        {
            ImGui::SameLine();
            if (ImGui::Button ("Show in folder", { 130, 24 }))
                SDL_OpenURL (("file://" + std::filesystem::path (wavPath).parent_path().string()).c_str());
        }
        y += 34;
        if (! status.empty()) label (x0, y, status);
        ImGui::SetCursorScreenPos ({ x0, y }); ImGui::Dummy ({ 1, 24 });
        ImGui::EndChild();
        popStyle();
    }

private:
    static constexpr float kLabel = 90, kFader = 220, kColumn = 440, kStep = 30;

    static void pushStyle()
    {
        namespace rd = mp::rd;
        ImGui::PushStyleColor (ImGuiCol_ChildBg, rd::u32 (rd::kBg));
        ImGui::PushStyleColor (ImGuiCol_Text, rd::u32 (rd::kInk));
        ImGui::PushStyleColor (ImGuiCol_Button, ImVec4 (.17f, .19f, .24f, 1)); ImGui::PushStyleColor (ImGuiCol_ButtonHovered, ImVec4 (.24f, .27f, .34f, 1)); ImGui::PushStyleColor (ImGuiCol_ButtonActive, ImVec4 (.30f, .34f, .43f, 1));
        ImGui::PushStyleColor (ImGuiCol_FrameBg, ImVec4 (.11f, .13f, .17f, 1)); ImGui::PushStyleColor (ImGuiCol_FrameBgHovered, ImVec4 (.16f, .18f, .24f, 1)); ImGui::PushStyleColor (ImGuiCol_SliderGrab, ImVec4 (.55f, .62f, .75f, 1));
        ImGui::PushStyleVar (ImGuiStyleVar_FrameRounding, 4.f);
    }
    static void popStyle() { ImGui::PopStyleVar(); ImGui::PopStyleColor (8); }

    static void label (float x, float y, const std::string& s, mp::rd::Col c = mp::rd::kInk)
    {
        mp::rd::text (ImGui::GetWindowDrawList(), 13, { x, y + 4 }, mp::rd::u32 (c), s);
    }
    static void place (float x, float y, float w) { ImGui::SetCursorScreenPos ({ x, y }); ImGui::SetNextItemWidth (w); }
    static void line (float x, float y, float w) { ImGui::GetWindowDrawList()->AddRectFilled ({ x, y }, { x + w, y + 1 }, mp::rd::u32 (mp::rd::kGrid, .25f)); }

    static constexpr float kRow = 26, kLw = 76, kValW = 70;
    static constexpr mp::rd::Col kVjLabel { 180 / 255.f, 181 / 255.f, 185 / 255.f }, kVjDim { 119 / 255.f, 120 / 255.f, 125 / 255.f };

    static void panel (ImVec2 p, float w, float h, const char* title)
    {
        auto* dl = ImGui::GetWindowDrawList();
        dl->AddRectFilled (p, { p.x + w, p.y + h + 4 }, IM_COL32 (21, 22, 26, 200), 12.f);
        dl->AddRect (p, { p.x + w, p.y + h + 4 }, IM_COL32 (255, 255, 255, 20), 12.f);
        label (p.x + 8, p.y + 3, title, kVjDim);
    }

    // Flacher Fader wie in VjTab.h. Doppelklick = Grundwert
    template <typename T>
    void fader (float x, float& y, float pw, const char* name, T& v, T lo, T hi, T def, const char* format)
    {
        label (x + 8, y, name, kVjLabel);
        const ImVec2 p (x + 8 + kLw, y), size (pw - kLw - 16 - kValW, kRow - 2);
        ImGui::SetCursorScreenPos (p);
        ImGui::InvisibleButton (name, size);
        const bool active = ImGui::IsItemActive(), hot = active || ImGui::IsItemHovered();
        if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked (0)) { v = def; holdReset = ImGui::GetItemID(); }
        if (! active && holdReset == ImGui::GetItemID()) holdReset = 0;
        if (active && holdReset != ImGui::GetItemID())
        {
            const float u = std::clamp ((ImGui::GetIO().MousePos.x - p.x) / size.x, 0.f, 1.f);
            const float raw = (float) lo + (float) (hi - lo) * u;
            if constexpr (std::is_same_v<T, int>) v = (int) std::lround (raw); else v = raw;
        }

        auto* dl = ImGui::GetWindowDrawList();
        const float th = std::min (size.y, 16.f), top = p.y + (size.y - th) * .5f, x0 = p.x, x1 = p.x + size.x;
        const float px = std::clamp (x0 + size.x * (float) (v - lo) / (float) (hi - lo), x0 + 1.f, x1 - 1.f);
        dl->AddRectFilled ({ x0, top }, { x1, top + th }, IM_COL32 (29, 30, 33, 255), 2.5f);
        if (px - x0 > 1.5f)
            dl->AddRectFilled ({ x0 + 1, top + 2 }, { px, top + th - 2 }, hot ? IM_COL32 (100, 104, 112, 255) : IM_COL32 (84, 88, 94, 255), 1.5f);
        dl->AddRectFilled ({ px - 1, top + 1 }, { px + 1, top + th - 1 }, IM_COL32 (220, 221, 224, hot ? 255 : 215), 1.f);
        dl->AddRect ({ x0, top }, { x1, top + th }, IM_COL32 (255, 255, 255, 18), 2.5f);

        char b[32]; std::snprintf (b, sizeof b, format, v);
        label (x + pw - 8 - mp::rd::textSize (13, b).x, y, b, kVjLabel);
        y += kRow;
    }

    // Runder Knopf wie im Space: dunkle Flaeche, Farbe als Ring, weisse Schrift
    static bool chip (int id, ImVec2 c, mp::rd::Col k, const std::string& s, bool filled, bool on, const char* tip)
    {
        namespace rd = mp::rd;
        auto* g = ImGui::GetWindowDrawList();
        if (filled) g->AddCircleFilled (c, 14, rd::u32 (rd::dark (k, 1.4f)));
        g->AddCircle (c, 13, rd::u32 (k, filled ? 1.f : .6f), 0, filled ? 2.f : 1.5f);
        if (on) g->AddCircle (c, 15.5f, rd::u32 (rd::kInk), 0, 2.f);
        for (float dx : { 0.f, .6f }) rd::textC (g, 17, c.x + dx, c.y, rd::u32 ({ 1, 1, 1 }, filled ? 1.f : .85f), s);
        ImGui::PushID (id); ImGui::SetCursorScreenPos ({ c.x - 14, c.y - 14 });
        const bool hit = ImGui::InvisibleButton ("chip", { 28, 28 });
        ImGui::SetItemTooltip ("%s", tip);
        ImGui::PopID();
        return hit;
    }

    struct Fx { float robot, crush, echo, rate; int echoMs; bool backwards; float volume; };

    bool busy() const { return job.valid() || waiting; }

    void stop (mp::Engine& eng)
    {
        if (busy()) cancelled = true;          // noch in Arbeit: nicht mehr starten
        else if (target < 0) eng.sampleStop (mp::kVoiceSlot);
        else if (auto& t = *eng.tracks[(size_t) target]; t.playing) t.pause();
        status = "Stopped";
    }

    struct PiperVoice { const char* label; const char* model; };
    static const std::vector<PiperVoice>& piperVoices()
    {
        static const std::vector<PiperVoice> v {
            { "Deutsch, man",   "de_DE-thorsten-medium" }, { "Deutsch, woman", "de_DE-kerstin-low" },
            { "English, man",   "en_US-ryan-high" },       { "English, woman", "en_US-lessac-medium" },
            { "Francais",       "fr_FR-siwis-medium" },    { "Italiano",       "it_IT-paola-medium" },
            { "Espanol",        "es_ES-davefx-medium" } };
        return v;
    }

    void reset()
    {
        speed = 170; pitch = 50; gap = 0; volume = 100; echoMs = 250;
        size = 1.f; robot = crush = echo = 0.f; backwards = false;
    }

    void generate()
    {
        namespace fs = std::filesystem;
        const char* home = std::getenv ("HOME"); if (home == nullptr) home = std::getenv ("USERPROFILE");
        const fs::path user (home != nullptr ? home : ".");
        const fs::path dir = user / "Documents" / "JMN-Tool" / "Voice";
        std::error_code ec; fs::create_directories (dir, ec);

        const std::string base = "voice-" + std::to_string ((long long) std::time (nullptr)) + "-" + std::to_string (++count);
        const std::string txt = (dir / (base + ".txt")).string(), raw = (dir / (base + "-raw.wav")).string();
        wavPath = (dir / (base + ".wav")).string();

        // Der Text geht ueber eine Datei, nie ueber die Kommandozeile
        FILE* f = std::fopen (txt.c_str(), "wb");
        if (f == nullptr) { status = "Cannot write to " + dir.string(); return; }
        std::fputs (text, f); std::fclose (f);

        static const char* langs[]  = { "de", "en", "fr", "it", "es" };
        static const char* voices[] = { "m3", "m7", "f2", "f4", "whisper", "croak", "klatt" };
        // "Size" spielt das Sample langsamer/schneller ab; die Engine gleicht das Sprechtempo aus.
        // Piper kennt keine Tonhoehe, dort steckt "Pitch" mit in der Abspielrate
        const bool natural = engine == 0;
        const float rate = (natural ? std::pow (2.f, (pitch - 50) / 100.f) : 1.f) / size;
        std::string cmd, help;
        if (natural)
        {
            const fs::path piperDir = user / ".jmn-piper";
           #ifdef _WIN32
            const fs::path python = piperDir / "Scripts" / "python.exe";
           #else
            const fs::path python = piperDir / "bin" / "python";
           #endif
            const float length = std::clamp (170.f * rate / (float) speed, .3f, 3.f);
            cmd = "\"" + python.string() + "\" -m piper -m " + piperVoices()[(size_t) piper].model
                + " --data-dir \"" + (piperDir / "voices").string() + "\""
                + " --length-scale " + decimal (length) + " --volume " + "0.80"
                + " -i \"" + txt + "\" -f \"" + raw + "\"";
            help = std::string ("Piper failed. Is it installed, with the voice ") + piperVoices()[(size_t) piper].model + "?";
        }
        else
        {
            const int spk = std::clamp ((int) std::lround (speed / rate), 80, 450);
            cmd = std::string ("espeak-ng -v ") + langs[lang] + "+" + voices[character]
                + " -s " + std::to_string (spk) + " -p " + std::to_string (pitch)
                + " -g " + std::to_string (gap) + " -a 80"
                + " -b 1 -f \"" + txt + "\" -w \"" + raw + "\"";
            help = "espeak-ng failed. Is it installed? (sudo apt install espeak-ng)";
        }
        const Fx fx { robot, crush, echo, rate, echoMs, backwards, volume / 100.f };

        status = "Generating...";
        job = std::async (std::launch::async, [cmd, help, txt, raw, out = wavPath, fx]
        {
            std::error_code e;
            const int rc = std::system (cmd.c_str());
            std::filesystem::remove (txt, e);
            if (rc != 0) return help;
            const bool ok = process (raw, out, fx);
            std::filesystem::remove (raw, e);
            return ok ? std::string() : std::string ("Could not process the audio file");
        });
    }

    // Immer mit Punkt, auch wenn das System auf Komma eingestellt ist
    static std::string decimal (float v)
    {
        const int h = (int) std::lround (v * 100);
        return std::to_string (h / 100) + "." + std::to_string (h / 10 % 10) + std::to_string (h % 10);
    }

    static bool process (const std::string& in, const std::string& out, const Fx& fx)
    {
        constexpr int sr = 48000;
        ma_decoder_config dc = ma_decoder_config_init (ma_format_f32, 1, sr);
        dc.resampling.linear.lpfOrder = MA_MAX_FILTER_ORDER;         // sauberer auf 48 kHz
        ma_uint64 n = 0; void* data = nullptr;
        if (ma_decode_file (in.c_str(), &dc, &n, &data) != MA_SUCCESS) return false;
        const float* src = static_cast<const float*> (data);
        std::vector<float> x;
        const auto at = [&] (long long i) { return src[std::clamp (i, 0LL, (long long) n - 1)]; };
        for (double pos = 0; pos + 1 < (double) n; pos += fx.rate)   // Groesse, kubisch interpoliert
        {
            const long long i = (long long) pos; const float a = (float) (pos - (double) i);
            const float p0 = at (i - 1), p1 = at (i), p2 = at (i + 1), p3 = at (i + 2);
            x.push_back (p1 + .5f * a * (p2 - p0 + a * (2 * p0 - 5 * p1 + 4 * p2 - p3 + a * (3 * (p1 - p2) + p3 - p0))));
        }
        ma_free (data, nullptr);
        if (x.empty()) return false;

        const int hold = 1 + (int) (fx.crush * 11);                  // Lo-fi: tiefere Rate ...
        const float steps = std::pow (2.f, 15.f - fx.crush * 11.f);  // ... und weniger Bits
        float held = 0;
        for (size_t i = 0; i < x.size(); ++i)
        {
            const float ring = (float) std::sin (6.283185307 * 55.0 * (double) i / sr);
            x[i] *= 1.f - fx.robot + fx.robot * ring * 1.4f;
            if (fx.crush > 0)
            {
                if (i % (size_t) hold == 0) held = std::round (x[i] * steps) / steps;
                x[i] = held;
            }
        }
        if (fx.backwards) std::reverse (x.begin(), x.end());

        if (fx.echo > 0)
        {
            const size_t d = (size_t) (fx.echoMs * sr / 1000);
            x.resize (x.size() + d * 5, 0.f);                        // Ausklang anhaengen
            for (size_t i = d; i < x.size(); ++i) x[i] += fx.echo * x[i - d];
        }

        // Nie uebersteuern: Spitze auf hoechstens -1 dBFS
        float peak = 0;
        for (float v : x) peak = std::max (peak, std::abs (v));
        if (peak > 0)
        {
            const float gain = std::min (.89f, .6f * fx.volume) / peak;
            for (float& v : x) v *= gain;
        }
        // 10 ms ein- und ausblenden, sonst knackt es am Anfang und Ende
        const size_t fade = std::min (x.size() / 2, (size_t) (sr / 100));
        for (size_t i = 0; i < fade; ++i)
        {
            const float g = (float) i / (float) fade;
            x[i] *= g; x[x.size() - 1 - i] *= g;
        }

        std::vector<float> st (x.size() * 2);
        for (size_t i = 0; i < x.size(); ++i) st[2 * i] = st[2 * i + 1] = std::clamp (x[i], -1.f, 1.f);

        ma_encoder_config ec = ma_encoder_config_init (ma_encoding_format_wav, ma_format_f32, 2, sr);
        ma_encoder enc;
        if (ma_encoder_init_file (out.c_str(), &ec, &enc) != MA_SUCCESS) return false;
        const bool ok = ma_encoder_write_pcm_frames (&enc, st.data(), x.size(), nullptr) == MA_SUCCESS;
        ma_encoder_uninit (&enc);
        return ok;
    }

    char text[2000] = "Joyeux Noel und willkommen zur Show!";
    int engine = 0, piper = 0, lang = 0, character = 0, speed = 170, pitch = 50, gap = 0, volume = 100, echoMs = 250;
    float size = 1.f, robot = 0.f, crush = 0.f, echo = 0.f;
    bool backwards = false, waiting = false, cancelled = false;
    int target = -1, count = 0;
    Uint32 deadline = 0;
    ImGuiID holdReset = 0;
    std::string status, wavPath;
    std::future<std::string> job;
    decltype (std::declval<mp::Track&>().getData()) before {};
};
