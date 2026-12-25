#define MINIAUDIO_IMPLEMENTATION
#include "Room.h"
#include "imgui.h"
#include "imgui_impl_sdl2.h"
#include "imgui_impl_opengl3.h"
#include <SDL.h>
#include <SDL_opengl.h>
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <deque>
#include <string>
#include <utility>
#include <vector>
#include "VjTab.h"
#include "SynthTab.h"
#include "VoiceTab.h"
#include "MixerTab.h"
#include "MidiIn.h"
#include "Controller.h"
#include "FileDialog.h"
#include "TrackRowImGui.h"
#include "UiFont.h"
#include "AudioPulse.h"
#include "Harmonics.h"
#include "CreditsInfo.h"
#include <cmath>
#include <atomic>
#include <chrono>
#if defined(__SSE2__)
 #include <xmmintrin.h>
#endif

static AudioPulse pulse;   // Ton-Analyse fuer VJ
static Harmonics harmonics;   // Grundton und Obertoene fuer VJ

static std::atomic<int> maxLoad { 0 }, maxFrames { 0 }, uiLoad { 0 };   // Diagnose: Rechenzeit in % der Pufferdauer

static void callback (ma_device* dev, void* out, const void*, ma_uint32 n)
{
   #if defined(__SSE2__)
    _mm_setcsr (_mm_getcsr() | 0x8040);   // winzige Restwerte als 0 rechnen (FTZ/DAZ): sonst bremsen ausklingende Filter stark
   #endif
    const auto t0 = std::chrono::steady_clock::now();
    static_cast<mp::Engine*> (dev->pUserData)->render (static_cast<float*> (out), (int) n);
    const double used = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
    const int load = (int) (100.0 * used * dev->sampleRate / n);
    if (load > maxLoad.load()) maxLoad = load;
    maxFrames = (int) n;
    if (load > uiLoad.load()) uiLoad = load;
    pulse.own.feed (static_cast<const float*> (out), (int) n);
    harmonics.feed (static_cast<const float*> (out), (int) n, dev->sampleRate);
}

// Ordner auf die Spuren verteilen: eine Datei pro Bild, damit das Fenster beim Laden nicht einfriert
static std::deque<std::pair<int, std::string>> folderQueue;   // Spur, Datei
static std::string folderInfo;
static bool folderReplace = false;   // auch belegte (nicht laufende) Spuren ueberschreiben

static bool isAudioFile (const std::filesystem::path& p)
{
    std::string e = p.extension().string();
    std::transform (e.begin(), e.end(), e.begin(), [] (unsigned char c) { return (char) std::tolower (c); });
    for (const char* x : { ".wav", ".mp3", ".flac" })
        if (e == x) return true;
    return false;
}

static void loadFolder (mp::Engine& eng, const std::filesystem::path& dir)
{
    namespace fs = std::filesystem;
    std::vector<std::string> files;
    std::error_code ec;
    for (fs::directory_iterator it (dir, ec), last; ! ec && it != last; it.increment (ec))
    {
        std::error_code fe;
        const auto name = it->path().filename().string();
        if (it->is_regular_file (fe) && name[0] != '.' && isAudioFile (it->path())) files.push_back (it->path().string());
    }
    std::sort (files.begin(), files.end());   // Reihenfolge nach Dateiname
    folderQueue.clear();
    size_t n = 0;
    for (int i = 0; i < mp::kTracks && n < files.size(); ++i)
    {
        const int k = eng.order[(size_t) i];   // von oben nach unten
        const auto& t = *eng.tracks[(size_t) k];
        if (! t.playing && (folderReplace || ! t.hasAudio())) folderQueue.emplace_back (k, files[n++]);
    }
    if (files.empty()) folderInfo = "No audio files in this folder";
    else folderInfo = std::to_string (n) + " of " + std::to_string (files.size()) + " files assigned";
}

static void stepFolderLoad (mp::Engine& eng)
{
    if (folderQueue.empty()) return;
    const auto [i, path] = folderQueue.front();
    folderQueue.pop_front();
    if (! eng.tracks[(size_t) i]->playing) eng.loadFile (i, path.c_str());   // inzwischen gestartet: nicht anfassen
}

