#pragma once
// Code-Fenster: startet Strudel (strudel.cc) in einem eigenen Browserfenster.
// Ton: der Browser spielt in ein stummes Geraet "jmn_strudel", parec holt ihn von dort in den Master (braucht pulseaudio-utils).
// MIDI: Strudel schreibt per .midi('JMN VJ') in den virtuellen Port, der VJ liest ihn.
#include "Engine.h"
#include "Midi.h"
#include "XEmbed.h"
#include "imgui.h"
#include <cstdio>
#include <cstdlib>
#include <csignal>
#include <cstring>
#include <filesystem>
#include <spawn.h>
#include <string>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

extern char** environ;

struct CodePanel
{
    mp::MidiPort port; pid_t browser = -1; std::string status, module; bool capture = false;
    SDL_Window* window = nullptr; XEmbed embed; bool drawn = false;   // window setzt gui.cpp

    ~CodePanel() { if (! module.empty()) run ("pactl unload-module " + module + " 2>/dev/null"); }
    void init() { port.open(); }
    void endFrame() { if (! drawn) embed.hide(); drawn = false; }   // Tab gewechselt: Browser ausblenden
    void shutdown()   // vor SDL_DestroyWindow: sonst reisst das Programmfenster den Browser mit
    {
        embed.reset();
        if (browser > 0) { kill (browser, SIGTERM); waitpid (browser, nullptr, 0); browser = -1; }
    }

    void draw (mp::Engine& eng, ImVec2 pos, float height, float width = 470)
    {
        if (browser > 0 && waitpid (browser, nullptr, WNOHANG) == browser) { browser = -1; embed.reset(); status = "Browser geschlossen"; eng.strudel.stop(); }
        ImGui::SetCursorScreenPos (pos);
        ImGui::PushStyleColor (ImGuiCol_ChildBg, ImVec4 (.10f, .12f, .16f, .97f));
        ImGui::BeginChild ("code", { width, height }, ImGuiChildFlags_Borders);
        ImGui::TextUnformatted ("CODE (STRUDEL)");
        ImGui::Separator();
        ImGui::BeginDisabled (browser > 0);
        if (ImGui::Button ("Strudel oeffnen", { 160, 0 })) start (eng);
        ImGui::EndDisabled();
        if (browser > 0 && capture)
        {
            float v = eng.strudel.gain.load(); ImGui::SameLine(); ImGui::SetNextItemWidth (-1);
            if (ImGui::SliderFloat ("##vol", &v, 0, 1, "Volume %.2f")) eng.strudel.gain = v;
        }
        if (! status.empty()) ImGui::TextDisabled ("%s", status.c_str());
        const std::string last = mp::midiBus().lastText();
        ImGui::Text ("MIDI \"JMN VJ\": %s", ! port.isOpen() ? "Port nicht verfuegbar" : last.empty() ? "noch nichts empfangen" : last.c_str());
        if (ImGui::CollapsingHeader ("MIDI-Hilfe"))
        {
            ImGui::PushTextWrapPos (0);
            ImGui::TextDisabled ("CC 20 Abstract  21 Fog  22 Glitch  23 Distortion  24 Emission\nCC 25 Saturation  26 Light  27 Feedback  28 Trails  29 Curves\nCC 30 Left/Right  31 Up/Down  32 React  33 Video  34 Size  36 Punch\nCC 80 Tour  81 Reverse  82 Auto  83 Pause (>= 64 = an)\nNoten 36, 37, ... = Clip-Slot 1, 2, ...");
            static const char* example = "$: ccv(sine.slow(8).segment(32)).ccn(20).midi('JMN VJ')";
            ImGui::TextUnformatted (example);
            if (ImGui::Button ("Beispiel kopieren")) ImGui::SetClipboardText (example);
            ImGui::PopTextWrapPos();
        }
        if (browser > 0)   // der Rest des Feldes gehoert dem Browser
        {
            const ImVec2 p = ImGui::GetCursorScreenPos(), av = ImGui::GetContentRegionAvail();
            drawn = embed.update (window, browser, (int) p.x, (int) p.y, (int) av.x, (int) av.y);
            if (! drawn) ImGui::TextDisabled ("Warte auf das Strudel-Fenster ...");
        }
        ImGui::EndChild();
        ImGui::PopStyleColor();
    }

