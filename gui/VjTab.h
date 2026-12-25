#pragma once
// VJ-Tab fuer das ImGui-GUI: Steuerzeile, grosses Bild, Regler-Feld, Slots in zwei Reihen (50, mit "Folder..." bis 100).
// Bilder und Videos liest das Programm "ffmpeg" (muss installiert sein, "ffprobe" fuer Rueckwaerts), es liefert rohe RGBA-Bilder ueber eine Pipe.
// Braucht C++17, SDL2, OpenGL. Nach Room.h / imgui.h / SDL_opengl.h einbinden (braucht mp::Engine).
#include "FileDialog.h"
#include "VjFx.h"
#include "VjTour.h"
#include "VjCloud.h"
#include "VjForest.h"
#if __has_include("VjSurface.h")
#include "VjSurface.h"
#define VJ_HAS_SURFACE 1
#else
// VjSurface.h fehlt: leerer Ersatz, damit es kompiliert (Surface-Knopf ist dann ausgeblendet)
namespace vj { struct Surface { float topView = 0; template <class... A> void draw (A&&...) {} }; }
#define VJ_HAS_SURFACE 0
#endif
#include "VjRecord.h"
#include "Midi.h"
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <sstream>

class VjTab
{
public:
    static constexpr int kSlots = 100, kW = 960, kH = 540;

    VjTab()
    {
        std::ifstream in (slotFile());
        int lines = 0; for (auto& s : slots) { if (! std::getline (in, s.path)) break; ++lines; }
        if (lines > 1) shown = lines;   // eine Zeile je Knopf
        for (int i = 0; i < kSlots; ++i)
            if (! slots[(size_t) i].path.empty()) { slots[(size_t) i].credit = loadCredit (slots[(size_t) i].path); queueThumb (i); }
    }
    ~VjTab() { stopThreads(); }
    VjTab (const VjTab&) = delete;
    VjTab& operator= (const VjTab&) = delete;

    // Datei in den ersten freien Slot (Drag & Drop); ein Ordner laedt alle Clips darin
    void drop (const std::string& path)
    {
        std::error_code ec;
        if (std::filesystem::is_directory (path, ec)) { openFolder (path); return; }
        for (int i = 0; i < shown; ++i)
            if (slots[(size_t) i].path.empty()) { assign (i, path); return; }
        if (shown < kSlots) assign (shown++, path);
    }

    // Alle Bilder und Videos des Ordners nach Namen auf die Knoepfe legen (ersetzt die bisherige Belegung); die Knoepfe teilen sich die Breite
    void openFolder (const std::string& dir)
    {
        namespace fs = std::filesystem;
        std::vector<std::string> files; std::error_code ec;
        for (fs::directory_iterator it (dir, ec), end; ! ec && it != end; it.increment (ec))
        {
            std::string e = it->path().extension().string();
            for (auto& c : e) c = (char) std::tolower ((unsigned char) c);
            static const char* ok[] = { ".png", ".jpg", ".jpeg", ".bmp", ".gif", ".mp4", ".mov", ".mkv", ".webm", ".avi", ".m4v", ".ogv", ".ogx" };
            std::error_code ec2;
            if (it->path().filename().string()[0] != '.' && it->is_regular_file (ec2))
                for (const char* x : ok) if (e == x) { files.push_back (it->path().string()); break; }
        }
        if (files.empty()) return;
        std::sort (files.begin(), files.end());
        stop(); active = -1;   // das letzte Bild bleibt stehen, bis der erste neue Clip da ist
        { std::lock_guard<std::mutex> l (thumbLock); jobs.clear(); thumbs.clear(); }
        for (int i = 0; i < kSlots; ++i) clearSlot (i);
        const int n = std::min ((int) files.size(), kSlots);
        shown = std::max (2, n);
        for (int i = 0; i < n; ++i) { slots[(size_t) i].path = files[(size_t) i]; slots[(size_t) i].credit = loadCredit (files[(size_t) i]); }
        save();
        for (int i = 0; i < n; ++i) queueThumb (i);
        trigger (0);
    }

    // Optional: Analyse des Master-Signals (je 0..1), jedes Bild aufrufen. Ohne Aufruf laufen die Effekte nach dem Takt.
    void setHarmonics (float f0, float rich, float conf) { harmF0 = f0; harmRich = rich; harmConf = conf; cloud.setHarmonics (f0, rich, conf, ImGui::GetIO().DeltaTime); }
    void setAudio (float bass, float mid, float high, float kick, float hat) { au = { bass, mid, high, kick, hat }; if (mid <= gate) au = {}; auTime = ImGui::GetTime(); }   // unter der Schwelle = Stille

    // Regler 20..36, Schalter 80..83, Noten ab 36 = Slots
    void handleMidi (const mp::MidiMsg& m)
    {
        if ((m.status & 0xf0) == 0x90)
        {
            const int i = m.d1 - 36; if (m.d2 > 0 && i >= 0 && i < kSlots) trigger (i);
            return;
        }
        if ((m.status & 0xf0) != 0xb0) return;
        const float x = (float) m.d2 / 127.f; const bool on = m.d2 >= 64;
        auto set = [x] (float& v, float lo, float hi, float mid)
        {
            const float skew = mid > lo ? std::log (.5f) / std::log ((mid - lo) / (hi - lo)) : 1.f;
            v = lo + (hi - lo) * std::pow (x, 1.f / skew);
        };
        switch (m.d1)
        {
            case 20: set (atmo, 0, 1, 0); break;      case 21: set (fog, 0, 1, 0); break;       case 22: set (glitch, 0, 1, 0); break;
            case 23: set (dist, 0, 1, 0); break;      case 24: set (emis, 0, 1, 0); break;      case 25: set (sat, 0, 2, 0); break;
            case 26: set (light, .3f, 2.5f, 1); break; case 27: set (feed, 0, 1, 0); break;     case 28: set (trail, 0, 1, 0); break;
            case 29: set (curves, 0, 1, 0); break;    case 30: set (turn, -1, 1, 0); break;     case 31: set (tilt, -1, 1, 0); break;
            case 32: set (react, 0, 1, 0); break;     case 33: set (video, 0, 1, 0); break;     case 34: set (vidSize, .25f, 4, 1); break;
            case 36: set (punch, 0, 1, 0); break;
            case 80: switchScene (0, on); break;
            case 81: tour.reverse = on; break;
            case 82: switchScene (2, on); break;
            case 83: tour.paused = on; break;
            case 84: switchScene (1, on); break;
            default: break;
        }
    }

    // Vor dem Loeschen des GL-Kontexts aufrufen
    void shutdown()
    {
        stopThreads();
        tour.release();
        for (auto& s : slots) if (s.thumb != 0) { glDeleteTextures (1, &s.thumb); s.thumb = 0; }
        if (tex != 0) { glDeleteTextures (1, &tex); tex = 0; texW = texH = 0; }
    }

