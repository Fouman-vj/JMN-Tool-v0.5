#pragma once
// Rundgang aus VJ.h: Geometrie und Kamerafahrt wie dort, gezeichnet mit eigenem OpenGL-Shader (Filz-Look).
// Braucht SDL2 (nur fuer SDL_GL_GetProcAddress) und OpenGL 2.1 oder neuer.
#include <SDL.h>
#include <SDL_opengl.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <unordered_map>
#include <vector>

namespace vj
{
template <typename T> inline T jmin (T a, T b) { return b < a ? b : a; }
template <typename T> inline T jmax (T a, T b) { return a < b ? b : a; }
template <typename T> inline T jmax (T a, T b, T c) { return jmax (a, jmax (b, c)); }
template <typename T> inline T jlimit (T lo, T hi, T v) { return v < lo ? lo : hi < v ? hi : v; }
inline float hash01 (std::uint32_t x) { x ^= x >> 16; x *= 0x7feb352dU; x ^= x >> 15; x *= 0x846ca68bU; x ^= x >> 16; return (float) (x & 0xffffffu) / 16777216.f; }

// ---- OpenGL-Funktionen ueber SDL laden (eigene Namen, vertraegt sich mit GLEW/GLAD im Hauptprogramm) ----
struct Gl
{
#define VJ_GL(X) \
    X (PFNGLCREATESHADERPROC, CreateShader) X (PFNGLSHADERSOURCEPROC, ShaderSource) X (PFNGLCOMPILESHADERPROC, CompileShader) \
    X (PFNGLGETSHADERIVPROC, GetShaderiv) X (PFNGLGETSHADERINFOLOGPROC, GetShaderInfoLog) X (PFNGLDELETESHADERPROC, DeleteShader) \
    X (PFNGLCREATEPROGRAMPROC, CreateProgram) X (PFNGLATTACHSHADERPROC, AttachShader) X (PFNGLBINDATTRIBLOCATIONPROC, BindAttribLocation) \
    X (PFNGLLINKPROGRAMPROC, LinkProgram) X (PFNGLGETPROGRAMIVPROC, GetProgramiv) X (PFNGLDELETEPROGRAMPROC, DeleteProgram) X (PFNGLUSEPROGRAMPROC, UseProgram) \
    X (PFNGLGETUNIFORMLOCATIONPROC, GetUniformLocation) X (PFNGLUNIFORM1IPROC, Uniform1i) X (PFNGLUNIFORM1FPROC, Uniform1f) X (PFNGLUNIFORM2FPROC, Uniform2f) X (PFNGLUNIFORM3FPROC, Uniform3f) \
    X (PFNGLGENBUFFERSPROC, GenBuffers) X (PFNGLBINDBUFFERPROC, BindBuffer) X (PFNGLBUFFERDATAPROC, BufferData) X (PFNGLDELETEBUFFERSPROC, DeleteBuffers) \
    X (PFNGLENABLEVERTEXATTRIBARRAYPROC, EnableVertexAttribArray) X (PFNGLDISABLEVERTEXATTRIBARRAYPROC, DisableVertexAttribArray) X (PFNGLVERTEXATTRIBPOINTERPROC, VertexAttribPointer) \
    X (PFNGLGENFRAMEBUFFERSPROC, GenFramebuffers) X (PFNGLBINDFRAMEBUFFERPROC, BindFramebuffer) X (PFNGLFRAMEBUFFERTEXTURE2DPROC, FramebufferTexture2D) \
    X (PFNGLCHECKFRAMEBUFFERSTATUSPROC, CheckFramebufferStatus) X (PFNGLDELETEFRAMEBUFFERSPROC, DeleteFramebuffers) \
    X (PFNGLGENRENDERBUFFERSPROC, GenRenderbuffers) X (PFNGLBINDRENDERBUFFERPROC, BindRenderbuffer) X (PFNGLRENDERBUFFERSTORAGEPROC, RenderbufferStorage) \
    X (PFNGLFRAMEBUFFERRENDERBUFFERPROC, FramebufferRenderbuffer) X (PFNGLDELETERENDERBUFFERSPROC, DeleteRenderbuffers) X (PFNGLACTIVETEXTUREPROC, ActiveTexture) X (PFNGLGENERATEMIPMAPPROC, GenerateMipmap)
#define VJ_DECL(T, n) T n = nullptr;
    VJ_GL (VJ_DECL)
#undef VJ_DECL
    PFNGLGENVERTEXARRAYSPROC GenVertexArrays = nullptr; PFNGLBINDVERTEXARRAYPROC BindVertexArray = nullptr; PFNGLDELETEVERTEXARRAYSPROC DeleteVertexArrays = nullptr;
    bool load()
    {
        bool ok = true;
#define VJ_LOAD(T, n) n = (T) SDL_GL_GetProcAddress ("gl" #n); ok = ok && n != nullptr;
        VJ_GL (VJ_LOAD)
#undef VJ_LOAD
#undef VJ_GL
        GenVertexArrays = (PFNGLGENVERTEXARRAYSPROC) SDL_GL_GetProcAddress ("glGenVertexArrays");
        BindVertexArray = (PFNGLBINDVERTEXARRAYPROC) SDL_GL_GetProcAddress ("glBindVertexArray");
        DeleteVertexArrays = (PFNGLDELETEVERTEXARRAYSPROC) SDL_GL_GetProcAddress ("glDeleteVertexArrays");
        return ok;
    }
};

struct TourParams   // Regler und Musik fuer ein Bild
{
    float zoom = 1.f, shakeX = 0.f, shakeY = 0.f;   // Wackeln in Anteilen der Bildgroesse
    float light = 1.f, video = 1.f, vidSize = 1.f, atmo = 0.f, mist = 0.f, sat = 1.f, curves = 0.f, turn = 0.f, tilt = 0.f, glow = 0.f, kick = 0.f, bass = 0.f;
    // Audioanalyse 0..1, schon mit dem jeweiligen Fader verrechnet (centroid: .5 = neutral)
    float flux = 0.f, centroid = .5f, harmony = 0.f, overtones = 0.f;
    bool videoReact = true;   // false = Video reagiert nicht auf den Ton
};

class Tour
{
    struct V3
    {
        float x = 0.f, y = 0.f, z = 0.f;
        V3 operator+ (V3 o) const { return { x + o.x, y + o.y, z + o.z }; }
        V3 operator- (V3 o) const { return { x - o.x, y - o.y, z - o.z }; }
        V3 operator* (float k) const { return { x * k, y * k, z * k }; }
        float dot (V3 o) const { return x * o.x + y * o.y + z * o.z; }
        V3 cross (V3 o) const { return { y * o.z - z * o.y, z * o.x - x * o.z, x * o.y - y * o.x }; }
        V3 norm() const { const float l = std::sqrt (dot (*this)); return l > 1e-6f ? *this * (1.f / l) : V3(); }
    };
    struct Surf { int kind = 1; int room = 0; };   // kind: 0 Boden, 1 Wand, 2 Decke, 3 Laibung
    struct Cell { V3 p[4]; float u[4] {}, v[4] {}; bool e[4] {}; V3 mid; int s = 0; };

public:
    static constexpr int kCloudW = 24, kCloudH = 14, kVidW = 256, kVidH = 144;
    bool reverse = false, paused = false;
    std::string error;   // leer = alles gut

    Tour() { build(); }
    float progress() const { return time; }
    void seek (float p) { time = jlimit (0.f, 1.f, p); }

    void advance (double dt, double beatsPerSec, float bass, float kick, bool kickHit, float atmo)
    {
        const float fdt = (float) dt, bps = (float) beatsPerSec;
        if (kickHit) { waveR = 0.f; waveAmp = 1.f; }
        if (waveAmp > 0.f) { waveR += fdt * 16.f; waveAmp = jmax (0.f, 1.f - waveR / 36.f); }
        flash *= std::exp (-2.5f * fdt);
        revS += jlimit (-fdt * 1.2f, fdt * 1.2f, (reverse ? 1.f : 0.f) - revS);
        if (paused) return;
        const float surge = 1.f + .3f * bass + .5f * kick, sm = revS * revS * (3.f - 2.f * revS), dir = 1.f - 2.f * sm;
        time += dir * fdt * bps * surge * (1.f - .5f * atmo) / pathLength();   // 1 m pro Schlag
        if (time >= 1.f) { time = 0.f; flash = 1.f; }
        else if (time <= 0.f && dir < 0.f) { time = 1.f; flash = 1.f; }
    }
    float flashAmount() const { return flash; }

