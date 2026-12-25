#include "XEmbed.h"
#include <SDL.h>
#include <SDL_syswm.h>
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <cstdio>
#include <string>

namespace
{
int ignoreErrors (Display*, XErrorEvent*) { return 0; }   // das Fremdfenster kann jederzeit verschwinden

bool descendsFrom (long p, long root)   // Snap- und Startskripte: das Fenster kann einem Kindprozess gehoeren
{
    for (int depth = 0; p > 1 && depth < 8; ++depth)
    {
        if (p == root) return true;
        std::FILE* f = std::fopen (("/proc/" + std::to_string (p) + "/stat").c_str(), "r"); if (! f) return false;
        char buf[512] = {}; const size_t n = std::fread (buf, 1, sizeof buf - 1, f); std::fclose (f);
        const std::string s (buf, n); const size_t k = s.rfind (')'); long parent = 0; char state;
        if (k == std::string::npos || std::sscanf (s.c_str() + k + 1, " %c %ld", &state, &parent) != 2) return false;
        p = parent;
    }
    return false;
}

Window find (Display* d, Window w, long pid)
{
    Atom type; int format; unsigned long n = 0, rest; unsigned char* data = nullptr; long owner = 0;
    if (XGetWindowProperty (d, w, XInternAtom (d, "_NET_WM_PID", False), 0, 1, False, XA_CARDINAL, &type, &format, &n, &rest, &data) == Success && data)
    { if (n == 1) owner = *reinterpret_cast<long*> (data); XFree (data); }
    XWindowAttributes a;
    if (owner && XGetWindowAttributes (d, w, &a) && a.map_state == IsViewable && a.width >= 200 && a.height >= 200 && descendsFrom (owner, pid)) return w;
    Window r, parent, *kids = nullptr; unsigned int count = 0; Window hit = 0;
    if (XQueryTree (d, w, &r, &parent, &kids, &count))
    {
        for (unsigned int i = 0; i < count && ! hit; ++i) hit = find (d, kids[i], pid);
        if (kids) XFree (kids);
    }
    return hit;
}
}

XEmbed::~XEmbed() { if (dpy) XCloseDisplay (static_cast<Display*> (dpy)); }
void XEmbed::reset() { child = 0; shown = false; }

void XEmbed::hide()
{
    if (! child || ! shown) return;
    auto* d = static_cast<Display*> (dpy); auto* old = XSetErrorHandler (ignoreErrors);
    XWithdrawWindow (d, child, DefaultScreen (d)); XSync (d, False); XSetErrorHandler (old); shown = false;
}

// Das Browserfenster bleibt beim Fenstermanager (darum geht die Tastatur), ist aber rahmenlos,
// gehoert zum Programmfenster (transient) und wird genau ueber das Feld gelegt.
bool XEmbed::update (SDL_Window* host, pid_t pid, int x, int y, int w, int h)
{
    SDL_SysWMinfo info; SDL_VERSION (&info.version);
    if (! host || ! SDL_GetWindowWMInfo (host, &info) || info.subsystem != SDL_SYSWM_X11 || w < 50 || h < 50) return false;
    if (SDL_GetWindowFlags (host) & SDL_WINDOW_MINIMIZED) { hide(); return child != 0; }
    if (! dpy && ! (dpy = XOpenDisplay (nullptr))) return false;
    auto* d = static_cast<Display*> (dpy); const Window parent = info.info.x11.window, root = DefaultRootWindow (d);
    auto* old = XSetErrorHandler (ignoreErrors);
    ++frame;

    if (! child && frame % 15 == 0)   // auf das Browserfenster warten
    {
        child = find (d, root, (long) pid);
        if (child) { XWithdrawWindow (d, child, DefaultScreen (d)); shown = false; frame = 0; }
    }
    else if (child && (shown || frame > 10))   // dem Fenstermanager Zeit zum Loslassen geben
    {
        XWindowAttributes a; int cx = 0, cy = 0, tx = 0, ty = 0; Window dummy;
        if (! XGetWindowAttributes (d, child, &a)) reset();
        else
        {
            XTranslateCoordinates (d, parent, root, x, y, &tx, &ty, &dummy);
            if (! shown)
            {
                XSetTransientForHint (d, child, parent);
                const long motif[5] = { 2, 0, 0, 0, 0 };   // ohne Rahmen und Titelleiste
                const Atom m = XInternAtom (d, "_MOTIF_WM_HINTS", False);
                XChangeProperty (d, child, m, m, 32, PropModeReplace, reinterpret_cast<const unsigned char*> (motif), 5);
                XSizeHints hints = {}; hints.flags = USPosition | PPosition; hints.x = tx; hints.y = ty;
                XSetWMNormalHints (d, child, &hints);
                XMoveResizeWindow (d, child, tx, ty, (unsigned) w, (unsigned) h);
                XMapRaised (d, child); shown = true;
            }
            else if (frame % 4 == 0)   // Programmfenster verschoben oder Groesse geaendert
            {
                XTranslateCoordinates (d, child, root, 0, 0, &cx, &cy, &dummy);
                if (cx != tx || cy != ty || a.width != w || a.height != h) XMoveResizeWindow (d, child, tx, ty, (unsigned) w, (unsigned) h);
            }
        }
    }
    XSync (d, False); XSetErrorHandler (old);
    return child != 0;
}