    void draw (mp::Engine& eng)
    {
        // Takt: erste laufende Spur, sonst 120 BPM nach Uhr
        const double now = ImGui::GetTime();
        double bpm = 120.0, beat = now * 2.0;
        for (int i = 0; i < mp::kTracks; ++i)
        {
            auto& t = *eng.tracks[(size_t) i];
            if (t.hasAudio() && t.playing && t.playBpm.load() > 20)
            {
                bpm = t.playBpm.load();
                beat = t.effPos() * bpm / 60.0;
                break;
            }
        }
        if (! started) { started = true; for (int i = 0; i < kSlots; ++i) if (! slots[(size_t) i].path.empty()) { trigger (i); break; } }
        for (const auto& m : mp::midiBus().take()) handleMidi (m);   // Steuerung aus Strudel
        lastBpm = bpm;

        const ImVec2 pos = ImGui::GetCursorScreenPos(), avail = ImGui::GetContentRegionAvail();
        const float w = std::max (600.f, avail.x), h = std::max (400.f, avail.y);
        const bool pads = scene < 1;   // Forest, Cloud und Surface: ohne Video-Leiste
        const ImVec2 videoA (pos.x, pos.y + kUiRow), videoB (pos.x + w, pos.y + h - (pads ? kBar : 0.f));

        takeThumbs();
        ImGui::PushStyleVar (ImGuiStyleVar_FrameRounding, 4.f);
        const ImVec4 grey (.20f, .21f, .23f, 1.f), hi (.28f, .29f, .32f, 1.f), dark (.11f, .12f, .13f, 1.f);
        const ImGuiCol cols[] = { ImGuiCol_Button, ImGuiCol_ButtonHovered, ImGuiCol_ButtonActive, ImGuiCol_FrameBg, ImGuiCol_FrameBgHovered, ImGuiCol_Header, ImGuiCol_HeaderHovered };
        const ImVec4 vals[] = { grey, hi, hi, dark, grey, grey, hi };
        for (int i = 0; i < 7; ++i) ImGui::PushStyleColor (cols[i], vals[i]);
        updateScenes();
        render (videoA, videoB, beat, bpm);
        drawToolbar (pos, w);
        if (scene != 1) drawFaders (videoA, videoB);
        drawForestControls (videoA, videoB);
        if (pads) drawPads (ImVec2 (pos.x, pos.y + h - kBar), w);
        keys();
        popups();
        ImGui::PopStyleColor (7);
        ImGui::PopStyleVar();
        ImGui::SetCursorScreenPos (pos);
        ImGui::Dummy (ImVec2 (w, h));
    }

private:
    static constexpr float kUiRow = 38.f, kBar = 138.f, kBlendSeconds = 3.f;
    static constexpr ImU32 cBg = IM_COL32 (21, 22, 26, 255), cPanel = IM_COL32 (34, 35, 41, 255), cEdge = IM_COL32 (58, 59, 64, 255), cAccent = IM_COL32 (224, 72, 43, 255),
                           cCue = IM_COL32 (242, 163, 58, 255), cLabel = IM_COL32 (180, 181, 185, 255), cDim = IM_COL32 (119, 120, 125, 255), cInk = IM_COL32 (236, 235, 230, 255);

    struct Slot { std::string path, credit; GLuint thumb = 0; int tw = 0, th = 0; };
    struct Audio { float bass = 0, mid = 0, high = 0, kick = 0, hat = 0; };
    struct Thumb { int slot; std::string path; vj::Pic pic; };

    // ---- Dateien ----
    static std::string slotFile()
    {
        const char* home = std::getenv ("HOME");
        return std::string (home != nullptr ? home : ".") + "/.jmn-vj-slots.txt";
    }
    static std::string quote (const std::string& s)   // fuer die Shell
    {
        std::string q = "'";
        for (char c : s) { if (c == '\'') q += "'\\''"; else q += c; }
        return q + "'";
    }
    static std::string fileName (const std::string& p) { return p.substr (p.find_last_of ('/') + 1); }
    static bool isStill (const std::string& p)
    {
        const auto dot = p.rfind ('.');
        if (dot == std::string::npos) return false;
        std::string e = p.substr (dot + 1);
        for (auto& c : e) c = (char) std::tolower ((unsigned char) c);
        return e == "png" || e == "jpg" || e == "jpeg" || e == "bmp";
    }
    static std::string scaleFilter (int w, int h) { const std::string s = std::to_string (w) + ":" + std::to_string (h); return "scale=" + s + ":force_original_aspect_ratio=increase,crop=" + s; }

    void save() const { std::ofstream out (slotFile()); for (int i = 0; i < shown; ++i) out << slots[(size_t) i].path << '\n'; }
    void assign (int i, const std::string& path)
    {
        clearSlot (i);
        slots[(size_t) i].path = path; slots[(size_t) i].credit = loadCredit (path);
        save(); queueThumb (i); trigger (i);
    }
    void clearSlot (int i)
    {
        auto& s = slots[(size_t) i];
        if (i == active) { stop(); active = -1; hasPicture = false; frame = {}; }
        if (s.thumb != 0) glDeleteTextures (1, &s.thumb);
        s = {};
    }
    void choose (int i)
    {
        const std::string path = mp::chooseFile ("Bild oder Video laden",
                                                 "Bild/Video | *.png *.jpg *.jpeg *.bmp *.gif *.mp4 *.mov *.mkv *.webm *.avi *.m4v *.ogv");
        if (! path.empty()) assign (i, path);
    }
    // Der Dateidialog waehlt nur Dateien: eine beliebige Datei im Ordner anklicken
    void chooseFolder()
    {
        const std::string path = mp::chooseFile ("Ordner oeffnen: eine beliebige Datei darin waehlen",
                                                 "Bild/Video | *.png *.jpg *.jpeg *.bmp *.gif *.mp4 *.mov *.mkv *.webm *.avi *.m4v *.ogv *.ogx");
        if (! path.empty()) openFolder (std::filesystem::path (path).parent_path().string());
    }

    // ---- Credits: "credits.txt" im Ordner der Clips, pro Zeile "Dateiname | Credit" (wie VJ.h) ----
    static std::string trim (const std::string& s) { const auto a = s.find_first_not_of (" \t\r\n"); if (a == std::string::npos) return {}; return s.substr (a, s.find_last_not_of (" \t\r\n") - a + 1); }
    static std::string creditKey (std::string n)
    {
        n = trim (n); std::replace (n.begin(), n.end(), '_', ' ');
        const auto dot = n.rfind ('.'); if (dot != std::string::npos && dot > 0) n.resize (dot);
        for (auto& c : n) c = (char) std::tolower ((unsigned char) c);
        return trim (n);
    }
    static std::string creditList (const std::string& p) { const auto s = p.find_last_of ('/'); return (s == std::string::npos ? std::string() : p.substr (0, s + 1)) + "credits.txt"; }
    static bool creditLineIs (const std::string& line, const std::string& name)
    {
        const auto t = trim (line); const auto bar = t.find ('|');
        return bar != std::string::npos && t[0] != '#' && creditKey (t.substr (0, bar)) == creditKey (name);
    }
    static std::string loadCredit (const std::string& p)
    {
        std::ifstream in (creditList (p)); std::string l;
        while (std::getline (in, l)) if (creditLineIs (l, fileName (p))) return trim (l.substr (l.find ('|') + 1));
        std::ifstream old (p + ".credit.txt"); std::stringstream ss; if (old) ss << old.rdbuf();
        return trim (ss.str());
    }
    static bool saveCredit (const std::string& p, const std::string& txt)
    {
        std::vector<std::string> lines; bool done = false;
        {
            std::ifstream in (creditList (p)); std::string l;
            if (! in && txt.empty()) { std::remove ((p + ".credit.txt").c_str()); return true; }
            while (std::getline (in, l))
            {
                if (! creditLineIs (l, fileName (p))) { lines.push_back (l); continue; }
                if (! done && ! txt.empty()) lines.push_back (fileName (p) + " | " + txt);
                done = true;
            }
        }
        if (! done && ! txt.empty()) lines.push_back (fileName (p) + " | " + txt);
        std::ofstream out (creditList (p)); if (! out) return false;
        for (const auto& l : lines) out << l << '\n';
        std::remove ((p + ".credit.txt").c_str());
        return (bool) out.flush();
    }