    // Frisches Videobild (RGBA, w x h): daraus die Farbwolken und die Videotextur
    void setPicture (const unsigned char* rgba, int w, int h, float sat)
    {
        havePic = rgba != nullptr && w > 1 && h > 1; if (! havePic) return;
        auto saturate = [sat] (float& r, float& g, float& b) { const float l = .2126f * r + .7152f * g + .0722f * b; r = jlimit (0.f, 1.f, l + (r - l) * sat); g = jlimit (0.f, 1.f, l + (g - l) * sat); b = jlimit (0.f, 1.f, l + (b - l) * sat); };
        float a[kCloudH][kCloudW][3] {}, b[kCloudH][kCloudW][3] {};
        for (int gy = 0; gy < kCloudH; ++gy) for (int gx = 0; gx < kCloudW; ++gx)
        {
            const int x0 = gx * w / kCloudW, x1 = jmin (w, jmax (x0 + 1, (gx + 1) * w / kCloudW)), y0 = gy * h / kCloudH, y1 = jmin (h, jmax (y0 + 1, (gy + 1) * h / kCloudH));
            float s[3] {}; int n = 0;
            for (int y = y0; y < y1; y += jmax (1, (y1 - y0) / 6)) for (int x = x0; x < x1; x += jmax (1, (x1 - x0) / 6)) { const auto* p = rgba + ((size_t) y * (size_t) w + (size_t) x) * 4; for (int c = 0; c < 3; ++c) s[c] += (float) p[c] / 255.f; ++n; }
            for (int c = 0; c < 3; ++c) a[gy][gx][c] = s[c] / (float) jmax (1, n);
        }
        for (int pass = 0; pass < 2; ++pass)
        {
            for (int y = 0; y < kCloudH; ++y) for (int x = 0; x < kCloudW; ++x) for (int c = 0; c < 3; ++c)
            {
                float sum = 0.f;
                for (int dy = -1; dy <= 1; ++dy) for (int dx = -1; dx <= 1; ++dx) sum += a[jlimit (0, kCloudH - 1, y + dy)][jlimit (0, kCloudW - 1, x + dx)][c];
                b[y][x][c] = sum / 9.f;
            }
            std::copy (&b[0][0][0], &b[0][0][0] + kCloudW * kCloudH * 3, &a[0][0][0]);
        }
        cloudPx.resize ((size_t) kCloudW * kCloudH * 3);
        for (int y = 0; y < kCloudH; ++y) for (int x = 0; x < kCloudW; ++x) { saturate (a[y][x][0], a[y][x][1], a[y][x][2]); for (int c = 0; c < 3; ++c) cloudPx[(size_t) ((y * kCloudW + x) * 3 + c)] = (unsigned char) (a[y][x][c] * 255.f + .5f); }
        vidPx.resize ((size_t) kVidW * kVidH * 3);
        for (int y = 0; y < kVidH; ++y) for (int x = 0; x < kVidW; ++x)
        {
            const auto* p = rgba + ((size_t) (y * h / kVidH) * (size_t) w + (size_t) (x * w / kVidW)) * 4;
            float r = p[0] / 255.f, g = p[1] / 255.f, bl = p[2] / 255.f; saturate (r, g, bl);
            auto* o = &vidPx[(size_t) ((y * kVidW + x) * 3)]; o[0] = (unsigned char) (r * 255.f); o[1] = (unsigned char) (g * 255.f); o[2] = (unsigned char) (bl * 255.f);
        }
        dirty = true;
    }