static void drawTracks (mp::Engine& eng)
{
    static mp::ui::RowState states[mp::kTracks];
    static float winSec = 8.f;

    mp::ui::Actions act;
    act.chooseFile = [&eng] (mp::Track& t) { const auto p = mp::chooseAudioFile(); if (! p.empty()) eng.loadFile (t.index, p); };
    act.toggle     = [] (mp::Track& t) { if (t.playing) t.pause(); else t.start (t.effPos()); };
    int from = -1, onto = -1;   // erst nach der Schleife umsortieren
    act.move       = [&] (int a, int b) { from = a; onto = b; };

    act.redetect   = [] (mp::Track& t)
    {
        const auto d = t.getData(); if (! d) return;
        using namespace mp;
        const auto r = detectBpm (d->ch[0].data(), d->ch[1].data(), d->numSamples(), d->sr);
        if (r.ok) t.setOrigBpm (r.bpm);   // Tempo-Verhaeltnis bleibt erhalten
    };

    bool anySolo = false;
    for (int i = 0; i < mp::kTracks; ++i) anySolo = anySolo || eng.tracks[(size_t) i]->solo.load();

    ImGui::SetNextItemWidth (200);
    ImGui::SliderFloat ("Zoom", &winSec, 2.f, 30.f, "%.1f s", ImGuiSliderFlags_Logarithmic);

    ImGui::SameLine();
    if (ImGui::Button ("Load folder"))   // eine beliebige Datei waehlen: ihr ganzer Ordner wird verteilt
    {
        const auto p = mp::chooseAudioFile();
        if (! p.empty()) loadFolder (eng, std::filesystem::path (p).parent_path());
    }
    ImGui::SetItemTooltip ("Pick any file: all tracks in its folder are spread over the decks");
    ImGui::SameLine();
    ImGui::Checkbox ("Replace", &folderReplace);
    ImGui::SetItemTooltip ("Also overwrite loaded tracks that are not playing");
    if (! folderInfo.empty()) { ImGui::SameLine(); ImGui::TextUnformatted (folderInfo.c_str()); }

    ImGui::BeginChild ("rows");   // nur die Spuren scrollen, Tabs und Zoom bleiben stehen
    // beim Ziehen am oberen oder unteren Rand weiterscrollen
    if (const ImGuiPayload* p = ImGui::GetDragDropPayload(); p != nullptr && p->IsDataType (mp::ui::kTrackDrag))
    {
        const float y = ImGui::GetIO().MousePos.y, top = ImGui::GetWindowPos().y, bottom = top + ImGui::GetWindowHeight();
        const float step = 900.f * ImGui::GetIO().DeltaTime;
        if (y < top + 40) ImGui::SetScrollY (ImGui::GetScrollY() - step);
        else if (y > bottom - 40) ImGui::SetScrollY (ImGui::GetScrollY() + step);
    }
    for (int row = 0; row < mp::kTracks; ++row)
    {
        const int i = eng.order[(size_t) row];
        auto& t = *eng.tracks[(size_t) i];
        const ImU32 accent = ImColor::HSV (std::fmod (i * .137f, 1.f), .65f, .85f);
        // Unsichtbare Zeilen nicht zeichnen: spart bei 20 Spuren viel CPU
        auto& st = states[i];
        const ImVec2 size (ImGui::GetContentRegionAvail().x, mp::ui::kHeight);
        if (! ImGui::IsRectVisible (size) && ! st.wheelResume && ! st.seekDrag && ! st.wasPlaying)
        {
            st.meter.update (t.meterPeak.exchange (0.f));
            ImGui::Dummy (size);
            continue;
        }
        mp::ui::trackRow (t, st, act, accent, anySolo, winSec, eng.sampleRate, eng.fxHall[(size_t) i]);
    }
    ImGui::EndChild();

    if (from >= 0 && from != onto)
    {
        auto& o = eng.order;
        const auto a = std::find (o.begin(), o.end(), from), b = std::find (o.begin(), o.end(), onto);
        if (a < b) std::rotate (a, a + 1, b + 1);
        else       std::rotate (b, a, a + 1);
    }
}