    // ---- Vorschaubilder (im Hintergrund) ----
    void queueThumb (int i)
    {
        std::lock_guard<std::mutex> l (thumbLock);
        jobs.push_back ({ i, slots[(size_t) i].path, {} });
        if (thumbBusy) return;
        if (thumbThread.joinable()) thumbThread.join();
        thumbBusy = true; thumbQuit = false;
        thumbThread = std::thread ([this]
        {
            for (;;)
            {
                Thumb job;
                {
                    std::lock_guard<std::mutex> g (thumbLock);
                    if (jobs.empty() || thumbQuit) { thumbBusy = false; return; }
                    job = std::move (jobs.front()); jobs.pop_front();
                }
                job.pic.resize (120, 68);
                const std::string cmd = "ffmpeg -nostdin -loglevel error -i " + quote (job.path) + " -an -frames:v 1 -vf " + scaleFilter (120, 68) + " -f rawvideo -pix_fmt rgba - 2>/dev/null";
                if (FILE* p = popen (cmd.c_str(), "r"))
                {
                    const bool ok = std::fread (job.pic.px.data(), 1, job.pic.px.size(), p) == job.pic.px.size();
                    pclose (p);
                    if (ok) { std::lock_guard<std::mutex> g (thumbLock); thumbs.push_back (std::move (job)); }
                }
            }
        });
    }
    static void uploadTex (GLuint& t, int w, int h, const unsigned char* px)
    {
        GLint old = 0, align = 4; glGetIntegerv (GL_TEXTURE_BINDING_2D, &old); glGetIntegerv (GL_UNPACK_ALIGNMENT, &align);
        if (t == 0)
        {
            glGenTextures (1, &t);
            glBindTexture (GL_TEXTURE_2D, t);
            glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        }
        glBindTexture (GL_TEXTURE_2D, t);
        glPixelStorei (GL_UNPACK_ALIGNMENT, 1);
        glTexImage2D (GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
        glPixelStorei (GL_UNPACK_ALIGNMENT, align);
        glBindTexture (GL_TEXTURE_2D, (GLuint) old);
    }
    void takeThumbs()
    {
        std::lock_guard<std::mutex> l (thumbLock);
        for (auto& t : thumbs)
        {
            auto& s = slots[(size_t) t.slot];
            if (s.path != t.path) continue;
            uploadTex (s.thumb, t.pic.w, t.pic.h, t.pic.px.data()); s.tw = t.pic.w; s.th = t.pic.h;
        }
        thumbs.clear();
    }

    // ---- Wiedergabe ----
    void stop()
    {
        quit = true;
        if (reader.joinable()) reader.join();
    }
    void stopThreads()
    {
        stop();
        thumbQuit = true;
        if (thumbThread.joinable()) thumbThread.join();
    }
    static double duration (const std::string& path)
    {
        double d = 0.0;
        if (FILE* p = popen (("ffprobe -v error -show_entries format=duration -of csv=p=0 " + quote (path)).c_str(), "r"))
        {
            if (std::fscanf (p, "%lf", &d) != 1) d = 0.0;
            pclose (p);
        }
        return d;
    }
    void publish (const std::vector<unsigned char>& buf) { std::lock_guard<std::mutex> l (lock); shared = buf; fresh = true; }
    void pace (std::chrono::steady_clock::time_point& due) const   // 30 Bilder pro Sekunde
    {
        using clock = std::chrono::steady_clock;
        while (! quit && clock::now() < due) std::this_thread::sleep_for (std::chrono::milliseconds (2));
        due += std::chrono::microseconds (33333);
        if (clock::now() - due > std::chrono::milliseconds (500)) due = clock::now();
    }
    void play (const std::string& path)   // laeuft im Lese-Thread
    {
        const size_t bytes = (size_t) kW * kH * 4;
        std::vector<unsigned char> buf (bytes);
        const std::string head = "ffmpeg -nostdin -loglevel error ", tail = " -an -vf " + scaleFilter (kW, kH) + ",fps=30 -f rawvideo -pix_fmt rgba - 2>/dev/null";
        if (isStill (path))
        {
            FILE* p = popen ((head + "-i " + quote (path) + tail).c_str(), "r");
            if (p != nullptr && std::fread (buf.data(), 1, bytes, p) == bytes) publish (buf); else failed = true;
            if (p != nullptr) pclose (p);
            return;
        }
        const double len = duration (path);
        double at = 0.0; bool any = false; int empty = 0;
        auto due = std::chrono::steady_clock::now();
        while (! quit && empty < 3)
        {
            if (reverse && len > 0.0)   // rueckwaerts: je 1 s dekodieren und von hinten ausgeben
            {
                if (at <= .02) at = len;
                const double from = std::max (0.0, at - 1.0);
                std::vector<std::vector<unsigned char>> chunk;
                if (FILE* p = popen ((head + "-ss " + std::to_string (from) + " -t " + std::to_string (at - from) + " -i " + quote (path) + tail).c_str(), "r"))
                {
                    while (! quit && chunk.size() < 32 && std::fread (buf.data(), 1, bytes, p) == bytes) chunk.push_back (buf);
                    pclose (p);
                }
                empty = chunk.empty() ? empty + 1 : 0;
                for (size_t i = chunk.size(); i-- > 0 && ! quit && reverse;) { pace (due); publish (chunk[i]); any = true; at = from + (double) i / 30.0; }
                if (reverse) at = from;
            }
            else
            {
                FILE* p = popen ((head + "-ss " + std::to_string (at) + " -i " + quote (path) + tail).c_str(), "r");
                if (p == nullptr) break;
                int n = 0; bool turned = false;
                while (! quit && std::fread (buf.data(), 1, bytes, p) == bytes)
                {
                    pace (due); publish (buf); any = true; ++n; at += 1.0 / 30.0;
                    if (reverse && len > 0.0) { turned = true; break; }
                }
                pclose (p);
                empty = n == 0 ? empty + 1 : 0;
                if (! turned) at = 0.0;   // Ende: von vorn
            }
        }
        if (! any && ! quit) failed = true;
    }
    void trigger (int i)
    {
        if (slots[(size_t) i].path.empty()) return;
        stop();
        active = i; quit = false; fresh = false; failed = false;   // das alte Bild bleibt stehen, bis das erste neue da ist
        reader = std::thread ([this, path = slots[(size_t) i].path] { play (path); });
    }
    void next()
    {
        for (int k = 1; k <= kSlots; ++k)
        {
            const int i = (std::max (active, -1) + k) % kSlots;
            if (! slots[(size_t) i].path.empty()) { if (i != active) trigger (i); return; }
        }
    }

    // ---- Bild rechnen und zeigen ----
    bool effectsOn() const { return dist > .005f || emis > .005f || punch > .005f || glitch > .005f || trail > .005f || feed > .005f || colActive; }

    void render (ImVec2 a, ImVec2 b, double beat, double bpm)
    {
        const double now = ImGui::GetTime();
        const float aw = b.x - a.x, ah = b.y - a.y;
        auto* dl = ImGui::GetWindowDrawList();
        dl->AddRectFilled (a, b, IM_COL32_BLACK);

        bool newPicture = false;
        {
            std::lock_guard<std::mutex> l (lock);
            if (fresh) { frame.w = kW; frame.h = kH; frame.px.swap (shared); fresh = false; hasPicture = newPicture = true; }
        }
        if (failed) { hasPicture = false; frame = {}; }   // neue Datei nicht lesbar: nicht beim alten Bild haengen bleiben

        // Musik: aus setAudio(), sonst aus dem Takt
        const bool live = now - auTime < .25 && au.bass + au.mid + au.high > .03f;   // nur wenn wirklich Musik spielt
        const float env = live ? au.kick : 0.f;   // ohne Musik kein Puls
        const float bassV = live ? au.bass : 0.f, hatV = live ? au.hat : 0.f, lvl = live ? std::max (au.bass, au.mid) : 0.f;
        fxBass = bassV * react;
        updateColour ((float) std::min (.25, std::max (0.0, now - lastTime)), live);
        const bool pulse = fx == 0 || fx == 3, flash = fx == 1 || fx == 3, shake = fx == 2;
        const float zoom = 1.f + (pulse ? .10f * react * env + .08f * react * bassV : 0.f);
        float over = (flash ? .40f * react * std::max (env, .6f * hatV) : 0.f) + .10f * react * lvl;
        const float shx = shake ? (float) std::sin (now * 47.0) * 14.f * react * env : 0.f, shy = shake ? (float) std::cos (now * 53.0) * 14.f * react * env : 0.f;

        const float dt = (float) std::min (.25, std::max (0.0, now - lastTime)); lastTime = now;
        fxClock += dt;
        const bool step = newPicture || fxClock >= 1.f / 30.f;   // Effekte hoechstens 30-mal pro Sekunde
        const float scale = ImGui::GetIO().DisplayFramebufferScale.x;

        GLuint shown = 0; ImVec2 uv0 (0, 0), uv1 (1, 1);
        if (tourOn)
        {
            const bool kickHit = fx != 4 && react > .02f && env > prevKick + .25f; prevKick = env;
            const float k = fx == 4 ? 0.f : react;
            tour.advance (dt, live ? bpm / 60.0 : 0.0, k * bassV, k * env, kickHit, atmo);
            if (newPicture || (hasPicture && sat != usedSat)) { tour.setPicture (frame.px.data(), frame.w, frame.h, sat); usedSat = sat; }
            if (! hasPicture) tour.setPicture (nullptr, 0, 0, 1.f);

            const float cap = effectsOn() ? 960.f : 1920.f, s = std::min (scale, cap / aw);
            const int rw = std::max (2, (int) (aw * s)), rh = std::max (2, (int) (ah * s));
            vj::TourParams q;
            q.zoom = zoom; q.shakeX = shx / aw; q.shakeY = shy / ah; q.light = light; q.video = video; q.vidSize = vidSize; q.atmo = atmo; q.mist = fog; q.sat = sat;
            q.curves = curves; q.turn = turn; q.tilt = tilt; q.glow = k * env; q.kick = k * env; q.bass = k * bassV;
            const GLuint t = tour.render (rw, rh, q);
            over = fx == 4 ? 0.f : over;
            over = std::max (over, tour.flashAmount() * (1.f - .8f * atmo));
            if (t != 0)
            {
                if (effectsOn())
                {
                    if (step) { tour.read (work.px); work.w = rw; work.h = rh; process(); }
                    shown = tex;
                }
                else { shown = t; uv0 = ImVec2 (0, 1); uv1 = ImVec2 (1, 0); echo = {}; fxLvl = false; }
            }
            else dl->AddText (ImVec2 (a.x + aw * .4f, a.y + ah * .5f), cInk, ("GPU: " + tour.error).c_str());
        }
        else if (hasPicture)
        {
            // Bild fuellt die Flaeche; Zoom und Wackeln ueber den Ausschnitt
            const float cover = std::max (aw / (float) kW, ah / (float) kH) * zoom;
            const float hu = .5f * aw / (kW * cover), hv = .5f * ah / (kH * cover);
            const float cu = .5f - shx / (kW * cover), cv = .5f - shy / (kH * cover);
            if (effectsOn())
            {
                if (step) { work = frame; process(); }
                shown = tex;
            }
            else
            {
                if (newPicture || texW != kW || showingFx) { uploadTex (tex, kW, kH, frame.px.data()); texW = kW; showingFx = false; }
                shown = tex; echo = {}; fxLvl = false;
            }
            uv0 = ImVec2 (cu - hu, cv - hv); uv1 = ImVec2 (cu + hu, cv + hv);
        }
        if (step) fxClock = 0.f;

        if (shown != 0) dl->AddImage ((ImTextureID) (intptr_t) shown, a, b, uv0, uv1);
        else if (! tourOn)
        {
            const char* msg = failed ? "Datei nicht lesbar (ist ffmpeg installiert?)" : "Press Q W E R T Z U I O P \xc3\x9c \xc2\xa8 or click a pad below to load an image or video";
            const ImVec2 ts = ImGui::CalcTextSize (msg);
            dl->AddText (ImVec2 (a.x + (aw - ts.x) * .5f, a.y + (ah - ts.y) * .5f), cDim, msg);
        }
        if (over > .01f && shown != 0) dl->AddRectFilled (a, b, IM_COL32 (255, 255, 255, (int) (255.f * std::min (.8f, over))));
        const float k = live ? std::min (1.f, react / .6f) : 0.f;   // ohne Ton kein Puls
        // Ueberblenden: Tour liegt unten (schon gezeichnet), Forest und Cloud werden darueber eingeblendet
        const float below = fade[0], f1 = fade[1] > 0.f ? fade[1] / (below + fade[1]) : 0.f;
        const float f2 = fade[2] > 0.f ? fade[2] / (below + fade[1] + fade[2]) : 0.f;
        if (f1 > 0.f)
        {
            const int from = dl->VtxBuffer.Size;
            forest.draw (dl, a, b, dt, k * au.bass, k * std::max (au.mid, au.bass * .5f), k * au.kick, k * au.hat);
            dim (dl, from, smooth (f1));
        }
        if (f2 > 0.f)
        {
            const int from = dl->VtxBuffer.Size;
            dl->AddRectFilled (a, b, IM_COL32 (10, 12, 18, 255));
            cloud.draw (dl, a, b, dt, k * au.bass, k * au.mid, k * au.high, k * au.kick, k * au.hat);
            dim (dl, from, smooth (f2));
        }
        const float f3 = fade[3] > 0.f ? fade[3] / (below + fade[1] + fade[2] + fade[3]) : 0.f;
        if (f3 > 0.f)
        {
            const int from = dl->VtxBuffer.Size;
            surface.draw (dl, a, b, dt, k * au.bass, k * au.mid, k * au.high, k * au.kick);
            dim (dl, from, smooth (f3));
        }
        drawCredit (dl, b);
        vj::videoRec().capture (dl, a, b);
    }

    // ---- Szenen: 0 = Tour, 1 = Forest, 2 = Cloud, -1 = noch keine (nur der Clip) ----
    void selectScene (int n)
    {
        if (n == scene) return;
        if (n == 0 && fade[0] <= 0.f) { usedSat = -1.f; echo = {}; }
        scene = n;
    }
    void switchScene (int n, bool on) { if (on) selectScene (n); else if (scene == n) selectScene (-1); }
    void updateScenes()
    {
        const float step = std::min (.05f, ImGui::GetIO().DeltaTime) / kBlendSeconds;
        for (int i = 0; i < 4; ++i) fade[i] = std::clamp (fade[i] + (scene == i ? step : -step), 0.f, 1.f);
        tourOn = scene == 0 || fade[0] > 0.f;   // laeuft weiter, bis sie ganz ausgeblendet ist
        forestOn = scene == 1;
        cloudOn = scene == 2;
    }
    static float smooth (float t) { return t * t * (3.f - 2.f * t); }
    static void dim (ImDrawList* dl, int from, float f)   // alles seit "from" durchsichtiger machen
    {
        if (f >= 1.f) return;
        for (int i = from; i < dl->VtxBuffer.Size; ++i)
        {
            ImU32& c = dl->VtxBuffer[i].col;
            const ImU32 al = (ImU32) ((float) (c >> IM_COL32_A_SHIFT & 0xff) * f);
            c = (c & ~IM_COL32_A_MASK) | (al << IM_COL32_A_SHIFT);
        }
    }
    // ---- Farben der Videos nach dem Ton: fuenf Werte ergeben eine 3x3-Farbmatrix ----
    void updateColour (float dt, bool live)
    {
        const float lo = live ? au.bass : 0.f, md = live ? au.mid : 0.f, hi = live ? au.high : 0.f, sum = lo + md + hi;
        const float ease = 1.f - std::exp (-dt * 8.f);
        const float rise = std::max (0.f, lo - prevBand[0]) + std::max (0.f, md - prevBand[1]) + std::max (0.f, hi - prevBand[2]);
        prevBand[0] = lo; prevBand[1] = md; prevBand[2] = hi;
        vFlux = std::max (std::min (1.f, rise * 1.5f), vFlux * std::exp (-dt * 6.f));
        vLoud += ((live ? sum / 3.f - .35f : 0.f) - vLoud) * ease;
        vCent += ((sum > .03f ? (.5f * md + hi) / sum - .5f : 0.f) - vCent) * ease;
        vRich += ((live ? std::clamp (harmRich, 0.f, 1.f) - .4f : 0.f) - vRich) * ease;
        const bool tone = live && harmF0 > 20.f;
        const float c = tone ? std::clamp (harmConf, 0.f, 1.f) : 0.f, ph = tone ? 6.2831853f * std::log2 (harmF0 / 261.63f) : 0.f;
        noteX += (c * std::cos (ph) - noteX) * ease * .5f; noteY += (c * std::sin (ph) - noteY) * ease * .5f;

        const float gain = std::max (0.f, 1.f + .8f * vLoud * vidLoud);
        const float con = 1.f + .7f * vFlux * vidFlux;
        const float temp = .7f * vCent * vidCent;
        const float ang = std::atan2 (noteY, noteX) * std::min (1.f, std::hypot (noteX, noteY)) * vidNote;
        const float satv = std::max (0.f, 1.f + 1.6f * vRich * vidRich);
        const float cs = std::cos (ang) * satv, sn = std::sin (ang) * satv;

        // RGB -> YIQ, Farbton drehen und Saettigung, zurueck nach RGB
        static const float to[3][3] = { { .299f, .587f, .114f }, { .596f, -.274f, -.322f }, { .211f, -.523f, .312f } };
        static const float back[3][3] = { { 1.f, .956f, .621f }, { 1.f, -.272f, -.647f }, { 1.f, -1.106f, 1.703f } };
        float m[3][3];
        for (int k = 0; k < 3; ++k) { m[0][k] = to[0][k]; m[1][k] = cs * to[1][k] - sn * to[2][k]; m[2][k] = sn * to[1][k] + cs * to[2][k]; }
        const float tint[3] = { 1.f - temp, 1.f, 1.f + temp };
        float diff = 0.f;
        for (int r = 0; r < 3; ++r)
            for (int k = 0; k < 3; ++k)
            {
                const float v = (back[r][0] * m[0][k] + back[r][1] * m[1][k] + back[r][2] * m[2][k]) * tint[r] * gain * con;
                colM[r][k] = (int) std::lround (v * 256.f);
                diff += std::abs (v - (r == k ? 1.f : 0.f));
            }
        colOff = (int) std::lround (128.f * (1.f - con) * 256.f);
        colActive = diff > .02f || std::abs (colOff) > 256;
    }
    void applyColour (vj::Pic& p) const
    {
        for (size_t i = 0; i + 3 < p.px.size(); i += 4)
        {
            const int r = p.px[i], g = p.px[i + 1], b = p.px[i + 2];
            for (int c = 0; c < 3; ++c)
                p.px[i + (size_t) c] = (unsigned char) std::clamp ((colM[c][0] * r + colM[c][1] * g + colM[c][2] * b + colOff) >> 8, 0, 255);
        }
    }

    void process()   // work -> Effekte -> Textur (Reihenfolge wie VJ.h)
    {
        const double now = ImGui::GetTime();
        const bool useEcho = trail > .005f || feed > .005f;
        if (emis > .005f) vj::applyBloom (work, emis, fxBass);
        if (glitch > .005f) vj::applyGlitch (work, glitch, now, fxBass);
        vj::Pic* out = &work;
        if (dist > .005f || punch > .005f)
        {
            if (punch > .005f)
            {
                float lo = 0.f, hi = 1.f; vj::measureLevels (work, lo, hi);
                if (! fxLvl) { fxLo = lo; fxHi = hi; fxLvl = true; } else { fxLo += (lo - fxLo) * .12f; fxHi += (hi - fxHi) * .12f; }
            }
            else fxLvl = false;
            vj::applyLookFx (work, warped, dist, punch, fxLo, fxHi, now, fxBass);
            out = &warped;
        }
        if (colActive) applyColour (*out);
        if (useEcho) vj::applyEcho (*out, echo, trail, feed); else echo = {};
        uploadTex (tex, out->w, out->h, out->px.data()); texW = out->w; texH = out->h; showingFx = true;
    }

    void drawCredit (ImDrawList* dl, ImVec2 corner) const
    {
        if (! showCredits || active < 0 || slots[(size_t) active].credit.empty()) return;
        const char* t = slots[(size_t) active].credit.c_str();
        const ImVec2 s = ImGui::CalcTextSize (t), b (corner.x - 10, corner.y - 10), a (b.x - s.x - 12, b.y - s.y - 8);
        dl->AddRectFilled (a, b, IM_COL32 (0, 0, 0, 140), 4.f);
        dl->AddText (ImVec2 (a.x + 6, a.y + 4), IM_COL32 (255, 255, 255, 235), t);
    }

    // ---- Steuerzeile ----
    static bool toggle (const char* label, bool on, float w)
    {
        if (on) ImGui::PushStyleColor (ImGuiCol_Button, ImVec4 (.88f, .28f, .17f, 1.f));
        const bool hit = ImGui::Button (label, ImVec2 (w, 0));
        if (on) ImGui::PopStyleColor();
        return hit;
    }
    void drawToolbar (ImVec2 p, float w)
    {
        auto* dl = ImGui::GetWindowDrawList();
        dl->AddRectFilled (p, ImVec2 (p.x + w, p.y + kUiRow), cBg);
        const float y = p.y + (kUiRow - ImGui::GetFrameHeight()) * .5f;
        ImGui::SetCursorScreenPos (ImVec2 (p.x + 10, y));
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted ("Beat FX");
        ImGui::SameLine(); ImGui::SetNextItemWidth (130);
        ImGui::Combo ("##fx", &fx, "Pulse\0Flash\0Shake\0Pulse + Flash\0Off\0");
        ImGui::SameLine(); if (toggle ("Tour", scene == 0, 66)) { selectScene (0); }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip ("Camera walk through the rooms; the clip colours and covers the surfaces");
        ImGui::SameLine(); if (toggle ("Forest", scene == 1, 66)) { selectScene (1); }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip ("Living creatures under water");
        ImGui::SameLine(); if (toggle ("Cloud", scene == 2, 66)) { selectScene (2); }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip ("Particle cloud");
        if (VJ_HAS_SURFACE) ImGui::SameLine(); if (VJ_HAS_SURFACE && toggle ("Surface", scene == 3, 66)) { selectScene (3); }
        if (VJ_HAS_SURFACE && ImGui::IsItemHovered()) ImGui::SetTooltip ("One surface: low, mid and high stacked");
        if (scene == 0) { ImGui::SameLine(); if (toggle (tour.paused ? "Resume" : "Pause", tour.paused, 66)) tour.paused = ! tour.paused; }
        if (scene == 1) { ImGui::SameLine(); if (toggle ("Controls", forestUi, 74)) forestUi = ! forestUi; }
        char t[32]; std::snprintf (t, sizeof t, "%.1f BPM", lastBpm);
        dl->AddText (ImVec2 (p.x + w - ImGui::CalcTextSize (t).x - 12, y + ImGui::GetStyle().FramePadding.y), cLabel, t);
    }

    // ---- Regler-Feld ----
    // Flacher Fader wie in VJ.h; skewMid: Wert in der Mitte des Reglers (0 = linear)
    bool fader (const char* id, float& v, float lo, float hi, float def, float skewMid, ImVec2 p, ImVec2 size)
    {
        const float skew = skewMid > lo ? std::log (.5f) / std::log ((skewMid - lo) / (hi - lo)) : 1.f;
        ImGui::SetCursorScreenPos (p);
        ImGui::InvisibleButton (id, size);
        const float old = v;
        const bool active_ = ImGui::IsItemActive(), hot = active_ || ImGui::IsItemHovered();
        if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked (ImGuiMouseButton_Left)) { v = def; holdReset = ImGui::GetItemID(); }
        if (! active_ && holdReset == ImGui::GetItemID()) holdReset = 0;
        if (active_ && holdReset != ImGui::GetItemID())
            v = lo + (hi - lo) * std::pow (vj::clamp01 ((ImGui::GetIO().MousePos.x - p.x) / size.x), 1.f / skew);

        auto* dl = ImGui::GetWindowDrawList();
        const float th = std::min (size.y, 16.f), top = p.y + (size.y - th) * .5f, x0 = p.x, x1 = p.x + size.x;
        auto posOf = [&] (float val) { return x0 + size.x * std::pow (vj::clamp01 ((val - lo) / (hi - lo)), skew); };
        dl->AddRectFilled (ImVec2 (x0, top), ImVec2 (x1, top + th), IM_COL32 (29, 30, 33, 255), 2.5f);
        const float from = lo < 0.f ? posOf (0.f) : x0 + 1.f, px = std::clamp (posOf (v), x0 + 1.f, x1 - 1.f);
        if (std::abs (px - from) > .5f)
            dl->AddRectFilled (ImVec2 (std::min (from, px), top + 2), ImVec2 (std::max (from, px), top + th - 2), hot ? IM_COL32 (100, 104, 112, 255) : IM_COL32 (84, 88, 94, 255), 1.5f);
        dl->AddRectFilled (ImVec2 (px - 1, top + 1), ImVec2 (px + 1, top + th - 1), IM_COL32 (220, 221, 224, hot ? 255 : 215), 1.f);
        dl->AddRect (ImVec2 (x0, top), ImVec2 (x1, top + th), IM_COL32 (255, 255, 255, 18), 2.5f);
        return v != old;
    }