    // Zeichnet in eine eigene Textur (w x h) und gibt sie zurueck; 0 = Fehler (siehe error). Der GL-Zustand bleibt unveraendert.
    // Die Textur steht wie bei OpenGL ueblich auf dem Kopf (Zeile 0 = unten).
    GLuint render (int w, int h, const TourParams& q)
    {
        if (w < 2 || h < 2 || failed) return 0;
        Saved saved;
        if (! inited) { if (! gl.load()) { error = "OpenGL functions missing"; failed = true; return 0; } saved.capture (gl); if (! init()) { failed = true; saved.restore (gl); return 0; } }
        else saved.capture (gl);
        if (! resize (w, h)) { failed = true; saved.restore (gl); return 0; }

        // Kamera (wie VJ.h)
        flow = q.curves;
        const V3 p = pathAt (time);
        V3 cp { p.x, p.y + std::sin (time * pathLength() * 4.5f) * .02f - .05f * q.kick, p.z };
        const float ahead = 2.2f / pathLength(), t1 = jmin (time, 1.f - ahead);
        const V3 dd = pathAt (t1 + ahead) - pathAt (t1), farV = pathAt (jmin (1.f, t1 + 4.f * ahead)) - pathAt (t1);
        const float hx = dd.x + .25f * farV.x + .001f, hz = dd.z + .25f * farV.z, hl = std::sqrt (hx * hx + hz * hz);
        V3 fwd = V3 { hx, jlimit (-.7f * hl, .7f * hl, dd.y), hz }.norm();
        if (revS > 0.f)
        {
            const float sm = revS * revS * (3.f - 2.f * revS), el = std::asin (jlimit (-1.f, 1.f, fwd.y)) * (1.f - 2.f * sm), yw = std::atan2 (fwd.z, fwd.x) + 3.14159265f * sm;
            fwd = V3 { std::cos (el) * std::cos (yw), std::sin (el), std::cos (el) * std::sin (yw) };
        }
        if (q.turn != 0.f || q.tilt != 0.f)
        {
            const float yaw = std::atan2 (fwd.z, fwd.x) + q.turn * 1.5707963f, el = jlimit (-1.3f, 1.3f, std::asin (jlimit (-1.f, 1.f, fwd.y)) + q.tilt * .7853982f);
            fwd = V3 { std::cos (el) * std::cos (yaw), std::sin (el), std::cos (el) * std::sin (yaw) };
        }
        if (flow > 0.f) { const V3 e = bend (cp); fwd = (bend (cp + fwd * .5f) - e).norm(); cp = e; }
        const V3 eye = cp, right = fwd.cross (V3 { 0.f, 1.f, 0.f }).norm(), up = right.cross (fwd);
        const float focal = (float) h * .5f / std::tan (35.f * 3.14159265f / 180.f) * q.zoom * (1.f + 1.1f * q.atmo);
        lastRoom = cubeRoomAt (p, lastRoom);
        const int roomLo = revS > .001f ? -2 : -1, roomHi = revS < .999f ? 2 : 1;

        // Dreiecke der sichtbaren Raeume
        verts.clear(); verts.reserve (60000);
        const size_t nAll = cells.size();
        const float cornerSoft = 1.f;
        // Kantenrundung: Ecken, an denen mehrere Zellen (auch verschiedener Flaechen, z.B. Boden und Wand) zusammenstossen, bekommen die gemittelte Normale aller dort
        // beteiligten Flaechenrichtungen. Das Licht läuft dann ueber die Raumkanten weich weiter, statt an der Naht zu springen. cornerSoft: 0 = scharf, 1 = voll gemittelt.
        struct GC { size_t ci; V3 nn; };
        struct Acc { V3 n[8]; int c = 0; };
        std::vector<GC> gcs; gcs.reserve (nAll);
        std::unordered_map<std::uint64_t, Acc> acc;
        const float soft = jlimit (0.f, 1.f, cornerSoft);
        auto keyOf = [] (const V3& p) { auto h = [] (float v) { return (std::uint64_t) (std::int64_t) std::lround (v * 50.f) & 0x1FFFFFull; }; return h (p.x) | (h (p.y) << 21) | (h (p.z) << 42); };   // Weltposition auf 2 cm gerastert
        for (size_t ci = 0; ci < nAll; ++ci)
        {
            const Cell& c = cells[ci]; const Surf& sf = surfs[(size_t) c.s];
            if (sf.room < lastRoom + roomLo || sf.room > lastRoom + roomHi) continue;   // aktueller Raum, einer davor, zwei dahinter
            const V3 q[4] = { bend (c.p[0]), bend (c.p[1]), bend (c.p[2]), bend (c.p[3]) };
            V3 nn = (q[1] - q[0]).cross (q[3] - q[0]).norm(); if (nn.dot (nn) < .5f) nn = (q[2] - q[1]).cross (q[0] - q[1]).norm(); if (nn.dot (nn) < .5f) continue;
            if (nn.dot (eye - q[0]) < 0.f) nn = nn * -1.f;   // alle Normalen zum Auge hin: nur so lassen sich Flaechen verschiedener Lage mitteln
            gcs.push_back ({ ci, nn });
            if (soft > 0.f)
                for (int k = 0; k < 4; ++k)
                {
                    Acc& a = acc[keyOf (c.p[k])]; bool have = false;
                    for (int m = 0; m < a.c && ! have; ++m) have = a.n[m].dot (nn) > .999f;   // gleiche Richtung zaehlt nur einmal (sonst gewinnt die Flaeche mit mehr Zellen)
                    if (! have && a.c < 8) a.n[a.c++] = nn;
                }
        }
        const int N = flow > .01f ? (flow > .5f ? 4 : 3) : (soft > 0.f ? 2 : 1);   // Unterteilung je Zelle: die Normale wird ueber die Zelle weich verlaufen
        for (const GC& g0 : gcs)
        {
            const Cell& c = cells[g0.ci]; const Surf& sf = surfs[(size_t) c.s]; const V3 nn = g0.nn;
            auto emit = [&] (const V3& v, const V3& n) { verts.push_back (v.x); verts.push_back (v.y); verts.push_back (v.z); verts.push_back (n.x); verts.push_back (n.y); verts.push_back (n.z); verts.push_back ((float) sf.kind); };
            V3 cd[4];   // Abweichung der gemittelten Eckennormale von der Normalen dieser Zelle
            if (soft > 0.f)
                for (int k = 0; k < 4; ++k)
                {
                    const Acc& a = acc[keyOf (c.p[k])]; V3 sum; int cnt = 0;
                    for (int m = 0; m < a.c; ++m) if (a.n[m].dot (nn) > .05f) { sum = sum + a.n[m]; ++cnt; }   // nur Flaechen unter 90 Grad: gegenueberliegende (z.B. duenne Waende) nicht mitteln
                    if (cnt > 1) cd[k] = (sum.norm() - nn) * soft;
                }
            auto P = [&] (float s, float t) { return c.p[0] * ((1.f - s) * (1.f - t)) + c.p[1] * (s * (1.f - t)) + c.p[2] * (s * t) + c.p[3] * ((1.f - s) * t); };
            V3 gp[5][5], gn[5][5]; const float e = .02f;
            for (int j = 0; j <= N; ++j)
                for (int i = 0; i <= N; ++i)
                {
                    const float s = (float) i / (float) N, t = (float) j / (float) N;
                    gp[j][i] = bend (P (s, t));
                    V3 n = nn;
                    if (flow > .01f)   // Curves: glatte Normale aus der Biegung statt der Flaechennormale der Zelle
                    {
                        n = (bend (P (s + e, t)) - bend (P (s - e, t))).cross (bend (P (s, t + e)) - bend (P (s, t - e))).norm();
                        if (n.dot (n) < .5f) n = nn; else if (n.dot (nn) < 0.f) n = n * -1.f;
                    }
                    if (soft > 0.f) n = (n + cd[0] * ((1.f - s) * (1.f - t)) + cd[1] * (s * (1.f - t)) + cd[2] * (s * t) + cd[3] * ((1.f - s) * t)).norm();
                    gn[j][i] = n.dot (n) > .5f ? n : nn;
                }
            for (int j = 0; j < N; ++j)
                for (int i = 0; i < N; ++i)
                {
                    const int ii[6] = { i, i + 1, i + 1, i, i + 1, i }, jj[6] = { j, j, j + 1, j, j + 1, j + 1 };
                    for (int k = 0; k < 6; ++k) emit (gp[jj[k]][ii[k]], gn[jj[k]][ii[k]]);
                }
        }
        const float haze[3] = { .082f + (.788f - .082f) * q.mist, .086f + (.808f - .086f) * q.mist, .102f + (.839f - .102f) * q.mist };
        const bool abstractOn = q.atmo > .01f;   // Abstract: erst in sceneFbo zeichnen, danach weichzeichnen
        gl.BindFramebuffer (GL_FRAMEBUFFER, abstractOn ? sceneFbo : fbo);
        glViewport (0, 0, w, h);
        glDisable (GL_BLEND); glDisable (GL_CULL_FACE); glDisable (GL_SCISSOR_TEST); glEnable (GL_DEPTH_TEST); glDepthMask (GL_TRUE); glDepthFunc (GL_LESS);
        glClearColor (haze[0], haze[1], haze[2], 1.f); glClear (GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        gl.UseProgram (prog);
        gl.ActiveTexture (GL_TEXTURE0); glBindTexture (GL_TEXTURE_2D, cloudTex);
        if (dirty && havePic) upload (kCloudW, kCloudH, cloudPx);
        gl.ActiveTexture (GL_TEXTURE1); glBindTexture (GL_TEXTURE_2D, vidTex);
        if (dirty && havePic) { upload (kVidW, kVidH, vidPx); gl.GenerateMipmap (GL_TEXTURE_2D); }
        dirty = false;
        auto u1 = [this] (const char* n, float v) { gl.Uniform1f (gl.GetUniformLocation (prog, n), v); };
        auto u3 = [this] (const char* n, float a, float b, float c) { gl.Uniform3f (gl.GetUniformLocation (prog, n), a, b, c); };
        gl.Uniform1i (gl.GetUniformLocation (prog, "uCloud"), 0); gl.Uniform1i (gl.GetUniformLocation (prog, "uVid"), 1);
        u3 ("uEye", eye.x, eye.y, eye.z); u3 ("uRight", right.x, right.y, right.z); u3 ("uUp", up.x, up.y, up.z); u3 ("uFwd", fwd.x, fwd.y, fwd.z); u3 ("uHaze", haze[0], haze[1], haze[2]);
        gl.Uniform2f (gl.GetUniformLocation (prog, "uScale"), focal / ((float) w * .5f), focal / ((float) h * .5f));
        gl.Uniform2f (gl.GetUniformLocation (prog, "uShake"), 2.f * q.shakeX, -2.f * q.shakeY);
        u1 ("uLight", q.light); u1 ("uDrift", time * .6f); u1 ("uAtmo", q.atmo); u1 ("uMist", q.mist); u1 ("uGlow", q.glow * (1.f - .7f * q.atmo)); u1 ("uBass", q.bass);
        auto n01 = [&q] (float v) { return q.videoReact ? jlimit (0.f, 1.f, v) : 0.f; };
        u1 ("uZoomHit", n01 (q.kick)); u1 ("uBrightHit", n01 (q.bass)); u1 ("uFlux", n01 (q.flux));
        u1 ("uCentroid", q.videoReact ? n01 (q.centroid) : .5f); u1 ("uHarmony", n01 (q.harmony)); u1 ("uOver", n01 (q.overtones));
        u1 ("uWaveR", waveR); u1 ("uWaveAmp", waveAmp > .02f ? .5f * waveAmp * waveAmp * (1.f - .7f * q.atmo) : 0.f);
        u1 ("uHasPic", havePic ? 1.f : 0.f); u1 ("uVideo", havePic ? .75f * q.video : 0.f); u1 ("uVidScale", .2f / jlimit (.25f, 4.f, q.vidSize));
        if (vao != 0) gl.BindVertexArray (vao);
        gl.BindBuffer (GL_ARRAY_BUFFER, vbo);
        gl.BufferData (GL_ARRAY_BUFFER, (GLsizeiptr) (verts.size() * sizeof (float)), verts.data(), GL_STREAM_DRAW);
        const GLsizei stride = 7 * sizeof (float);
        for (GLuint i = 0; i < 3; ++i) gl.EnableVertexAttribArray (i);
        gl.VertexAttribPointer (0, 3, GL_FLOAT, GL_FALSE, stride, (const void*) 0);
        gl.VertexAttribPointer (1, 3, GL_FLOAT, GL_FALSE, stride, (const void*) (3 * sizeof (float)));
        gl.VertexAttribPointer (2, 1, GL_FLOAT, GL_FALSE, stride, (const void*) (6 * sizeof (float)));
        glDrawArrays (GL_TRIANGLES, 0, (GLsizei) (verts.size() / 7));
        for (GLuint i = 0; i < 3; ++i) gl.DisableVertexAttribArray (i);
        if (abstractOn)   // zweiter Durchgang: weiche Verschiebung + Weichzeichnen + dunkler Rand
        {
            gl.BindFramebuffer (GL_FRAMEBUFFER, fbo); glDisable (GL_DEPTH_TEST);
            gl.UseProgram (post);
            gl.ActiveTexture (GL_TEXTURE1); glBindTexture (GL_TEXTURE_2D, sceneDepth);
            gl.ActiveTexture (GL_TEXTURE0); glBindTexture (GL_TEXTURE_2D, sceneColour);
            gl.Uniform1i (gl.GetUniformLocation (post, "uCol"), 0); gl.Uniform1i (gl.GetUniformLocation (post, "uDep"), 1);
            gl.Uniform2f (gl.GetUniformLocation (post, "uPx"), 1.f / (float) w, 1.f / (float) h);
            gl.Uniform1f (gl.GetUniformLocation (post, "uAb"), jmin (1.f, q.atmo)); gl.Uniform1f (gl.GetUniformLocation (post, "uT"), time * .6f);
            gl.BindBuffer (GL_ARRAY_BUFFER, triVbo);
            gl.EnableVertexAttribArray (0); gl.VertexAttribPointer (0, 2, GL_FLOAT, GL_FALSE, 0, (const void*) 0);
            glDrawArrays (GL_TRIANGLES, 0, 3);
            gl.DisableVertexAttribArray (0);
        }
        saved.restore (gl);
        return colour;
    }

    // Das zuletzt gezeichnete Bild in den Speicher holen (RGBA, Zeile 0 = oben)
    void read (std::vector<unsigned char>& out)
    {
        out.resize ((size_t) fw * (size_t) fh * 4); if (fbo == 0) return;
        GLint old = 0, align = 4; glGetIntegerv (GL_FRAMEBUFFER_BINDING, &old); glGetIntegerv (GL_PACK_ALIGNMENT, &align);
        gl.BindFramebuffer (GL_FRAMEBUFFER, fbo); glPixelStorei (GL_PACK_ALIGNMENT, 1);
        std::vector<unsigned char> tmp (out.size());
        glReadPixels (0, 0, fw, fh, GL_RGBA, GL_UNSIGNED_BYTE, tmp.data());
        const size_t row = (size_t) fw * 4;
        for (int y = 0; y < fh; ++y) std::copy_n (tmp.data() + (size_t) (fh - 1 - y) * row, row, out.data() + (size_t) y * row);
        glPixelStorei (GL_PACK_ALIGNMENT, align); gl.BindFramebuffer (GL_FRAMEBUFFER, (GLuint) old);
    }

    // Vor dem Loeschen des GL-Kontexts aufrufen
    void release()
    {
        if (! inited) return;
        gl.DeleteProgram (prog); gl.DeleteBuffers (1, &vbo); if (vao != 0) gl.DeleteVertexArrays (1, &vao);
        gl.DeleteFramebuffers (1, &fbo); gl.DeleteRenderbuffers (1, &depth);
        glDeleteTextures (1, &colour); glDeleteTextures (1, &cloudTex); glDeleteTextures (1, &vidTex);
        gl.DeleteProgram (post); gl.DeleteBuffers (1, &triVbo); gl.DeleteFramebuffers (1, &sceneFbo); glDeleteTextures (1, &sceneColour); glDeleteTextures (1, &sceneDepth);
        post = triVbo = sceneFbo = sceneColour = sceneDepth = 0;
        prog = vbo = vao = fbo = depth = colour = cloudTex = vidTex = 0; fw = fh = 0; inited = false; failed = false; dirty = havePic;
    }

private:
    struct Saved
    {
        GLint fbo = 0, rb = 0, prog = 0, buf = 0, vao = 0, active = 0, tex0 = 0, tex1 = 0, vp[4] {}, align = 4, depthFunc = GL_LESS; GLfloat clear[4] {};
        GLboolean depth = 0, blend = 0, cull = 0, scissor = 0, mask = 0;
        void capture (const Gl& g)
        {
            glGetIntegerv (GL_FRAMEBUFFER_BINDING, &fbo); glGetIntegerv (GL_RENDERBUFFER_BINDING, &rb); glGetIntegerv (GL_CURRENT_PROGRAM, &prog); glGetIntegerv (GL_ARRAY_BUFFER_BINDING, &buf);
            if (g.BindVertexArray != nullptr) glGetIntegerv (GL_VERTEX_ARRAY_BINDING, &vao);
            glGetIntegerv (GL_ACTIVE_TEXTURE, &active); g.ActiveTexture (GL_TEXTURE0); glGetIntegerv (GL_TEXTURE_BINDING_2D, &tex0); g.ActiveTexture (GL_TEXTURE1); glGetIntegerv (GL_TEXTURE_BINDING_2D, &tex1); g.ActiveTexture ((GLenum) active);
            glGetIntegerv (GL_VIEWPORT, vp); glGetIntegerv (GL_UNPACK_ALIGNMENT, &align); glGetIntegerv (GL_DEPTH_FUNC, &depthFunc); glGetFloatv (GL_COLOR_CLEAR_VALUE, clear); glGetBooleanv (GL_DEPTH_WRITEMASK, &mask);
            depth = glIsEnabled (GL_DEPTH_TEST); blend = glIsEnabled (GL_BLEND); cull = glIsEnabled (GL_CULL_FACE); scissor = glIsEnabled (GL_SCISSOR_TEST);
        }
        void restore (const Gl& g) const
        {
            auto set = [] (GLenum cap, GLboolean on) { if (on) glEnable (cap); else glDisable (cap); };
            g.BindFramebuffer (GL_FRAMEBUFFER, (GLuint) fbo); g.BindRenderbuffer (GL_RENDERBUFFER, (GLuint) rb); g.UseProgram ((GLuint) prog);
            if (g.BindVertexArray != nullptr) g.BindVertexArray ((GLuint) vao);
            g.BindBuffer (GL_ARRAY_BUFFER, (GLuint) buf);
            g.ActiveTexture (GL_TEXTURE0); glBindTexture (GL_TEXTURE_2D, (GLuint) tex0); g.ActiveTexture (GL_TEXTURE1); glBindTexture (GL_TEXTURE_2D, (GLuint) tex1); g.ActiveTexture ((GLenum) active);
            glViewport (vp[0], vp[1], vp[2], vp[3]); glPixelStorei (GL_UNPACK_ALIGNMENT, align); glDepthFunc ((GLenum) depthFunc); glClearColor (clear[0], clear[1], clear[2], clear[3]); glDepthMask (mask);
            set (GL_DEPTH_TEST, depth); set (GL_BLEND, blend); set (GL_CULL_FACE, cull); set (GL_SCISSOR_TEST, scissor);
        }
    };

    static void upload (int w, int h, const std::vector<unsigned char>& px) { glPixelStorei (GL_UNPACK_ALIGNMENT, 1); glTexSubImage2D (GL_TEXTURE_2D, 0, 0, 0, w, h, GL_RGB, GL_UNSIGNED_BYTE, px.data()); }
    static GLuint makeTex (int w, int h, GLint internal, GLenum format, GLint wrap)
    {
        GLuint t = 0; glGenTextures (1, &t); glBindTexture (GL_TEXTURE_2D, t);
        glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR); glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, wrap); glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, wrap);
        std::vector<unsigned char> zero ((size_t) w * (size_t) h * 4, 0);
        glTexImage2D (GL_TEXTURE_2D, 0, internal, w, h, 0, format, GL_UNSIGNED_BYTE, zero.data());
        return t;
    }

    GLuint compile (GLenum type, const std::string& src)
    {
        const GLuint s = gl.CreateShader (type); const char* c = src.c_str(); gl.ShaderSource (s, 1, &c, nullptr); gl.CompileShader (s);
        GLint ok = 0; gl.GetShaderiv (s, GL_COMPILE_STATUS, &ok);
        if (! ok) { char log[600] {}; gl.GetShaderInfoLog (s, sizeof log - 1, nullptr, log); error = std::string ("shader: ") + log; gl.DeleteShader (s); return 0; }
        return s;
    }

    bool init()
    {
        // Neue Kontexte (auch Core-Profil): GLSL 1.50, sonst 1.20
        const char* ver = (const char*) glGetString (GL_SHADING_LANGUAGE_VERSION);
        int major = 1, minor = 20; if (ver != nullptr) std::sscanf (ver, "%d.%d", &major, &minor);
        const bool modern = gl.BindVertexArray != nullptr && (major > 1 || minor >= 50);
        const std::string vh = modern ? "#version 150\n#define attribute in\n#define varying out\n" : "#version 120\n";
        const std::string fh = modern ? "#version 150\n#define varying in\n#define texture2D texture\n#define vidLod(s, uv, l) textureLod (s, uv, l)\nout vec4 fragOut;\n#define gl_FragColor fragOut\n" : "#version 120\n#define vidLod(s, uv, l) texture2D (s, uv, l)\n";

        const char* vs = R"(
attribute vec3 aPos; attribute vec3 aNrm; attribute float aKind;
uniform vec3 uEye, uRight, uUp, uFwd; uniform vec2 uScale, uShake;
varying vec3 vPos; varying vec3 vNrm; varying float vKind;
void main()
{
    vec3 d = aPos - uEye; float z = dot (d, uFwd);
    const float n = 0.1, f = 400.0;
    gl_Position = vec4 (dot (d, uRight) * uScale.x + uShake.x * z, dot (d, uUp) * uScale.y + uShake.y * z, (z * (f + n) - 2.0 * f * n) / (f - n), z);
    vPos = aPos; vNrm = aNrm; vKind = aKind;
})";
        const char* fs = R"(