// Aufnahme-Knopf, Format, Status, Ordner. Steht rechts neben den Tabs, also auf jeder Seite sichtbar.
static void drawRecord (mp::Engine& eng)
{
    namespace fs = std::filesystem;
    static int fmt = 1; static bool finished = false; static std::string problem;
    const int bits[] = { 16, 24, 32 };
    auto& rec = eng.rec;
    const bool on = rec.isRecording();

    const ImVec2 p = ImGui::GetCursorScreenPos();
    if (on) ImGui::PushStyleColor (ImGuiCol_Button, IM_COL32 (220, 50, 50, 255));
    const bool hit = ImGui::Button ("##rec", { 40, 0 });
    if (on) ImGui::PopStyleColor();
    ImGui::SetItemTooltip (on ? "Stop" : "Record");
    auto* dl = ImGui::GetWindowDrawList();
    const ImVec2 c (p.x + 20, p.y + ImGui::GetFrameHeight() * .5f);
    if (on) dl->AddRectFilled ({ c.x - 5, c.y - 5 }, { c.x + 5, c.y + 5 }, IM_COL32_WHITE);
    else    dl->AddCircleFilled (c, 6, IM_COL32 (240, 60, 60, 255));

    if (hit && on) { rec.stop(); finished = true; }
    else if (! on && ! finished && ! rec.path().empty()) { rec.stop(); finished = true; }   // Schreibfehler: Datei schliessen
    else if (hit)
    {
        const char* home = std::getenv ("HOME"); if (home == nullptr) home = std::getenv ("USERPROFILE");
        const fs::path dir = fs::path (home != nullptr ? home : ".") / "Documents" / "JMN-Tool";
        std::error_code ec; fs::create_directories (dir, ec);
        char name[64]; const std::time_t now = std::time (nullptr);
        std::strftime (name, sizeof name, "Recording-%Y-%m-%d_%H-%M-%S", std::localtime (&now));
        fs::path file = dir / (std::string (name) + ".wav");
        for (int k = 2; fs::exists (file, ec); ++k) file = dir / (std::string (name) + "-" + std::to_string (k) + ".wav");
        if (rec.start (file.string(), bits[fmt], eng.sampleRate)) { finished = false; problem.clear(); }
        else problem = "Recording not possible";
    }

    ImGui::SameLine(); ImGui::SetNextItemWidth (90);
    ImGui::BeginDisabled (rec.isRecording());
    ImGui::Combo ("##fmt", &fmt, "WAV16\0WAV24\0WAV32\0");
    ImGui::EndDisabled();
    ImGui::SameLine(); ImGui::BeginDisabled (rec.isRecording());
    ImGui::Checkbox ("MP4", &vj::videoRec().wanted);
    ImGui::EndDisabled();
    ImGui::SetItemTooltip ("Also save the VJ picture as a silent video");

    // Model:Cycles: Ton ueber USB in den Master
    bool live = eng.lineIn.isOpen();
    ImGui::SameLine();
    if (ImGui::Checkbox ("Cycles", &live)) { if (live) eng.lineIn.open ("Cycles", (int) eng.sampleRate); else eng.lineIn.close(); }
    if (eng.lineIn.isOpen())
    {
        float v = eng.lineIn.level.load();
        ImGui::SameLine(); ImGui::SetNextItemWidth (90);
        if (ImGui::SliderFloat ("##cycles", &v, 0.f, 1.5f, "")) eng.lineIn.level = v;
    }
    else if (! eng.lineIn.error().empty()) { ImGui::SameLine(); ImGui::TextUnformatted (eng.lineIn.error().c_str()); }

    if (! problem.empty()) { ImGui::SameLine(); ImGui::TextUnformatted (problem.c_str()); return; }
    if (rec.path().empty()) return;

    const float pk = rec.peak(); const bool over = pk >= 1.f;
    char db[24] = "-inf"; if (pk > 0) std::snprintf (db, sizeof db, "%.1f", 20 * std::log10 (pk));
    const int s = (int) rec.seconds();
    ImGui::SameLine();
    if (over || rec.hasError()) ImGui::PushStyleColor (ImGuiCol_Text, IM_COL32 (240, 80, 80, 255));
    ImGui::Text ("%s%d:%02d - peak %s dBFS%s%s%s", rec.isRecording() ? "REC " : "", s / 60, s % 60, db,
                 rec.hadOverflow() ? " - buffer overflow" : "",
                 over ? (rec.bits() == 32 ? " - over 0 dB" : " - CLIPPED") : "",
                 rec.hasError() ? " - WRITE ERROR" : rec.isRecording() ? "" : " - saved");
    if (over || rec.hasError()) ImGui::PopStyleColor();
    if (! rec.isRecording())
    {
        ImGui::SameLine();
        if (ImGui::Button ("Show in folder")) SDL_OpenURL (("file://" + fs::path (rec.path()).parent_path().string()).c_str());
    }
}