    void drawFaders (ImVec2 a, ImVec2 b)
    {
        struct F { const char* name; const char* desc; float* v; float lo, hi, def, mid; bool percent, tourOnly; };
        float onTour = tour.progress();
        const F all[] = {
            { "Video", "Share of the video on the surfaces of the room tour. Double-click = 100 %.", &video, 0, 1, 1, 0, true, true },
            { "Size", "Size of the video in the room tour. Double-click = 100 %.", &vidSize, .25f, 4, 1, 1, true, true },
            { "React", "How strongly the music moves the picture. 0 = no reaction.", &react, 0, 1, .6f, 0, false, false },
            { "On tour", "Position in the whole tour. Drag to wind forward or back.", &onTour, 0, 1, 0, 0, false, true },
            { "Left/Right", "Turns the camera up to 90 degrees. Double-click = straight ahead.", &turn, -1, 1, 0, 0, false, true },
            { "Up/Down", "Tilts the camera up to 45 degrees. Double-click = level.", &tilt, -1, 1, 0, 0, false, true },
            { "Abstract", "Soft colour fields, haze into the dark, calmer camera.", &atmo, 0, 1, 0, 0, false, true },
            { "Fog", "Light mist: everything fades into it with distance.", &fog, 0, 1, 0, 0, false, true },
            { "Saturation", "0 = grey, 1 = as the picture, 2 = intense.", &sat, 0, 2, 1, 0, false, true },
            { "Light", "Brightness of the light in the room tour. Double-click = 100 %.", &light, .3f, 2.5f, 1, 1, true, true },
            { "Distortion", "Bulge and waves that dance with the bass.", &dist, 0, 1, 0, 0, false, false },
            { "Glitch", "Torn strips and colour split.", &glitch, 0, 1, 0, 0, true, false },
            { "Trails", "Bright things leave a fading trace.", &trail, 0, 1, 0, 0, true, false },
            { "Feedback", "The last picture comes back slightly enlarged and turned.", &feed, 0, 1, 0, 0, true, false },
            { "Curves", "Bends the rooms into flowing shapes. 0 = straight.", &curves, 0, 1, 0, 0, true, true },
            { "Emission", "Bright parts bleed soft light into their surroundings.", &emis, 0, 1, 0, 0, false, false },
            { "Punch", "Auto contrast, soft S-curve and more colour.", &punch, 0, 1, 0, 0, false, false },
            { "Loudness", "Loud parts make the video brighter, quiet parts darker.", &vidLoud, 0, 2, 1, 1, true, false },
            { "Flux", "Sudden changes in the sound push the contrast.", &vidFlux, 0, 2, 1, 1, true, false },
            { "Centroid", "Dark sounds make the video warmer, bright sounds cooler.", &vidCent, 0, 2, 1, 1, true, false },
            { "Harmony", "The fundamental note turns the colours round the wheel (C = original).", &vidNote, 0, 2, 1, 1, true, false },
            { "Overtones", "Rich sounds add saturation, pure sounds take it away.", &vidRich, 0, 2, 1, 1, true, false },
            { "Loudness", "How much the overall loudness changes the size of the cloud.", &cloud.amtLoud, 0, 2, 1, 1, true, false },
            { "Flux", "How hard sudden changes in the sound push the particles.", &cloud.amtFlux, 0, 2, 1, 1, true, false },
            { "Centroid", "How much the brightness of the sound shifts the colours.", &cloud.amtCent, 0, 2, 1, 1, true, false },
            { "Harmony", "How much the fundamental note colours the room (C = red, then round the colour wheel).", &cloud.amtNote, 0, 2, 1, 1, true, false },
            { "Overtones", "Rich sounds make the paths jagged, pure sounds keep them smooth.", &cloud.amtRich, 0, 2, 1, 1, true, false },
            { "Ball", "Size of the invisible ball in the middle that pushes the particles out. 0 = off.", &cloud.amtBall, 0, 2, 1, 1, true, false },
            { "3D / Top", "Viewing angle of the surface. 0 % = from the side in 3D, 100 % = straight from above.", &surface.topView, 0, 1, 0, 0, true, false },
            { "Gate", "Sound below this level counts as silence. Raise it until the picture stands still without music.", &gate, 0, .8f, .25f, .25f, true, false },
            { "Camera", "Speed of the camera flight. 0 = stands still.", &cloud.camSpeed, 0, 3, 1, 1, true, false } };
        std::vector<const F*> rows; for (const auto& f : all)
        {
            const bool forCloud = f.v == &cloud.amtLoud || f.v == &cloud.amtFlux || f.v == &cloud.amtCent || f.v == &cloud.camSpeed || f.v == &cloud.amtNote || f.v == &cloud.amtRich || f.v == &cloud.amtBall;
            const bool forSurface = f.v == &surface.topView;
            if (f.v == &gate || (scene == 3 ? (forSurface || f.v == &react) : scene == 2 ? (forCloud || f.v == &react) : (! forCloud && ! forSurface && (scene == 0 || ! f.tourOnly)))) rows.push_back (&f);
        }

        const float pw = std::clamp ((b.x - a.x) / 3.f, 230.f, 360.f), x = a.x + 10, hdr = 24.f;
        const float y0 = a.y + std::min (70.f, std::max (10.f, (b.y - a.y) * .08f));
        const int n = (int) rows.size() + ((scene == 0) ? 2 : 0);
        const float rowH = std::clamp ((b.y - y0 - hdr - 12.f) / (float) n - 2.f, 14.f, 24.f), lw = 76.f, valW = 46.f;
        const float bottom = y0 + hdr + 2 + (float) n * (rowH + 2);

        auto* dl = ImGui::GetWindowDrawList();
        dl->AddRectFilled (ImVec2 (x, y0 - 6), ImVec2 (x + pw, bottom + 4), IM_COL32 (21, 22, 26, 200), 12.f);
        dl->AddRect (ImVec2 (x, y0 - 6), ImVec2 (x + pw, bottom + 4), IM_COL32 (255, 255, 255, 20), 12.f);
        dl->AddText (ImVec2 (x + 8, y0), cDim, "Controls");
        ImGui::SetCursorScreenPos (ImVec2 (x + pw - 28, y0 - 2));
        if (toggle ("i", showInfo, 20)) showInfo = ! showInfo;

        ImGui::PushStyleVar (ImGuiStyleVar_FramePadding, ImVec2 (4.f, std::max (0.f, (rowH - ImGui::GetFontSize()) * .5f)));
        float y = y0 + hdr + 2;
        auto label = [&] (const char* t) { dl->AddText (ImVec2 (x + 8, y + (rowH - ImGui::GetFontSize()) * .5f), cLabel, t); };
        if ((scene == 0))
        {
            label ("Direction");
            ImGui::SetCursorScreenPos (ImVec2 (x + 8 + lw, y)); ImGui::PushID ("dir");
            if (toggle ("Reverse", tour.reverse, pw - lw - 16)) tour.reverse = ! tour.reverse;
            ImGui::PopID(); y += rowH + 2;
            label ("Playback");
            ImGui::SetCursorScreenPos (ImVec2 (x + 8 + lw, y)); ImGui::PushID ("play");
            if (toggle ("Reverse", reverse, pw - lw - 16)) reverse = ! reverse;
            ImGui::PopID(); y += rowH + 2;
        }
        for (const F* f : rows)
        {
            label (f->name);
            const float fw = pw - lw - 16 - (f->percent ? valW : 0.f);
            if (fader (f->name, *f->v, f->lo, f->hi, f->def, f->mid, ImVec2 (x + 8 + lw, y), ImVec2 (fw, rowH)) && f->v == &onTour) tour.seek (onTour);
            if (f->percent) { char t[16]; std::snprintf (t, sizeof t, "%d %%", (int) std::lround (*f->v * 100.f)); dl->AddText (ImVec2 (x + pw - 8 - ImGui::CalcTextSize (t).x, y + (rowH - ImGui::GetFontSize()) * .5f), cLabel, t); }
            y += rowH + 2;
        }
        ImGui::PopStyleVar();

        if (showInfo)   // Beschreibungen neben dem Feld
        {
            const float ix = x + pw + 6, iw = std::min (420.f, b.x - ix - 8), wrap = iw - 20;
            if (wrap > 100)
            {
                float h = 10; for (const F* f : rows) h += ImGui::CalcTextSize (f->desc, nullptr, false, wrap).y + ImGui::GetFontSize() + 4;
                auto* fg = ImGui::GetForegroundDrawList();
                fg->PushClipRect (a, b);
                fg->AddRectFilled (ImVec2 (ix, y0 - 6), ImVec2 (ix + iw, y0 - 6 + h), IM_COL32 (21, 22, 26, 228), 6.f);
                float iy = y0;
                for (const F* f : rows)
                {
                    fg->AddText (ImVec2 (ix + 10, iy), cInk, f->name); iy += ImGui::GetFontSize();
                    fg->AddText (ImGui::GetFont(), ImGui::GetFontSize(), ImVec2 (ix + 10, iy), cLabel, f->desc, nullptr, wrap);
                    iy += ImGui::CalcTextSize (f->desc, nullptr, false, wrap).y + 4;
                }
                fg->PopClipRect();
            }
        }
    }