varying vec3 vPos; varying vec3 vNrm; varying float vKind;
uniform vec3 uEye, uHaze; uniform sampler2D uCloud, uVid;
uniform float uLight, uDrift, uAtmo, uMist, uGlow, uBass, uWaveR, uWaveAmp, uHasPic, uVideo, uVidScale;
uniform float uZoomHit, uBrightHit, uFlux, uCentroid, uHarmony, uOver;

float lattice (vec3 p) { p = fract (p * 0.3183099 + vec3 (0.1, 0.17, 0.23)); p *= 17.0; return fract (p.x * p.y * p.z * (p.x + p.y + p.z)); }
float vnoise (vec3 x)
{
    vec3 i = floor (x), f = fract (x); f = f * f * (3.0 - 2.0 * f);
    return mix (mix (mix (lattice (i), lattice (i + vec3 (1,0,0)), f.x), mix (lattice (i + vec3 (0,1,0)), lattice (i + vec3 (1,1,0)), f.x), f.y),
                mix (mix (lattice (i + vec3 (0,0,1)), lattice (i + vec3 (1,0,1)), f.x), mix (lattice (i + vec3 (0,1,1)), lattice (i + vec3 (1,1,1)), f.x), f.y), f.z);
}
void main()
{
    vec3 n = normalize (vNrm), pos = vPos, toP = pos - uEye; float dist = length (toP);
    if (dot (n, toP) > 0.0) n = -n;
    const vec3 L = vec3 (-0.4176, 0.7755, -0.4574);
    float ndv = clamp (abs (dot (n, toP)) / dist, 0.0, 1.0), wrap = clamp ((dot (n, L) + 0.55) / 1.55, 0.0, 1.0);
    // Abstract: Farben und Video werden mit langsamem Rauschen verzerrt und folgen nicht mehr den Flaechen
    float ab = clamp (uAtmo, 0.0, 1.0);
    vec3 wp = pos + ab * 3.0 * (vec3 (vnoise (pos * 0.35 + uDrift * 0.20), vnoise (pos * 0.35 + 7.3 - uDrift * 0.16), vnoise (pos * 0.35 + 13.1 + uDrift * 0.12)) - 0.5);
    vec3 rgb;
    if (uHasPic > 0.5)
    {
        vec3 A = texture2D (uCloud, vec2 (wp.x * 0.045 + wp.z * 0.030 + wp.y * 0.012 + uDrift, wp.y * 0.085 + wp.x * 0.018 - wp.z * 0.022)).rgb;
        vec3 B = texture2D (uCloud, vec2 (wp.z * 0.050 - wp.x * 0.020 + wp.y * 0.030 + 0.37, (wp.x + wp.z) * 0.030 + wp.y * 0.040 + 0.21)).rgb;
        rgb = A * 0.6 + B * 0.4;
        // Video auf die Flaechen projiziert, aus drei Richtungen weich gemischt
        vec3 w = pow (abs (n), vec3 (6.0)); w /= (w.x + w.y + w.z);
        vec2 k = vec2 (uVidScale, -uVidScale * 16.0 / 9.0);
        // Ton: Zoom (um die Kamera herum) und Wellen nur fuer das Video
        vec3 vp = uEye + (wp - uEye) / (1.0 + 0.6 * uZoomHit);
        vp += 0.8 * uFlux * sin (wp.yzx * 2.2 + uDrift * 25.0);
        vec3 vid = vidLod (uVid, vp.zy * k, 3.0 * ab).rgb * w.x + vidLod (uVid, vp.xz * k, 3.0 * ab).rgb * w.y + vidLod (uVid, vp.xy * k, 3.0 * ab).rgb * w.z;
        // Overtones: Konturen schaerfen (Differenz zu einer unscharfen Stufe)
        vec3 soft = vidLod (uVid, vp.zy * k, 4.0).rgb * w.x + vidLod (uVid, vp.xz * k, 4.0).rgb * w.y + vidLod (uVid, vp.xy * k, 4.0).rgb * w.z;
        vid += (vid - soft) * 1.5 * uOver * (1.0 - ab);
        vec3 tint = uCentroid < 0.5 ? mix (vec3 (1.25, 1.0, 0.75), vec3 (1.0), uCentroid * 2.0) : mix (vec3 (1.0), vec3 (0.75, 0.95, 1.3), uCentroid * 2.0 - 1.0);
        vid *= tint;   // Centroid: dunkler Klang warm, heller Klang kuehl
        vid = clamp (vid * (1.0 + 1.2 * uBrightHit), 0.0, 1.0);
        rgb = mix (rgb, vid, clamp (uVideo * (1.0 + 0.6 * uHarmony), 0.0, 1.0));
    }
    else
    {
        float s1 = sin (wp.x * 0.21 + wp.z * 0.13 + uDrift * 3.0), s2 = sin (wp.z * 0.17 - wp.y * 0.31 + wp.x * 0.07);
        rgb = vec3 (0.10 + 0.08 * s1, 0.36 + 0.16 * s2, 0.44 + 0.16 * s1);
    }
    float nz = (vnoise (pos * 42.0) - 0.5) * 0.6 + (vnoise (pos * 13.0) - 0.5) * 0.4;
    float grain = 1.0 + nz * 0.18 / (1.0 + dist * 0.12);
    float lamp = ndv / (1.0 + dist * dist * 0.035);
    float light = (0.30 + 0.70 * wrap * wrap + 0.65 * lamp) * uLight;
    light = mix (light, 1.25 * uLight, 0.9 * ab); grain = mix (grain, 1.0, 0.7 * ab);   // Abstract: alle Flaechen fast gleich hell, Ecken verschwinden
    float gz = 1.0 - ndv, rim = gz * gz * gz * (0.25 + 0.75 * wrap) * 0.6 * (1.0 - ab);
    vec3 o = clamp (rgb * light * grain + (rgb * 0.45 + 0.55) * rim, 0.0, 1.0);
    if (vKind < 0.5) o = mix (o, o * vec3 (1.25, 0.75, 0.6) + vec3 (0.12, 0.02, 0.0), clamp (uBass * 0.5, 0.0, 0.5));
    float q = (dist - uWaveR) / 2.6;
    o = mix (o, vec3 (1.0), clamp (uWaveAmp * exp (-q * q) + 0.12 * uGlow, 0.0, 0.8));
    float fogA = clamp (1.0 - exp (-max (0.0, dist * 0.3 - 1.5) * (0.06 + 0.16 * uAtmo)), 0.0, 0.92) * min (1.0, uAtmo * 1.6);
    float fogM = clamp (1.0 - exp (-max (0.0, dist - 1.0) * (0.05 + 0.35 * uMist)), 0.0, 0.95) * min (1.0, uMist * 2.0);
    o = mix (o, max (vec3 (0.082, 0.086, 0.102), rgb * 0.85 + 0.06), fogA);   // Dunst in der Farbe der Flaeche statt ins Dunkle
    o = mix (o, uHaze, fogM);
    gl_FragColor = vec4 (o, 1.0);
})";
        const GLuint v = compile (GL_VERTEX_SHADER, vh + vs), f = v != 0 ? compile (GL_FRAGMENT_SHADER, fh + fs) : 0;
        if (v == 0 || f == 0) { if (v != 0) gl.DeleteShader (v); return false; }
        prog = gl.CreateProgram(); gl.AttachShader (prog, v); gl.AttachShader (prog, f);
        gl.BindAttribLocation (prog, 0, "aPos"); gl.BindAttribLocation (prog, 1, "aNrm"); gl.BindAttribLocation (prog, 2, "aKind");
        gl.LinkProgram (prog); gl.DeleteShader (v); gl.DeleteShader (f);
        GLint ok = 0; gl.GetProgramiv (prog, GL_LINK_STATUS, &ok); if (! ok) { error = "shader link failed"; return false; }
        // Abstract-Nachbearbeitung (aus VJGpu.h)
        const char* pvs = R"(