// Last rechts in der Tab-Zeile. Audio: hoechste Rechenzeit je Puffer (ab 100 % knackt es).
// CPU: Anteil der App an allen Kernen (ohne ffmpeg und Browser).
static void drawLoad (float y)
{
    static Uint32 last = 0; static std::clock_t cpuLast = 0; static int audio = 0, cpu = 0;
    const Uint32 now = SDL_GetTicks();
    if (now - last >= 1000)
    {
        const std::clock_t c = std::clock();
        if (last != 0) cpu = (int) (100.0 * (double) (c - cpuLast) / CLOCKS_PER_SEC / ((now - last) / 1000.0) / SDL_GetCPUCount());
        cpuLast = c; last = now; audio = uiLoad.exchange (0);
    }
    char t[48]; std::snprintf (t, sizeof t, "Audio %d %%   CPU %d %%", audio, cpu);
    const ImU32 col = audio >= 100 ? IM_COL32 (240, 80, 80, 255) : audio >= 70 ? IM_COL32 (240, 190, 70, 255) : IM_COL32 (110, 210, 140, 255);
    const ImVec2 size = ImGui::CalcTextSize (t);
    const ImVec2 p (ImGui::GetIO().DisplaySize.x - size.x - 14, y + ImGui::GetStyle().FramePadding.y);
    auto* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled ({ p.x - 6, p.y - 2 }, { p.x + size.x + 6, p.y + size.y + 2 }, IM_COL32 (16, 18, 24, 230), 4.f);
    dl->AddText (p, col, t);
}

// Ubuntu Sans Light ist eingebaut (UiFont.h): nichts zu installieren
static void loadFont()
{
    ImGui::GetIO().Fonts->AddFontFromMemoryCompressedTTF (uiFont_compressed_data, (int) uiFont_compressed_size, 15.f);
}

// Grau statt ImGui-Blau, Werte wie die Bedienelemente im Space
static void greyStyle()
{
    ImGuiStyle& s = ImGui::GetStyle();
    const ImVec4 base (.17f, .19f, .24f, 1), hover (.24f, .27f, .34f, 1), active (.30f, .34f, .43f, 1),
                 frame (.11f, .13f, .17f, 1), frameHover (.16f, .18f, .24f, 1), grab (.55f, .62f, .75f, 1);
    ImVec4* c = s.Colors;
    c[ImGuiCol_Button] = c[ImGuiCol_Header] = base;
    c[ImGuiCol_ButtonHovered] = c[ImGuiCol_HeaderHovered] = c[ImGuiCol_TabHovered] = hover;
    c[ImGuiCol_ButtonActive] = c[ImGuiCol_HeaderActive] = active;
    c[ImGuiCol_FrameBg] = frame; c[ImGuiCol_FrameBgHovered] = c[ImGuiCol_FrameBgActive] = frameHover;
    c[ImGuiCol_SliderGrab] = c[ImGuiCol_CheckMark] = grab; c[ImGuiCol_SliderGrabActive] = c[ImGuiCol_Text];
    c[ImGuiCol_Tab] = frame;
   #if IMGUI_VERSION_NUM >= 19090
    c[ImGuiCol_TabSelected] = active; c[ImGuiCol_TabSelectedOverline] = grab; c[ImGuiCol_TabDimmed] = frame; c[ImGuiCol_TabDimmedSelected] = base;
   #else
    c[ImGuiCol_TabActive] = active; c[ImGuiCol_TabUnfocused] = frame; c[ImGuiCol_TabUnfocusedActive] = base;
   #endif
    c[ImGuiCol_TextSelectedBg] = c[ImGuiCol_ResizeGrip] = active;
    s.FrameRounding = 4.f;
}