    // ---- Regler fuer die Wesen: links im Bild, gleiche Fader wie "Controls", wird nicht mit aufgenommen ----
    void drawForestControls (ImVec2 a, ImVec2 b)
    {
        if (! forestOn || ! forestUi) return;
        float wesen = (float) forest.count;
        struct F { const char* name; float* v; float lo, hi, def; };
        const F rows[] = {
            { "React", &react, 0, 1, .6f },                  { "Speed", &forest.speed, 0, 3, 1 },
            { "Dance", &forest.dance, 0, 2, 1 },             { "Size", &forest.size, .5f, 1.8f, 1 },
            { "Creatures", &wesen, 1, 14, 9 },               { "Variety", &forest.variety, 0, 1.5f, 1 },
            { "Camera", &forest.camera, 0, 2, 1 },           { "Approach", &forest.approach, 0, 3, 1 },
            { "Morph time", &forest.morphLen, .3f, 4, 1 },   { "Blur", &forest.blurAmt, 0, 2, 1 },
            { "Shadow", &forest.shadow, 0, 2, 1 },           { "Shimmer", &forest.shimmer, 0, 2, 1 },
            { "Refraction", &forest.refraction, 0, 2, 1 },   { "Light", &forest.light, 0, 3, 1 },
            { "Gore", &forest.gore, 0, 2, 1 },               { "Flesh", &forest.flesh, 0, 2, 1 },
            { "Blood sacs", &forest.sacs, 0, 2, 1 },         { "Ooze", &forest.ooze, 0, 2.5f, 1 },
            { "Eyes", &forest.eyeSize, .4f, 2, 1 },          { "Turn away", &forest.turning, 0, 2, 1 },
            { "Lurch", &forest.lurch, 0, 3, 1 },             { "Current", &forest.stream, 0, 3, 1 },
            { "Trailing", &forest.trail, 0, 2.5f, 1 } };

        const float pw = std::clamp ((b.x - a.x) / 3.f, 230.f, 320.f), hdr = 24.f, lw = 92.f, valW = 46.f;
        const float y0 = a.y + std::min (70.f, std::max (10.f, (b.y - a.y) * .08f));
        const int n = (int) (sizeof rows / sizeof rows[0]) + 1;   // + Knopfzeile
        const float rowH = std::clamp ((b.y - y0 - hdr - 12.f) / (float) n - 2.f, 14.f, 24.f);
        const float need = hdr + 10.f + (float) n * (rowH + 2), ph = std::min (need, b.y - y0);

        ImGui::SetCursorScreenPos (ImVec2 (a.x + 10.f, y0 - 6));
        ImGui::PushStyleColor (ImGuiCol_ChildBg, ImVec4 (0, 0, 0, 0));
        ImGui::PushStyleVar (ImGuiStyleVar_WindowPadding, ImVec2 (0, 0));
        if (ImGui::BeginChild ("forestUi", ImVec2 (pw, ph), false))
        {
            auto* dl = ImGui::GetWindowDrawList();
            const ImVec2 o = ImGui::GetCursorScreenPos();   // wandert beim Scrollen mit
            const float x = o.x;
            dl->AddRectFilled (o, ImVec2 (x + pw, o.y + need), IM_COL32 (21, 22, 26, 200), 12.f);
            dl->AddRect (o, ImVec2 (x + pw, o.y + need), IM_COL32 (255, 255, 255, 20), 12.f);
            dl->AddText (ImVec2 (x + 8, o.y + 6), cDim, "Creatures");

            ImGui::PushStyleVar (ImGuiStyleVar_FramePadding, ImVec2 (4.f, std::max (0.f, (rowH - ImGui::GetFontSize()) * .5f)));
            float y = o.y + hdr + 6;
            for (const F& f : rows)
            {
                const float ty = y + (rowH - ImGui::GetFontSize()) * .5f;
                dl->AddText (ImVec2 (x + 8, ty), cLabel, f.name);
                fader (f.name, *f.v, f.lo, f.hi, f.def, 0, ImVec2 (x + 8 + lw, y), ImVec2 (pw - lw - 16 - valW, rowH));
                char t[16];
                if (f.v == &wesen) std::snprintf (t, sizeof t, "%d", (int) std::lround (*f.v));
                else std::snprintf (t, sizeof t, "%d %%", (int) std::lround (*f.v * 100.f));
                dl->AddText (ImVec2 (x + pw - 8 - ImGui::CalcTextSize (t).x, ty), cLabel, t);
                y += rowH + 2;
            }
            const float bw = (pw - 16 - 8) / 3.f;
            ImGui::SetCursorScreenPos (ImVec2 (x + 8, y));
            if (ImGui::Button ("Morph", ImVec2 (bw, rowH))) forest.morphNow();
            ImGui::SameLine (0, 4); if (ImGui::Button ("Whirl", ImVec2 (bw, rowH))) forest.whirlNow();
            ImGui::SameLine (0, 4); if (ImGui::Button ("Reset", ImVec2 (bw, rowH))) forest.restart();
            ImGui::PopStyleVar();
        }
        ImGui::EndChild();
        ImGui::PopStyleVar();
        ImGui::PopStyleColor();
        forest.count = (int) std::lround (wesen);
    }

