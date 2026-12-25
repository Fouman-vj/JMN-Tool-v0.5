#pragma once
// Stumme MP4 des VJ-Bilds, gleich lang wie die WAV-Aufnahme: die Zahl der Bilder folgt den aufgenommenen Ton-Samples.
// Nach imgui.h und SDL_opengl.h einbinden. Braucht "ffmpeg".
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdio>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace vj
{
class VideoRec
{
public:
    static constexpr int kFps = 30;
    bool wanted = true;   // Haekchen "MP4"

    // jeden Frame: seconds = Laenge der WAV bisher
    void update (bool recording, double seconds, const std::string& wavPath)
    {
        if (recording && wanted && ! job)
        {
            job = std::make_shared<Job>();
            job->path = wavPath.substr (0, wavPath.find_last_of ('.')) + ".mp4";
        }
        if (! job) return;
        job->target = (long) std::llround (seconds * kFps);
        if (! recording) { job->done = true; job.reset(); }   // Rest schreibt der Thread fertig
    }

    // direkt nach dem VJ-Bild aufrufen: Regler, die danach gezeichnet werden, sind nicht im Video
    void capture (ImDrawList* dl, ImVec2 a, ImVec2 b)
    {
        if (! job) return;
        from = a; to = b;
        dl->AddCallback ([] (const ImDrawList*, const ImDrawCmd* c) { static_cast<VideoRec*> (c->UserCallbackData)->grab(); }, this);
    }

    // neues Bild (RGBA, unterste Zeile zuerst)
    void deliver (const std::vector<unsigned char>& px, int w, int h)
    {
        if (! job || w < 2 || h < 2) return;
        if (job->w == 0)
        {
            job->w = w; job->h = h; job->frame = px;
            writers.emplace_back (write, job);
            return;
        }
        const std::lock_guard<std::mutex> l (job->lock);
        if (w == job->w && h == job->h) { job->frame = px; return; }
        for (int y = 0; y < job->h; ++y)          // Fenstergroesse geaendert: auf die Startgroesse bringen
            for (int x = 0; x < job->w; ++x)
                std::copy_n (&px[(size_t) ((y * h / job->h) * w + x * w / job->w) * 4], 4, &job->frame[(size_t) (y * job->w + x) * 4]);
    }

    // beim Beenden: offene Videos fertig schreiben
    void shutdown()
    {
        if (job) { job->done = true; job.reset(); }
        for (auto& t : writers) if (t.joinable()) t.join();
        writers.clear();
    }

private:
    struct Job
    {
        std::string path; int w = 0, h = 0;
        std::mutex lock; std::vector<unsigned char> frame;
        std::atomic<long> target { 0 }; std::atomic<bool> done { false };
    };

    void grab()
    {
        const auto now = std::chrono::steady_clock::now();
        if (now - last < std::chrono::milliseconds (30)) return;
        last = now;
        const ImGuiIO& io = ImGui::GetIO();
        const float sx = io.DisplayFramebufferScale.x, sy = io.DisplayFramebufferScale.y;
        const int w = (int) ((to.x - from.x) * sx) & ~1, h = (int) ((to.y - from.y) * sy) & ~1;
        if (w < 2 || h < 2) return;
        buf.resize ((size_t) w * (size_t) h * 4);
        glReadPixels ((int) (from.x * sx), (int) ((io.DisplaySize.y - to.y) * sy), w, h, GL_RGBA, GL_UNSIGNED_BYTE, buf.data());
        deliver (buf, w, h);
    }

    static void write (std::shared_ptr<Job> j)
    {
       #ifndef _WIN32
        std::signal (SIGPIPE, SIG_IGN);
        const std::string low = "nice -n 10 ";   // der Ton hat Vorrang
       #else
        const std::string low;
       #endif
        const std::string cmd = low + "ffmpeg -nostdin -loglevel error -y -f rawvideo -pix_fmt rgba -s " + std::to_string (j->w) + "x" + std::to_string (j->h)
            + " -r " + std::to_string (kFps) + " -i - -vf vflip -an -c:v libx264 -preset veryfast -crf 23 -maxrate 6M -bufsize 12M -g 60 -pix_fmt yuv420p -movflags +faststart \"" + j->path + "\"";
       #ifdef _WIN32
        FILE* p = _popen (cmd.c_str(), "wb");
       #else
        FILE* p = popen (cmd.c_str(), "w");
       #endif
        if (p == nullptr) return;
        std::vector<unsigned char> f; long written = 0;
        for (;;)
        {
            const bool done = j->done.load();
            const long target = j->target.load();
            if (written < target)
            {
                { const std::lock_guard<std::mutex> l (j->lock); f = j->frame; }
                if (std::fwrite (f.data(), 1, f.size(), p) != f.size()) break;
                ++written;
            }
            else if (done) break;
            else std::this_thread::sleep_for (std::chrono::milliseconds (5));
        }
       #ifdef _WIN32
        _pclose (p);
       #else
        pclose (p);
       #endif
    }

    std::shared_ptr<Job> job; std::vector<std::thread> writers; std::vector<unsigned char> buf;
    ImVec2 from, to; std::chrono::steady_clock::time_point last {};
};
inline VideoRec& videoRec() { static VideoRec r; return r; }
}
