#pragma once
// Haengt das Fenster eines anderen Prozesses in ein SDL-Fenster ein (nur X11 / XWayland).
// Xlib steht nur in XEmbed.cpp, weil dessen Makros (None, Bool, ...) sonst anderen Code stoeren.
#include <sys/types.h>
struct SDL_Window;

struct XEmbed
{
    ~XEmbed();
    bool update (SDL_Window* host, pid_t pid, int x, int y, int w, int h);   // pro Bild; true = eingehaengt
    void hide();
    void reset();   // Fremdfenster vergessen (Browser beendet)
private:
    void* dpy = nullptr; unsigned long child = 0; bool shown = false, down = false; int frame = 0;
};