    // ---- Slots ----
    static std::string keyText (int i)
    {
        static const char* T[12] = { "Q", "W", "E", "R", "T", "Z", "U", "I", "O", "P", "\xc3\x9c", "\xc2\xa8" };
        return i < 12 ? T[i] : std::to_string (i + 1);
    }
    static void clipped (ImDrawList* dl, ImVec2 a, ImVec2 b, ImVec2 p, ImU32 c, const char* t) { dl->PushClipRect (a, b, true); dl->AddText (p, c, t); dl->PopClipRect(); }
    void drawPads (ImVec2 p, float w)
    {
        auto* dl = ImGui::GetWindowDrawList();
        dl->AddRectFilled (p, ImVec2 (p.x + w, p.y + kBar), cBg);
        const float bw = 22.f, ay = p.y + 6, ch = (kBar - 12) / 2;
        const float fs = ImGui::GetFontSize();
        // Ordner-Knopf links, rechts daneben die Video-Knoepfe in zwei Reihen ueber die ganze Breite
        ImGui::SetCursorScreenPos (ImVec2 (p.x + 10, p.y + (kBar - ImGui::GetFrameHeight()) * .5f));
        if (ImGui::Button ("...##folder", ImVec2 (bw, 0))) chooseFolder();
        if (ImGui::IsItemHovered()) ImGui::SetTooltip ("Open a folder: pick any file in it, all its clips are spread over the buttons");
        const int cols = (shown + 1) / 2;
        const float ax = p.x + 10 + bw + 6, cw = (w - 20 - bw - 6) / (float) cols;
        for (int i = 0; i < shown; ++i)
        {
            const Slot& s = slots[(size_t) i];
            const ImVec2 a (ax + (float) (i % cols) * cw + 2, ay + (float) (i / cols) * ch + 2), b (a.x + cw - 4, a.y + ch - 4);
            const bool on = i == active;
            ImGui::PushID (i);
            ImGui::SetCursorScreenPos (a);
            if (ImGui::InvisibleButton ("pad", ImVec2 (b.x - a.x, b.y - a.y))) { if (s.path.empty()) choose (i); else if (! on) trigger (i); }
            if (ImGui::IsItemClicked (ImGuiMouseButton_Right)) { menuSlot = i; openMenu = true; }
            if (ImGui::IsItemHovered() && ! s.path.empty()) ImGui::SetTooltip ("%s\n%s", fileName (s.path).c_str(), s.credit.empty() ? " - no credit (right-click > Credit...)" : s.credit.c_str());
            ImGui::PopID();

            dl->AddRectFilled (a, b, cPanel, 4.f);
            if (s.thumb != 0)
            {
                // Vorschaubild fuellt das Feld (mittiger Ausschnitt)
                const float pa = (b.x - a.x) / (b.y - a.y), ta = (float) s.tw / (float) s.th;
                const float hu = pa < ta ? .5f * pa / ta : .5f, hv = pa < ta ? .5f : .5f * ta / pa;
                dl->AddImageRounded ((ImTextureID) (intptr_t) s.thumb, a, b, ImVec2 (.5f - hu, .5f - hv), ImVec2 (.5f + hu, .5f + hv), IM_COL32 (255, 255, 255, on ? 255 : 166), 4.f);
            }
            dl->AddRect (a, b, on ? cCue : cEdge, 4.f, 0, on ? 2.f : 1.f);
            dl->AddText (ImVec2 (a.x + 4, a.y + 2), IM_COL32_WHITE, keyText (i).c_str());
            if (! s.credit.empty()) dl->AddText (ImVec2 (b.x - 11, a.y + 2), IM_COL32 (255, 255, 255, 215), "\xc2\xa9");
            if (! s.path.empty())
            {
                std::string n = fileName (s.path); n = n.substr (0, n.rfind ('.'));
                clipped (dl, a, ImVec2 (b.x - 3, b.y), ImVec2 (a.x + 3, b.y - fs - 1), IM_COL32 (255, 255, 255, 215), n.c_str());
            }
            else dl->AddText (ImVec2 ((a.x + b.x) * .5f - 3, (a.y + b.y - fs) * .5f), cDim, "+");
        }
    }

