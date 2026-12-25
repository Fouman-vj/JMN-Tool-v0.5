#pragma once
// Live-Tonquelle: ein externes Programm liefert Stereo-Float, ein Ringpuffer reicht den Ton an den Audio-Thread weiter.
// Linux und macOS (POSIX).
#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <fcntl.h>
#include <spawn.h>
#include <string>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include <vector>

extern char** environ;

namespace mp
{
class PipeSource
{
public:
    enum State { kOff, kConnecting, kPlaying, kError };
    std::atomic<float> gain { .8f };

    ~PipeSource() { stop(); }

    // nur aus dem GUI-Thread aufrufen
    // Beliebiges Programm, das Stereo-Float auf die Standardausgabe schreibt. pre = Vorlauf in Floats,
    // maxLag > 0: bei mehr Rueckstand wird nach vorn gesprungen (damit die Verzoegerung klein bleibt)
    void startCommand (const std::vector<std::string>& cmd, size_t pre, size_t maxLag)
    {
        stop();
        int fd[2];
        if (pipe (fd) != 0) { state = kError; return; }
        fcntl (fd[0], F_SETFD, FD_CLOEXEC); fcntl (fd[1], F_SETFD, FD_CLOEXEC);
        std::vector<char*> args; for (const auto& a : cmd) args.push_back (const_cast<char*> (a.c_str())); args.push_back (nullptr);
        posix_spawn_file_actions_t fa; posix_spawn_file_actions_init (&fa);
        posix_spawn_file_actions_addopen (&fa, 0, "/dev/null", O_RDONLY, 0);
        posix_spawn_file_actions_adddup2 (&fa, fd[1], 1);
        const int err = posix_spawnp (&pid, args[0], &fa, nullptr, args.data(), environ);   // ohne Shell: Argumente werden nicht ausgewertet
        posix_spawn_file_actions_destroy (&fa);
        close (fd[1]);
        if (err != 0) { close (fd[0]); pid = -1; state = kError; return; }
        in = fd[0]; quit = false; flush = true; state = kConnecting; prebuffer = pre; lag = maxLag;
        reader = std::thread ([this] { read(); });
    }

    void stop()
    {
        quit = true;
        if (pid > 0) kill (pid, SIGKILL);   // beendet auch ein haengendes read()
        if (reader.joinable()) reader.join();
        if (pid > 0) { waitpid (pid, nullptr, 0); pid = -1; }
        if (in >= 0) { close (in); in = -1; }
        flush = true; state = kOff;
    }

    State status() const { return (State) state.load(); }

    // Audio-Thread
    void mixInto (float* l, float* r, int n) noexcept
    {
        size_t rd = rpos.load();
        const size_t wr = wpos.load();
        if (flush.exchange (false)) { rpos = wr; running = false; return; }
        size_t have = wr - rd;
        if (lag.load() > 0 && have > lag.load()) { rd = wr - prebuffer.load(); have = wr - rd; }
        if (! running) { if (have < prebuffer.load()) return; running = true; }
        const float g = gain.load();
        for (int i = 0; i < n; ++i)
        {
            if (wr - rd < 2) { running = false; break; }   // leer gelaufen: erst wieder Vorlauf sammeln
            l[i] += ring[rd++ % kSize] * g; r[i] += ring[rd++ % kSize] * g;
        }
        rpos = rd;
    }

private:
    static constexpr size_t kSize = 1 << 19;   // Floats, rund 5 s bei 48 kHz Stereo
    std::vector<float> ring = std::vector<float> (kSize);
    std::atomic<size_t> rpos { 0 }, wpos { 0 }, prebuffer { 96000 }, lag { 0 };
    std::atomic<bool> quit { true }, flush { false };
    std::atomic<int> state { kOff };
    bool running = false;
    pid_t pid = -1; int in = -1; std::thread reader;

    void read()
    {
        float buf[2048]; size_t bytes = 0; char* p = reinterpret_cast<char*> (buf);
        while (! quit)
        {
            if (kSize - (wpos.load() - rpos.load()) < 2048) { std::this_thread::sleep_for (std::chrono::milliseconds (10)); continue; }
            const ssize_t got = ::read (in, p + bytes, sizeof buf - bytes);
            if (got < 0 && errno == EINTR) continue;
            if (got <= 0) break;
            bytes += (size_t) got;
            const size_t frames = bytes / (2 * sizeof (float)), count = frames * 2;
            size_t w = wpos.load();
            for (size_t i = 0; i < count; ++i) ring[w++ % kSize] = buf[i];
            wpos = w;
            if (count > 0) state = kPlaying;
            const size_t used = count * sizeof (float);
            for (size_t i = used; i < bytes; ++i) p[i - used] = p[i];
            bytes -= used;
        }
        if (! quit) state = kError;   // Quelle zu Ende
    }
};
}