int main (int, char**)
{
    SDL_setenv ("SDL_VIDEODRIVER", "x11", 0);   // noetig, um Strudel einzuhaengen
    if (SDL_Init (SDL_INIT_VIDEO) != 0) { std::puts (SDL_GetError()); return 1; }
    SDL_Window* win = SDL_CreateWindow ("JMN Tool v0.5", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 1280, 800,
                                        SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE);
    SDL_GLContext gl = win ? SDL_GL_CreateContext (win) : nullptr;
    if (! gl) { std::puts (SDL_GetError()); return 1; }
    SDL_GL_SetSwapInterval (1);
    ImGui::CreateContext();
    loadFont();
    greyStyle();
    ImGui_ImplSDL2_InitForOpenGL (win, gl);
    ImGui_ImplOpenGL3_Init();

    mp::Engine eng (48000);
    ma_device_config cfg = ma_device_config_init (ma_device_type_playback);
    cfg.playback.format = ma_format_f32; cfg.playback.channels = 2; cfg.sampleRate = 48000;
    cfg.dataCallback = callback; cfg.pUserData = &eng;
    cfg.periodSizeInFrames = 2048; cfg.periods = 3;   // grosser Puffer faengt Lastspitzen ab (mehr Verzoegerung)
    ma_device dev;
    if (ma_device_init (nullptr, &cfg, &dev) != MA_SUCCESS || ma_device_start (&dev) != MA_SUCCESS) { std::puts ("Kein Audiogeraet"); return 1; }

    std::printf ("AUDIO: %s, %s, App %u Hz, Geraet %u Hz, Puffer %u x %u\n", ma_get_backend_name (dev.pContext->backend),
                 dev.playback.name, dev.sampleRate, dev.playback.internalSampleRate,
                 dev.playback.internalPeriodSizeInFrames, dev.playback.internalPeriods);
    std::fflush (stdout);

    pulse.start();
    SynthTab synth (eng.synth);
    MidiIn midiIn (eng.synth);
    Room room;
    VjTab vj;
    VoiceTab voice;
    MixerTab mixer;
    room.code.window = win;
    room.code.init();      // MIDI-Port "JMN VJ" schon beim Start anlegen
    bool vjOpen = false;   // VJ-Tab sichtbar: gezogene Dateien gehen in die Clip-Slots
    int tab = 0, wantTab = -1;   // offener Tab; per Tab-Taste gewuenschter Tab
    for (bool run = true; run;)
    {
        for (SDL_Event e; SDL_PollEvent (&e);)
        {
            // Tab-Taste = naechster Tab, Shift+Tab = voriger. ImGui bekommt sie nicht, sonst springt der Fokus durch die Felder
            if ((e.type == SDL_KEYDOWN || e.type == SDL_KEYUP) && e.key.keysym.sym == SDLK_TAB)
            {
                if (e.type == SDL_KEYDOWN && ! e.key.repeat && ! (e.key.keysym.mod & (KMOD_CTRL | KMOD_ALT)))
                    wantTab = (tab + ((e.key.keysym.mod & KMOD_SHIFT) ? 6 : 1)) % 7;
                continue;
            }
            ImGui_ImplSDL2_ProcessEvent (&e);
            if (e.type == SDL_QUIT) run = false;
            if (e.type == SDL_DROPFILE)   // gezogene Datei in die erste freie Spur bzw. den ersten freien Clip-Slot
            {
                std::error_code ec;
                if (vjOpen) vj.drop (e.drop.file);
                else if (std::filesystem::is_directory (e.drop.file, ec)) loadFolder (eng, e.drop.file);
                else for (int i = 0; i < mp::kTracks; ++i)
                    if (const int k = eng.order[(size_t) i]; ! eng.tracks[(size_t) k]->hasAudio()) { eng.loadFile (k, e.drop.file); break; }
                SDL_free (e.drop.file);
            }
        }
        static Uint32 lastReport = 0;
        if (SDL_GetTicks() - lastReport > 3000)
        {
            lastReport = SDL_GetTicks();
            const float peak = eng.masterPeak.exchange (0.f);
            std::printf ("AUDIO: Last max %d %%, Block %d, Spitze %.2f\n", maxLoad.exchange (0), maxFrames.load(), peak);
            std::fflush (stdout);
        }
        vj::videoRec().update (eng.rec.isRecording(), eng.rec.seconds(), eng.rec.path());
        mp::ctrl::process (eng);   // APC20, MPD218, Maschine
        stepFolderLoad (eng);
        ImGui_ImplOpenGL3_NewFrame(); ImGui_ImplSDL2_NewFrame(); ImGui::NewFrame();
        ImGui::SetNextWindowPos ({ 0, 0 });
        ImGui::SetNextWindowSize (ImGui::GetIO().DisplaySize);
        ImGui::Begin ("Spuren", nullptr, ImGuiWindowFlags_NoDecoration);
        const ImVec2 row = ImGui::GetCursorScreenPos();
        ImGui::BeginTabBar ("tabs");
        // Record in die Tab-Zeile setzen: rechts neben den letzten Tab
        const ImVec2 body = ImGui::GetCursorScreenPos();
        float tabsW = 0;
        for (const char* name : { "Tracks", "Space", "VJ", "Code", "Synth", "Voice", "Mixer" })
            tabsW += ImGui::CalcTextSize (name).x + 2 * ImGui::GetStyle().FramePadding.x + ImGui::GetStyle().ItemInnerSpacing.x;
        ImGui::SetCursorScreenPos ({ row.x + tabsW + 20, row.y });
        drawRecord (eng);
        ImGui::SetCursorScreenPos (body);
        auto tabItem = [&] (const char* name, int i)
        {
            const bool open = ImGui::BeginTabItem (name, nullptr, wantTab == i ? ImGuiTabItemFlags_SetSelected : 0);
            if (open) tab = i;
            return open;
        };
        if (tabItem ("Tracks", 0))
        {
            drawTracks (eng);
            ImGui::EndTabItem();
        }
        if (tabItem ("Space", 1)) { room.draw (eng); ImGui::EndTabItem(); }
        {
            float bass, mid, high, kick, hat;
            pulse.update (ImGui::GetIO().DeltaTime, bass, mid, high, kick, hat);
            vj.setAudio (bass, mid, high, kick, hat);
            const auto h = harmonics.analyse();
            vj.setHarmonics (h.f0, h.rich, h.conf);
        }
        vjOpen = tabItem ("VJ", 2);
        if (vjOpen) { vj.draw (eng); ImGui::EndTabItem(); }
        if (tabItem ("Code", 3))
        {
            const ImVec2 p = ImGui::GetCursorScreenPos(), a = ImGui::GetContentRegionAvail();
            room.code.draw (eng, p, a.y, a.x);
            ImGui::EndTabItem();
        }
        if (tabItem ("Synth", 4)) { synth.draw(); ImGui::EndTabItem(); }
        else synth.hidden();
        voice.update (eng);   // auch bei anderem Tab: fertige Stimme abspielen
        if (tabItem ("Voice", 5)) { voice.draw (eng); ImGui::EndTabItem(); }
        if (tabItem ("Mixer", 6)) { mixer.draw (eng); ImGui::EndTabItem(); }
        ImGui::EndTabBar();
        if (tab == 1 || tab == 2) drawLoad (row.y);   // Space und VJ
        if (tab == 2) drawCreditsInfo (row.y);
        wantTab = -1;
        ImGui::End();
        ImGui::Render();
        room.code.endFrame();
        glViewport (0, 0, (int) ImGui::GetIO().DisplaySize.x, (int) ImGui::GetIO().DisplaySize.y);
        glClear (GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData (ImGui::GetDrawData());
        SDL_GL_SwapWindow (win);
    }

    eng.rec.stop();
    vj::videoRec().update (false, eng.rec.seconds(), eng.rec.path());
    vj::videoRec().shutdown();
    vj.shutdown();
    room.code.shutdown();
    pulse.stop();
    ma_device_uninit (&dev);
    ImGui_ImplOpenGL3_Shutdown(); ImGui_ImplSDL2_Shutdown(); ImGui::DestroyContext();
    SDL_GL_DeleteContext (gl); SDL_DestroyWindow (win); SDL_Quit();
    return 0;
}