    void keys()
    {
        const Uint8* sdl = SDL_GetKeyboardState (nullptr);
        const bool ue = sdl[SDL_SCANCODE_LEFTBRACKET] != 0, um = sdl[SDL_SCANCODE_RIGHTBRACKET] != 0;   // Ue und ¨ auf der Schweizer Tastatur
        const auto& io = ImGui::GetIO();
        if (ImGui::IsWindowFocused (ImGuiFocusedFlags_ChildWindows) && ! io.WantTextInput && ! io.KeyCtrl && ! io.KeyAlt && ! io.KeySuper)
        {
            static const ImGuiKey k[10] = { ImGuiKey_Q, ImGuiKey_W, ImGuiKey_E, ImGuiKey_R, ImGuiKey_T,
                                            ImGuiKey_Z, ImGuiKey_U, ImGuiKey_I, ImGuiKey_O, ImGuiKey_P };
            auto hit = [this] (int i) { if (i != active) trigger (i); };
            for (int i = 0; i < 10; ++i) if (ImGui::IsKeyPressed (k[i], false)) hit (i);
            if (ue && ! wasUe) hit (10);
            if (um && ! wasUm) hit (11);
        }
        wasUe = ue; wasUm = um;
    }

    void popups()
    {
        if (openMenu) { openMenu = false; ImGui::OpenPopup ("vjSlot"); }
        bool edit = false;
        if (ImGui::BeginPopup ("vjSlot"))
        {
            const bool has = ! slots[(size_t) menuSlot].path.empty();
            if (ImGui::MenuItem ("Load...")) choose (menuSlot);
            if (ImGui::MenuItem ("Clear", nullptr, false, has)) { clearSlot (menuSlot); save(); }
            if (ImGui::MenuItem ("Credit...", nullptr, false, has))
            {
                edit = true; creditBuf[0] = 0;
                std::strncat (creditBuf, slots[(size_t) menuSlot].credit.c_str(), sizeof creditBuf - 1);
            }
            ImGui::MenuItem ("Show credits", nullptr, &showCredits);
            ImGui::EndPopup();
        }
        if (edit) ImGui::OpenPopup ("Credit");
        if (ImGui::BeginPopupModal ("Credit", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
        {
            ImGui::TextUnformatted ("Title, author, license + link, changes (one line).");
            ImGui::SetNextItemWidth (460);
            const bool enter = ImGui::InputText ("##credit", creditBuf, sizeof creditBuf, ImGuiInputTextFlags_EnterReturnsTrue);
            if (ImGui::Button ("OK", ImVec2 (100, 0)) || enter)
            {
                auto& s = slots[(size_t) menuSlot];
                if (! s.path.empty()) { s.credit = trim (creditBuf); saveCredit (s.path, s.credit); }
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine();
            if (ImGui::Button ("Cancel", ImVec2 (100, 0)) || ImGui::IsKeyPressed (ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }
    }

    std::array<Slot, kSlots> slots;
    std::thread reader, thumbThread;
    std::mutex lock, thumbLock;
    std::vector<unsigned char> shared;
    std::deque<Thumb> jobs; std::vector<Thumb> thumbs; bool thumbBusy = false;
    std::atomic<bool> quit { false }, failed { false }, reverse { false }, thumbQuit { false };
    bool fresh = false, hasPicture = false, tourOn = false, cloudOn = false, forestOn = false, forestUi = true, showInfo = false, showCredits = true, started = false, openMenu = false, wasUe = false, wasUm = false;
    int shown = 50, active = -1, fx = 0, menuSlot = 0, texW = 0, texH = 0; bool showingFx = false;
    float react = .6f, video = 1.f, vidSize = 1.f, turn = 0.f, tilt = 0.f, atmo = 0.f, fog = 0.f, sat = 1.f, light = 1.f;
    float dist = 0.f, glitch = 0.f, trail = 0.f, feed = 0.f, curves = 0.f, emis = 0.f, punch = 0.f;
    float fxBass = 0.f, fxLo = 0.f, fxHi = 1.f, fxClock = 0.f, prevKick = 0.f, usedSat = -1.f; bool fxLvl = false;
    double lastTime = 0.0, lastBpm = 120.0, auTime = -10.0;
    Audio au; ImGuiID holdReset = 0;
    char creditBuf[512] {};
    vj::Pic frame, work, warped, echo;
    vj::Tour tour;
    float gate = .25f;
    float vidLoud = 1.f, vidFlux = 1.f, vidCent = 1.f, vidNote = 1.f, vidRich = 1.f;   // Staerke der Video-Regler
    float harmF0 = 0.f, harmRich = 0.f, harmConf = 0.f;
    float prevBand[3] = {}, vLoud = 0.f, vFlux = 0.f, vCent = 0.f, vRich = 0.f, noteX = 0.f, noteY = 0.f;
    int colM[3][3] = {}, colOff = 0; bool colActive = false;
    vj::Cloud cloud;
    vj::Surface surface;
    vj::Forest forest;
    int scene = -1; float fade[4] = {};
    GLuint tex = 0;
};