attribute vec2 aPos; varying vec2 vUv;
void main() { vUv = aPos * 0.5 + 0.5; gl_Position = vec4 (aPos, 0.0, 1.0); })";
        const char* pfs = R"(
varying vec2 vUv;
uniform sampler2D uCol, uDep; uniform vec2 uPx; uniform float uAb, uT;
float lz (vec2 uv) { float d = texture2D (uDep, uv).r * 2.0 - 1.0; return log (80.0 / (400.1 - d * 399.9)); }
float h (vec2 p) { return fract (sin (dot (p, vec2 (127.1, 311.7))) * 43758.5453); }
float nz (vec2 p) { vec2 i = floor (p), f = fract (p); f = f * f * (3.0 - 2.0 * f); return mix (mix (h (i), h (i + vec2 (1.0, 0.0)), f.x), mix (h (i + vec2 (0.0, 1.0)), h (i + 1.0), f.x), f.y); }
void main()
{
    float H = 1.0 / uPx.y;
    vec2 q = vUv * vec2 (uPx.y / uPx.x, 1.0) * 7.0;
    vec2 uv = vUv + uAb * 0.025 * (vec2 (nz (q + uT * 0.3), nz (q + 9.1 - uT * 0.23)) - 0.5);   // weiche Verschiebung: gerade Linien wellen sich
    float z = lz (uv), e = 0.0;
    for (int i = 0; i < 12; ++i) { float a = float (i) * 0.5236; float r = H * (mod (float (i), 2.0) < 0.5 ? 0.015 : 0.035) * uAb; e = max (e, abs (lz (uv + vec2 (cos (a), sin (a)) * r * uPx) - z)); }
    float rad = H * uAb * (0.030 + 0.035 * clamp (e * 4.0, 0.0, 1.0));
    float turn = h (gl_FragCoord.xy) * 6.2832;
    vec3 c = vec3 (0.0);
    for (int i = 0; i < 64; ++i) { float a = turn + float (i) * 2.39996; float r = rad * sqrt ((float (i) + 0.5) / 64.0); c += texture2D (uCol, uv + vec2 (cos (a), sin (a)) * r * uPx).rgb; }
    c = min (c / 64.0 * (1.0 + 0.25 * uAb), 1.0);
    // dunkler Rand (Vignette wie in VJ.h): Mitte frei, Ecken 75 %
    float edge = clamp (length ((vUv - 0.5) / uPx) / length (0.5 / uPx), 0.0, 1.0);
    gl_FragColor = vec4 (mix (c, vec3 (0.082, 0.086, 0.102), 0.75 * uAb * edge), 1.0);
})";
        const GLuint pv = compile (GL_VERTEX_SHADER, vh + pvs), pf = pv != 0 ? compile (GL_FRAGMENT_SHADER, fh + pfs) : 0;
        if (pv == 0 || pf == 0) { if (pv != 0) gl.DeleteShader (pv); return false; }
        post = gl.CreateProgram(); gl.AttachShader (post, pv); gl.AttachShader (post, pf);
        gl.BindAttribLocation (post, 0, "aPos");
        gl.LinkProgram (post); gl.DeleteShader (pv); gl.DeleteShader (pf);
        gl.GetProgramiv (post, GL_LINK_STATUS, &ok); if (! ok) { error = "post shader link failed"; return false; }
        const float tri[6] = { -1.f, -1.f, 3.f, -1.f, -1.f, 3.f };
        gl.GenBuffers (1, &triVbo); gl.BindBuffer (GL_ARRAY_BUFFER, triVbo); gl.BufferData (GL_ARRAY_BUFFER, (GLsizeiptr) sizeof tri, tri, GL_STATIC_DRAW);
        gl.GenBuffers (1, &vbo); if (modern) gl.GenVertexArrays (1, &vao);
        gl.ActiveTexture (GL_TEXTURE0);
        cloudTex = makeTex (kCloudW, kCloudH, GL_RGB, GL_RGB, GL_MIRRORED_REPEAT);
        vidTex = makeTex (kVidW, kVidH, GL_RGB, GL_RGB, GL_MIRRORED_REPEAT);
        gl.GenerateMipmap (GL_TEXTURE_2D); glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        dirty = havePic; inited = true;
        return true;
    }

    bool resize (int w, int h)
    {
        if (w == fw && h == fh) return true;
        if (fbo != 0) { gl.DeleteFramebuffers (1, &fbo); gl.DeleteRenderbuffers (1, &depth); glDeleteTextures (1, &colour); gl.DeleteFramebuffers (1, &sceneFbo); glDeleteTextures (1, &sceneColour); glDeleteTextures (1, &sceneDepth); }
        gl.ActiveTexture (GL_TEXTURE0);
        colour = makeTex (w, h, GL_RGBA, GL_RGBA, GL_CLAMP_TO_EDGE);
        gl.GenRenderbuffers (1, &depth); gl.BindRenderbuffer (GL_RENDERBUFFER, depth); gl.RenderbufferStorage (GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, w, h);
        gl.GenFramebuffers (1, &fbo); gl.BindFramebuffer (GL_FRAMEBUFFER, fbo);
        gl.FramebufferTexture2D (GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, colour, 0);
        gl.FramebufferRenderbuffer (GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, depth);
        if (gl.CheckFramebufferStatus (GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) { error = "framebuffer incomplete"; return false; }
        sceneColour = makeTex (w, h, GL_RGBA, GL_RGBA, GL_CLAMP_TO_EDGE);
        glGenTextures (1, &sceneDepth); glBindTexture (GL_TEXTURE_2D, sceneDepth);
        glTexImage2D (GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, w, h, 0, GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
        glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST); glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        gl.GenFramebuffers (1, &sceneFbo); gl.BindFramebuffer (GL_FRAMEBUFFER, sceneFbo);
        gl.FramebufferTexture2D (GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, sceneColour, 0);
        gl.FramebufferTexture2D (GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, sceneDepth, 0);
        if (gl.CheckFramebufferStatus (GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) { error = "framebuffer incomplete"; return false; }
        fw = w; fh = h; return true;
    }

    // ---- Geometrie (aus VJ.h) ----

    // Weiches Verformungsfeld ("Curves")
    V3 bend (V3 q) const
    {
        if (flow <= 0.f) return q;
        return { q.x + flow * 1.15f * std::sin (q.z * .5f + q.y * .55f),
                 q.y + flow * .6f * std::sin (q.x * .42f + q.z * .33f),
                 q.z + flow * 1.15f * std::sin (q.x * .48f + q.y * .6f) };
    }
    static constexpr int kCubeRooms = 18;
    static constexpr float kCubeS = 7.f;   // Meter je Einheit: Wuerfelkante 10 -> 70 m (Platz fuer dicke Mauern)
    static const char* cubeCode (int r)   // Reihenfolge = Tour
    {
        static const char* T[kCubeRooms] = { "000", "001", "002", "012", "022", "122", "112", "102", "101", "111", "011", "010", "110", "100", "200", "201", "202", "212" };
        return T[r];
    }
    struct Half { V3 n; float d; };   // Raum: n . p <= d, n hat Laenge 1 und zeigt nach aussen
    static Half half (float x, float y, float z, float d) { const float l = std::sqrt (x * x + y * y + z * z); return { { x / l, y / l, z / l }, d / l }; }
    static std::vector<Half> cubeHalves (int r)   // Welt: x = x, y (Hoehe) = z, z = y der Ebenengleichungen
    {
        static const float N[3][3] = { { 9.f, 1.f, -4.f }, { 3.f, 5.f, 10.f }, { 3.f, 9.f, 2.f } }, D[3][2] = { { 23.f, 72.f }, { 118.f, 154.f }, { 61.f, 85.f } };
        const float E = 10.f * kCubeS;
        std::vector<Half> h { half (-1.f, 0.f, 0.f, 0.f), half (1.f, 0.f, 0.f, E), half (0.f, -1.f, 0.f, 0.f), half (0.f, 1.f, 0.f, E), half (0.f, 0.f, -1.f, 0.f), half (0.f, 0.f, 1.f, E) };
        for (int i = 0; i < 3; ++i)
        {
            const int c = cubeCode (r)[i] - '0';
            if (c > 0) h.push_back (half (-N[i][0], -N[i][1], -N[i][2], -D[i][c - 1] * kCubeS));
            if (c < 2) h.push_back (half (N[i][0], N[i][1], N[i][2], D[i][c] * kCubeS));
        }
        return h;
    }
    struct Face { Half h; std::vector<V3> p; V3 mid; };
    static std::vector<Face> cubeFaces (int r) { return facesOf (cubeHalves (r)); }
    static std::vector<Face> facesOf (const std::vector<Half>& H)
    {
        std::vector<V3> V;
        for (size_t a = 0; a < H.size(); ++a) for (size_t b = a + 1; b < H.size(); ++b) for (size_t c = b + 1; c < H.size(); ++c)
        {
            const V3 bc = H[b].n.cross (H[c].n); const float det = H[a].n.dot (bc); if (std::abs (det) < 1e-5f) continue;
            const V3 x = (bc * H[a].d + H[c].n.cross (H[a].n) * H[b].d + H[a].n.cross (H[b].n) * H[c].d) * (1.f / det);
            bool ok = true; for (const auto& h : H) ok = ok && h.n.dot (x) <= h.d + .002f;
            for (const auto& v : V) { const V3 e = v - x; ok = ok && e.dot (e) > .0001f; }
            if (ok) V.push_back (x);
        }
        std::vector<Face> out;
        for (const auto& h : H)
        {
            Face f; f.h = h; for (const auto& v : V) if (std::abs (h.n.dot (v) - h.d) < .004f) { f.p.push_back (v); f.mid = f.mid + v; }
            if (f.p.size() < 3) continue;
            f.mid = f.mid * (1.f / (float) f.p.size());
            const V3 u = (f.p[0] - f.mid).norm(), w = h.n.cross (u), m = f.mid;
            std::sort (f.p.begin(), f.p.end(), [&] (const V3& a, const V3& b) { return std::atan2 ((a - m).dot (w), (a - m).dot (u)) < std::atan2 ((b - m).dot (w), (b - m).dot (u)); });
            out.push_back (f);
        }
        return out;
    }
    static V3 cubeCentre (int r)
    {
        V3 s; float n = 0.f; for (const auto& f : cubeFaces (r)) for (const auto& v : f.p) { s = s + v; n += 1.f; }
        return s * (1.f / n);
    }
    static int cubeShared (const Face& f, int other)   // 1 = diese Wand grenzt an den Raum "other"
    {
        for (const auto& g : cubeFaces (other))
        {
            const V3 e = g.mid - f.mid;
            if (e.dot (e) < .01f && g.h.n.dot (f.h.n) < -.99f) return 1;
        }
        return 0;
    }
    static constexpr float kFillet = .3f;   // Rundung: Anteil am Innenradius des Raums (groesser = runder, hoechstens .4)
    static float cubeInradius (const std::vector<Half>& H, V3 c) { float r = 1e9f; for (const auto& h : H) r = std::min (r, h.d - h.n.dot (c)); return r; }
    // Raum nach Abzug der Mauern: jede Wandflaeche hat ihre eigene Dicke (0,12 .. 3,8 m je Seite, meist duenner, einzelne sehr dick), in kleinen Raeumen begrenzt
    static std::vector<Half> cubeInner (int r)
    {
        const auto F = cubeFaces (r); const float rin = cubeInradius (cubeHalves (r), cubeCentre (r));
        std::vector<Half> H;
        for (size_t k = 0; k < F.size(); ++k)
        {
            const float x = std::sin ((float) (r * 31 + (int) k * 7 + 1) * 12.9898f) * 43758.547f, rnd01 = x - std::floor (x);
            H.push_back ({ F[k].h.n, F[k].h.d - std::min (.12f + 3.7f * std::pow (rnd01, 1.7f), .36f * rin) });
        }
        return H;
    }
    static float cubeRim (const Face& f, V3 p)   // Abstand von p (in der Wandebene) zum naechsten Rand
    {
        float r = 1e9f;
        for (size_t k = 0; k < f.p.size(); ++k)
        {
            const V3 a = f.p[k], e = (f.p[(k + 1) % f.p.size()] - a).norm(), q = p - a, d = q - e * q.dot (e);
            r = std::min (r, std::sqrt (d.dot (d)));
        }
        return r;
    }
    struct Door { V3 mid, n; float radius = 0.f, ta = 0.f, tb = 0.f; };   // n zeigt von Raum r nach r + 1; ta, tb = Mauerdicke beidseits
    static Door cubeDoor (int r)
    {
        Door D; D.radius = .9f + 1.9f * hash01 ((std::uint32_t) r * 2654435761u + 17u);   // jedes Hauptloch anders gross
        for (const auto& f : cubeFaces (r)) if (cubeShared (f, r + 1)) { D.mid = f.mid; D.n = f.h.n; }
        for (int side = 0; side < 2; ++side)
            for (const auto& g : facesOf (cubeInner (r + side))) if (std::abs (g.h.n.dot (D.n)) > .99f && std::abs (std::abs (g.h.n.dot (D.mid)) - std::abs (g.h.d)) < 4.5f)
            {
                const float t = g.h.n.dot (D.mid) - g.h.d; if (t < 0.f) continue;
                (side == 0 ? D.ta : D.tb) = t; D.radius = std::min (D.radius, .8f * cubeRim (g, D.mid - g.h.n * t));
            }
        return D;
    }
    // Alle Loecher in der Wand zwischen Raum r und r + 1: das Hauptloch (Kameraweg) und bis zu 3 kleinere. Beide Raeume rechnen dieselben Werte.
    static std::vector<Door> cubeHoles (int r)
    {
        const Door D = cubeDoor (r); std::vector<Door> out { D };
        const std::vector<Half> in[2] = { cubeInner (r), cubeInner (r + 1) };
        const float margin[2] = { std::max (.5f, .5f * kFillet * cubeInradius (in[0], cubeCentre (r))), std::max (.5f, .5f * kFillet * cubeInradius (in[1], cubeCentre (r + 1))) };
        for (const auto& f : cubeFaces (r))
        {
            if (! cubeShared (f, r + 1)) continue;
            for (int i = 0; i < 60 && out.size() < 4; ++i)
            {
                const std::uint32_t seed = (std::uint32_t) (r * 1000 + i * 3 + 5);
                const V3 corner = f.p[(size_t) (hash01 (seed) * (float) f.p.size()) % f.p.size()];
                const V3 p = f.mid + (corner - f.mid) * (.2f + .65f * hash01 (seed + 1));
                const float rad = .4f + .9f * hash01 (seed + 2);
                bool ok = true;
                for (const auto& o : out) { const V3 e = p - o.mid; ok = ok && std::sqrt (e.dot (e)) > rad + o.radius + 1.2f; }
                for (int side = 0; side < 2 && ok; ++side)
                {
                    const Half* wall = nullptr; float t = 0.f;
                    for (const auto& h : in[side]) if (std::abs (h.n.dot (D.n)) > .99f) { const float d = h.n.dot (p) - h.d; if (d >= 0.f && d < 4.5f) { wall = &h; t = d; } }
                    if (wall == nullptr) { ok = false; break; }
                    const V3 q = p - wall->n * t;
                    for (const auto& h : in[side]) if (&h != wall && h.d - h.n.dot (q) < rad + margin[side]) ok = false;
                }
                if (ok) { Door E = D; E.mid = p; E.radius = rad; out.push_back (E); }
            }
        }
        return out;
    }
    static int cubeRoomAt (V3 p, int near)
    {
        auto in = [&] (int r) { for (const auto& h : cubeHalves (r)) if (h.n.dot (p) > h.d + .001f) return false; return true; };
        if (in (near)) return near;
        for (int r = 0; r < kCubeRooms; ++r) if (in (r)) return r;
        return near;
    }
    static std::vector<V3> cubeWaypoints()   // Raummitte -> durch die Mauer (gerade) -> naechste Raummitte
    {
        std::vector<V3> v { cubeCentre (0) };
        for (int r = 0; r + 1 < kCubeRooms; ++r)
        {
            const Door D = cubeDoor (r);
            v.push_back (D.mid - D.n * (D.ta + 1.2f)); v.push_back (D.mid - D.n * D.ta); v.push_back (D.mid); v.push_back (D.mid + D.n * D.tb); v.push_back (D.mid + D.n * (D.tb + 1.2f));
            v.push_back (cubeCentre (r + 1));
        }
        return v;
    }
    // Kamerapfad: zentripetaler Catmull-Rom-Spline durch die Wegpunkte (wie CatmullRomCurve3 im Web-Original)
    static V3 mix (V3 a, V3 b, float ta, float tb, float t) { const float k = (t - ta) / (tb - ta); return a * (1.f - k) + b * k; }
    static V3 centripetal (V3 p0, V3 p1, V3 p2, V3 p3, float u)
    {
        auto d = [] (V3 a, V3 b) { const V3 e = a - b; return jmax (1e-4f, std::pow (e.dot (e), .25f)); };
        const float t0 = 0.f, t1 = t0 + d (p0, p1), t2 = t1 + d (p1, p2), t3 = t2 + d (p2, p3), t = t1 + (t2 - t1) * u;
        const V3 a1 = mix (p0, p1, t0, t1, t), a2 = mix (p1, p2, t1, t2, t), a3 = mix (p2, p3, t2, t3, t);
        return mix (mix (a1, a2, t0, t2, t), mix (a2, a3, t1, t3, t), t1, t2, t);
    }
    static V3 rawPath (float t)
    {
        static const std::vector<V3> P = cubeWaypoints();
        const int n = (int) P.size(); t = jlimit (0.f, 1.f, t); const float f = t * (float) (n - 1); const int i = jmin (n - 2, (int) f);
        const V3 p1 = P[i], p2 = P[i + 1], p0 = i > 0 ? P[i - 1] : p1 * 2.f - p2, p3 = i + 2 < n ? P[i + 2] : p2 * 2.f - p1;
        return centripetal (p0, p1, p2, p3, f - (float) i);
    }
    static constexpr int kArcN = 6000;
    static const std::vector<float>& arcTable()   // Bogenlaenge entlang des Pfads: die Kamera faehrt ueberall gleich schnell
    {
        static const std::vector<float> L = []
        {
            std::vector<float> l ((size_t) kArcN + 1, 0.f); V3 prev = rawPath (0.f);
            for (int i = 1; i <= kArcN; ++i) { const V3 c = rawPath ((float) i / (float) kArcN), d = c - prev; l[(size_t) i] = l[(size_t) i - 1] + std::sqrt (d.dot (d)); prev = c; }
            return l;
        }();
        return L;
    }
    static float pathLength() { return arcTable().back(); }
    static V3 pathAt (float t)
    {
        const auto& L = arcTable(); t = jlimit (0.f, 1.f, t); const float target = t * L.back();
        const int i = jlimit (0, kArcN - 1, (int) (std::upper_bound (L.begin(), L.end(), target) - L.begin()) - 1);
        const float seg = L[(size_t) i + 1] - L[(size_t) i], f = seg > 1e-6f ? (target - L[(size_t) i]) / seg : 0.f;
        return rawPath (((float) i + f) / (float) kArcN);
    }
    void addCubeRoom (int r, const std::string& nm)
    {
        const V3 cc = cubeCentre (r); const auto H = cubeInner (r); const float k = kFillet * cubeInradius (H, cc);
        auto outside = [&] (V3 p) { float sum = 0.f; for (const auto& h : H) sum += std::exp (std::min (20.f, (h.n.dot (p) - h.d) / k)); return sum > 1.f; };
        auto round = [&] (V3 p) { const V3 d = p - cc; float lo = 0.f, hi = 1.f; for (int i = 0; i < 18; ++i) { const float m = (lo + hi) * .5f; (outside (cc + d * m) ? hi : lo) = m; } return cc + d * lo; };
        std::vector<Door> doors;
        for (int d = std::max (0, r - 1); d <= std::min (r, kCubeRooms - 2); ++d) for (const auto& D : cubeHoles (d)) doors.push_back (D);
        struct Hole { V3 c, shift; float radius; bool through; };
        auto len = [] (V3 v) { return std::sqrt (v.dot (v)); };
        auto quad = [&] (Cell& cell) { cell.mid = (cell.p[0] + cell.p[1] + cell.p[2] + cell.p[3]) * .25f; cells.push_back (cell); };
        const auto outer = cubeHalves (r);
        int face = 0;
        for (const auto& f : facesOf (H))
        {
            const V3 n = f.h.n, u = (f.p[0] - f.mid).norm(), w = n.cross (u);
            const int kind = n.y < -.6f ? 0 : n.y > .6f ? 2 : 1;
            std::vector<Hole> holes;
            for (const auto& D : doors) if (std::abs (n.dot (D.n)) > .99f) { const V3 q = D.mid - n * (n.dot (D.mid) - f.h.d); if (cubeRim (f, q) > D.radius && (D.mid - q).dot (n) > 0.f && (D.mid - q).dot (D.mid - q) < 20.25f) holes.push_back ({ q, D.mid - q, D.radius, true }); }
            if (holes.empty() && kind == 1)   // Waende ohne Durchgang: bis zu 3 runde Nischen verschiedener Groesse und Tiefe
            {
                float thick = 0.f; for (const auto& o : outer) if (o.n.dot (n) > .999f) thick = o.d - f.h.d;
                const std::uint32_t base = (std::uint32_t) (r * 977 + face * 131 + 3);
                const int want = (int) (hash01 (base) * 4.f);
                for (int i = 0; i < 40 && (int) holes.size() < want && thick > .3f; ++i)
                {
                    const std::uint32_t seed = base + (std::uint32_t) i * 7919u;
                    const V3 corner = f.p[(size_t) (hash01 (seed + 1) * (float) f.p.size()) % f.p.size()];
                    const V3 q = f.mid + (corner - f.mid) * (.65f * hash01 (seed + 2));
                    const float rad = .35f + 1.15f * hash01 (seed + 3);
                    bool ok = cubeRim (f, q) > rad + std::max (.5f, .5f * k);
                    for (const auto& o : holes) ok = ok && len (q - o.c) > rad + o.radius + 1.f;
                    if (ok) holes.push_back ({ q, n * std::min (2.f, thick * (.35f + .55f * hash01 (seed + 4))), rad, false });
                }
            }
            std::vector<V3> rim;
            for (size_t i = 0; i < f.p.size(); ++i)
            {
                const V3 a = f.p[i], e = f.p[(i + 1) % f.p.size()] - a; const int m = std::max (1, (int) std::ceil (len (e) / 1.4f));
                for (int j = 0; j < m; ++j) rim.push_back (a + e * ((float) j / (float) m));
            }
            float far = 0.f; for (const auto& b : rim) far = std::max (far, len (b - f.mid));
            const int faceNo = ++face; (void) faceNo;
            const int si = (int) surfs.size(); surfs.push_back ({ kind, roomIdx });
            int pi = -1; if (! holes.empty()) { pi = (int) surfs.size(); surfs.push_back ({ 3, roomIdx }); }
            auto uv = [&] (Cell& cell, int q, V3 p) { cell.u[q] = .5f + (p - f.mid).dot (u) / (2.f * far); cell.v[q] = .5f + (p - f.mid).dot (w) / (2.f * far); };

            const size_t regions = std::max ((size_t) 1, holes.size());
            for (size_t hi = 0; hi < regions; ++hi)
            {
                const bool has = ! holes.empty();
                const V3 c = has ? holes[hi].c : f.mid;
                // Jedes Loch bekommt seinen eigenen Teil der Wand (an den Mittellinien zu den Nachbarloechern abgeschnitten)
                std::vector<V3> poly = rim; float room = 1e9f;
                for (size_t j = 0; j < holes.size(); ++j)
                {
                    if (j == hi) continue;
                    const V3 d = (holes[j].c - c).norm(); const float lim = (len (holes[j].c - c) + holes[hi].radius - holes[j].radius) * .5f;
                    room = std::min (room, lim - holes[hi].radius);
                    std::vector<V3> cut;
                    for (size_t i = 0; i < poly.size(); ++i)
                    {
                        const V3 a = poly[i], b = poly[(i + 1) % poly.size()]; const float da = (a - c).dot (d) - lim, db = (b - c).dot (d) - lim;
                        if (da <= 0.f) cut.push_back (a);
                        if ((da < 0.f && db > 0.f) || (da > 0.f && db < 0.f)) cut.push_back (a + (b - a) * (da / (da - db)));
                    }
                    poly = cut;
                }
                if (poly.size() < 3) continue;
                std::vector<V3> edge;   // feiner unterteilen, damit die Loecher rund statt eckig sind
                for (size_t i = 0; i < poly.size(); ++i)
                {
                    const V3 a = poly[i], b = poly[(i + 1) % poly.size()];
                    const float ang = std::acos (jlimit (-1.f, 1.f, (a - c).norm().dot ((b - c).norm())));
                    const int m = has ? std::max (1, (int) std::ceil (ang / .22f)) : 1;
                    for (int j = 0; j < m; ++j) edge.push_back (a + (b - a) * ((float) j / (float) m));
                }
                const float hole = has ? holes[hi].radius : 0.f;
                float lip = 0.f;   // Radius der Kantenrundung: begrenzt durch Wanddicke und Platz rund ums Loch
                if (has) lip = jmax (0.f, std::min ({ .45f, .45f * hole, .8f * len (holes[hi].shift), .8f * room, .7f * (cubeRim (f, c) - hole) }));
                auto ring = [&] (V3 b, float rad) { return c + (b - c).norm() * rad; };
                for (size_t i = 0; i < edge.size(); ++i)
                {
                    const V3 a = edge[i], b = edge[(i + 1) % edge.size()], a0 = ring (a, hole + lip), b0 = ring (b, hole + lip);
                    const int bands = 4;
                    for (int j = 0; j < bands; ++j)
                    {
                        auto t = [&] (int q) { const float x = 1.f - (float) q / (float) bands; return 1.f - std::pow (x, 1.7f); };   // zum Rand hin feiner
                        const V3 flat[4] = { a0 + (a - a0) * t (j), a0 + (a - a0) * t (j + 1), b0 + (b - b0) * t (j + 1), b0 + (b - b0) * t (j) };
                        Cell cell; cell.s = si;
                        for (int q = 0; q < 4; ++q) { cell.p[q] = round (flat[q]); uv (cell, q, flat[q]); }
                        quad (cell);
                    }
                    if (! has) continue;
                    const Hole& h = holes[hi]; const V3 in = h.shift.norm();
                    const V3 offA = round (a0) - a0, offB = round (b0) - b0;
                    constexpr int kLip = 5;
                    auto lipAt = [&] (V3 e, V3 off, int step)   // Viertelkreis von der Wandflaeche in die Laibung
                    {
                        const float th = 1.5707963f * (float) step / (float) kLip;
                        return ring (e, hole + lip * (1.f - std::sin (th))) + in * (lip * (1.f - std::cos (th))) + off * std::cos (th);
                    };
                    auto wallQuad = [&] (V3 p0, V3 p1, V3 p2, V3 p3, float v0, float v1, bool line)
                    {
                        Cell cell; cell.s = pi; cell.p[0] = p0; cell.p[1] = p1; cell.p[2] = p2; cell.p[3] = p3;
                        for (int q = 0; q < 4; ++q) { cell.u[q] = (float) (i + (q == 1 || q == 2 ? 1 : 0)) / (float) edge.size(); cell.v[q] = q >= 2 ? v1 : v0; }
                        cell.e[0] = line; quad (cell);
                    };
                    for (int j = 0; j < kLip; ++j)
                        wallQuad (lipAt (a, offA, j), lipAt (b, offB, j), lipAt (b, offB, j + 1), lipAt (a, offA, j + 1), .3f * (float) j / kLip, .3f * (float) (j + 1) / kLip, j == 0);
                    const V3 a1 = ring (a, hole) + h.shift, b1 = ring (b, hole) + h.shift;
                    wallQuad (lipAt (a, offA, kLip), lipAt (b, offB, kLip), b1, a1, .3f, 1.f, false);
                    if (! h.through) wallQuad (a1, b1, c + h.shift, c + h.shift, 1.f, 0.f, true);   // Boden der Nische
                }
            }
        }
    }
    void build() { for (int r = 0; r < kCubeRooms; ++r) { roomIdx = r; addCubeRoom (r, std::string ("Room ") + cubeCode (r)); } }

    std::vector<Surf> surfs; std::vector<Cell> cells; std::vector<float> verts; int roomIdx = 0, lastRoom = 0;
    float time = 0.f, revS = 0.f, flash = 0.f, waveR = 99.f, waveAmp = 0.f, flow = 0.f;
    Gl gl; bool inited = false, failed = false, havePic = false, dirty = false;
    GLuint post = 0, triVbo = 0, sceneFbo = 0, sceneColour = 0, sceneDepth = 0;
    GLuint prog = 0, vbo = 0, vao = 0, fbo = 0, depth = 0, colour = 0, cloudTex = 0, vidTex = 0; int fw = 0, fh = 0;
    std::vector<unsigned char> cloudPx, vidPx;
};
}