    void start (mp::Engine& eng)
    {
        namespace fs = std::filesystem;
        const char* h = std::getenv ("HOME"); const std::string home = h ? h : ".";
        std::string exe;
        for (const char* n : { "chromium", "chromium-browser", "google-chrome", "firefox" }) if (onPath (n)) { exe = n; break; }
        if (exe.empty()) { status = "Kein Firefox oder Chromium gefunden"; return; }
        capture = onPath ("pactl") && onPath ("parec") && makeSink();

        // eigenes Profil, damit sich das Fenster nicht mit einem schon offenen Browser vermischt.
        // Ein Snap-Browser darf keine versteckten Ordner im Home lesen, darum dann ~/snap/<name>/common
        std::error_code ec; const std::string snap = exe == "firefox" ? "firefox" : "chromium";
        const std::string profile = fs::exists ("/snap/" + snap, ec) ? home + "/snap/" + snap + "/common/jmn-strudel" : home + "/.jmn-strudel-" + snap;
        fs::create_directories (profile, ec);
        std::vector<std::string> cmd = { exe };
        if (exe == "firefox") cmd.insert (cmd.end(), { "--no-remote", "--profile", profile, "--new-window", "https://strudel.cc/" });
        else cmd.insert (cmd.end(), { "--user-data-dir=" + profile, "--app=https://strudel.cc/", "--ozone-platform=x11" });

        std::vector<std::string> env;
        for (char** e = environ; *e; ++e) if (std::strncmp (*e, "PULSE_SINK=", 11) != 0 && std::strncmp (*e, "MOZ_ENABLE_WAYLAND=", 19) != 0 && std::strncmp (*e, "GDK_BACKEND=", 12) != 0) env.push_back (*e);
        env.push_back ("MOZ_ENABLE_WAYLAND=0"); env.push_back ("GDK_BACKEND=x11");   // nur X11-Fenster lassen sich einhaengen
        if (capture) env.push_back ("PULSE_SINK=jmn_strudel");   // nur dieser Browser spielt in das stumme Geraet
        std::vector<char*> a, ev; for (auto& s : cmd) a.push_back (s.data()); a.push_back (nullptr); for (auto& s : env) ev.push_back (s.data()); ev.push_back (nullptr);
        if (posix_spawnp (&browser, a[0], nullptr, nullptr, a.data(), ev.data()) != 0) { browser = -1; status = "Browser laesst sich nicht starten"; return; }
        if (capture)
        {
            const std::string rate = std::to_string ((int) eng.sampleRate);
            eng.strudel.gain = 1.f;
            eng.strudel.startCommand ({ "parec", "-d", "jmn_strudel.monitor", "--raw", "--format=float32le", "--rate=" + rate, "--channels=2", "--latency-msec=30" },
                                      (size_t) (eng.sampleRate * .08), (size_t) (eng.sampleRate * .6));
            status = "Ton laeuft in den Master";
        }
        else status = "Ton geht direkt zu den Lautsprechern (fuer den Master: sudo apt install pulseaudio-utils)";
    }

private:
    static bool onPath (const char* name)
    {
        const char* p = std::getenv ("PATH"); std::string path = p ? p : "";
        for (size_t a = 0; a <= path.size(); )
        {
            size_t b = path.find (':', a); if (b == std::string::npos) b = path.size();
            if (access ((path.substr (a, b - a) + "/" + name).c_str(), X_OK) == 0) return true;
            a = b + 1;
        }
        return false;
    }
    static std::string run (const std::string& cmd)
    {
        std::string out; FILE* p = popen (cmd.c_str(), "r"); if (! p) return out;
        char buf[256]; while (std::fgets (buf, sizeof buf, p)) out += buf;
        pclose (p); return out;
    }
    bool makeSink()
    {
        if (run ("pactl list short sinks 2>/dev/null").find ("jmn_strudel") != std::string::npos) return true;
        std::string id = run ("pactl load-module module-null-sink sink_name=jmn_strudel 2>/dev/null");
        while (! id.empty() && (id.back() == '\n' || id.back() == ' ')) id.pop_back();
        if (id.empty() || id.find_first_not_of ("0123456789") != std::string::npos) return false;
        module = id; return true;
    }
};
