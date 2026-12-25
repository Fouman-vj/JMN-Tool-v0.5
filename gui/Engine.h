#pragma once
#include "AutoGain.h"
#include "BpmDetect.h"
#include "Synth.h"
#include "Track.h"
#include "Util.h"   // liefert nowMs()
#include "miniaudio.h"
#include "LineIn.h"
#include "PipeSource.h"
#include "Recorder.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace mp
{
constexpr int kTracks = 20;
constexpr int kSamples = 12;   // Sample-Knoepfe in der Raumansicht
constexpr int kVoiceSlot = kSamples;   // zusaetzlicher Platz fuer den Voice-Tab, ohne Knopf im Space
constexpr int kFreq = 8;       // Frequenzbaender fuer die Partikel: <70, <180, <420, <950, <2200, <5000, <10000 Hz, darueber


// Master-Verlauf: jedes Sample im Ringpuffer (~87 s bei 48 kHz) plus Min/Max/Quadratsumme je 64 Samples
struct MasterHistory
{
    static constexpr int N = 1 << 22, B = 64;
    std::vector<float> raw = std::vector<float> (N), lo = std::vector<float> (N / B), hi = std::vector<float> (N / B);
    std::atomic<int64_t> head { 0 }; std::atomic<double> headStamp { 0 };
    void push (const float* l, const float* r, int n) noexcept
    {
        int64_t p = head.load();
        for (int i = 0; i < n; ++i, ++p)
        {
            const float v = .5f * (l[i] + r[i]); const int j = (int) (p & (N - 1)), k = j >> 6; raw[(size_t) j] = v;
            if (! (j & 63)) { lo[(size_t) k] = v; hi[(size_t) k] = v; }
            else { lo[(size_t) k] = std::min (lo[(size_t) k], v); hi[(size_t) k] = std::max (hi[(size_t) k], v); }
        }
        headStamp = nowMs(); head = p;
    }
    bool env (int64_t s0, int64_t s1, float& mn, float& mx) const
    {
        const int64_t h = head.load(), a = std::max<int64_t> ({ s0, 0, h - N + B }), b = std::min (s1, h);
        if (b <= a) return false;
        float l = 9, u = -9;
        for (int64_t k = a / B; k < (b + B - 1) / B; ++k) { const size_t j = (size_t) (k & (N / B - 1)); l = std::min (l, lo[j]); u = std::max (u, hi[j]); }
        mn = l; mx = u; return true;
    }
    // Geschaetzte Frame-Position dessen, was gerade zu hoeren ist
    double nowFrame (double sr, double latencySec = 0) const
    {
        const double el = std::max (0.0, std::min (.25, (nowMs() - headStamp.load()) * .001));
        return (double) head.load() + (el - latencySec) * sr;
    }
};

// Verlauf einer Spur: Min/Max und die Spitzen von Tiefen/Mitten/Hoehen je 64 Samples, im Takt des Master-Verlaufs geschrieben
struct TrackEnv
{
    static constexpr int N = MasterHistory::N, B = MasterHistory::B;
    std::vector<float> lo = std::vector<float> (N / B), hi = std::vector<float> (N / B);
    std::vector<float> bl = std::vector<float> (N / B), bm = std::vector<float> (N / B), bh = std::vector<float> (N / B);
    float a1 = 0, a2 = 0, l1 = 0, l2 = 0, m1 = 0, m2 = 0;
    void prepare (double sr) { a1 = (float) (1 - std::exp (-6.283185307 * 250 / sr)); a2 = (float) (1 - std::exp (-6.283185307 * 3000 / sr)); }
    void push (int64_t p, const float* l, const float* r, int n) noexcept
    {
        for (int i = 0; i < n; ++i, ++p)
        {
            const float v = .5f * (l[i] + r[i]); const int j = (int) (p & (N - 1)), k = j >> 6;
            l1 += a1 * (v - l1); l2 += a1 * (l1 - l2); m1 += a2 * (v - m1); m2 += a2 * (m1 - m2);
            const float pl = std::abs (l2), pm = std::abs (m2 - l2), ph = std::abs (v - m2);
            if (! (j & 63)) { lo[(size_t) k] = v; hi[(size_t) k] = v; bl[(size_t) k] = pl; bm[(size_t) k] = pm; bh[(size_t) k] = ph; }
            else
            {
                lo[(size_t) k] = std::min (lo[(size_t) k], v); hi[(size_t) k] = std::max (hi[(size_t) k], v);
                bl[(size_t) k] = std::max (bl[(size_t) k], pl); bm[(size_t) k] = std::max (bm[(size_t) k], pm); bh[(size_t) k] = std::max (bh[(size_t) k], ph);
            }
        }
    }
    bool env (int64_t s0, int64_t s1, int64_t head, float& mn, float& mx, float* band) const
    {
        const int64_t a = std::max<int64_t> ({ s0, 0, head - N + B }), b = std::min (s1, head); if (b <= a) return false;
        float l = 9, u = -9, pl = 0, pm = 0, ph = 0;
        for (int64_t k = a / B; k < (b + B - 1) / B; ++k)
        {
            const size_t j = (size_t) (k & (N / B - 1)); l = std::min (l, lo[j]); u = std::max (u, hi[j]);
            pl = std::max (pl, bl[j]); pm = std::max (pm, bm[j]); ph = std::max (ph, bh[j]);
        }
        mn = l; mx = u; band[0] = pl; band[1] = pm; band[2] = ph; return true;
    }
};

// Bandanalyse mit kaskadierten Einpol-Tiefpaessen (je 2 Stufen), Differenzen ergeben die Baender
struct Bands
{
    float a[kFreq - 1] {}, lp1[kFreq - 1] {}, lp2[kFreq - 1] {};
    void prepare (double sr)
    {
        static constexpr float fc[kFreq - 1] = { 70.f, 180.f, 420.f, 950.f, 2200.f, 5000.f, 10000.f };
        for (int k = 0; k < kFreq - 1; ++k) a[k] = (float) (1 - std::exp (-6.283185307 * fc[k] / sr));
    }
    void process (const float* l, const float* r, int n, std::atomic<float>* out) noexcept
    {
        float en[kFreq] = {};
        for (int i = 0; i < n; ++i)
        {
            const float x = .5f * (l[i] + r[i]); float prev = 0;
            for (int k = 0; k < kFreq - 1; ++k) { lp1[k] += a[k] * (x - lp1[k]); lp2[k] += a[k] * (lp1[k] - lp2[k]); const float b = lp2[k] - prev; en[k] += b * b; prev = lp2[k]; }
            const float b = x - prev; en[kFreq - 1] += b * b;
        }
        for (int k = 0; k < kFreq; ++k) out[k].store (std::sqrt (en[k] / (float) std::max (1, n)));
    }
};

// Hall (Kammfilter + Allpaesse, Stereo). Eingang ueber Hochpass, damit der Bass nicht in den Hall geht.
struct Reverb
{
    struct Line { std::vector<float> b; size_t i = 0; float z = 0; };
    Line comb[2][8], ap[2][4]; float hp[2] {}, hpA = 0;
    void prepare (double sr)
    {
        static constexpr int C[8] = { 1116, 1188, 1277, 1356, 1422, 1491, 1557, 1617 }, A[4] = { 556, 441, 341, 225 };
        for (int c = 0; c < 2; ++c)
        {
            for (int k = 0; k < 8; ++k) comb[c][k].b.assign ((size_t) ((C[k] + c * 23) * sr / 44100.0), 0.f);
            for (int k = 0; k < 4; ++k) ap[c][k].b.assign ((size_t) ((A[k] + c * 23) * sr / 44100.0), 0.f);
        }
        hpA = (float) (1 - std::exp (-6.283185307 * 220 / sr));
    }
    void addTo (const float* inL, const float* inR, float* outL, float* outR, int n) noexcept
    {
        for (int c = 0; c < 2; ++c)
        {
            const float* in = c == 0 ? inL : inR; float* out = c == 0 ? outL : outR;
            for (int i = 0; i < n; ++i)
            {
                hp[c] += hpA * (in[i] - hp[c]);
                const float x = (in[i] - hp[c]) * .03f + 1e-18f; float y = 0;
                for (auto& l : comb[c]) { const float v = l.b[l.i]; l.z = v * .75f + l.z * .25f; l.b[l.i] = x + l.z * .87f; if (++l.i == l.b.size()) l.i = 0; y += v; }
                for (auto& l : ap[c]) { const float v = l.b[l.i]; l.b[l.i] = y + v * .5f; y = v - y; if (++l.i == l.b.size()) l.i = 0; }
                out[i] += y * 1.4f;
            }
        }
    }
};

// Flanger je Spur: kurze, langsam schwankende Verzoegerung mit Rueckkopplung
struct Flanger
{
    static constexpr int N = 2048;
    std::array<float, N> l {}, r {}; int w = 0; float ph = 0, sr = 48000;
    void process (float* L, float* R, int n, float amount) noexcept
    {
        for (int i = 0; i < n; ++i)
        {
            ph += .25f / sr; if (ph >= 1.f) ph -= 1.f;
            const float d = sr * (.001f + .004f * (.5f + .5f * std::sin (6.2831853f * ph)));
            float p = (float) w - d; if (p < 0) p += N;
            const int a = (int) p, b = (a + 1) % N; const float f = p - (float) a;
            const float yl = l[(size_t) a] + (l[(size_t) b] - l[(size_t) a]) * f, yr = r[(size_t) a] + (r[(size_t) b] - r[(size_t) a]) * f;
            l[(size_t) w] = L[i] + yl * .6f * amount; r[(size_t) w] = R[i] + yr * .6f * amount; w = (w + 1) % N;
            L[i] = (L[i] + yl * amount) / (1.f + .5f * amount); R[i] = (R[i] + yr * amount) / (1.f + .5f * amount);
        }
    }
};

// Pegel fuer die Anzeige: der Audio-Thread sammelt die Spitze, die Oberflaeche holt sie ab (exchange)
struct Peak
{
    std::atomic<float> v { 0 };
    void push (const float* l, const float* r, int n) noexcept
    {
        float pk = 0; for (int i = 0; i < n; ++i) pk = std::max ({ pk, std::abs (l[i]), std::abs (r[i]) });
        if (pk > v.load()) v = pk;
    }
    float take() { return v.exchange (0.f); }
};

// Ein Kanal im Mixer-Tab. Die Oberflaeche setzt die Werte, der Audio-Thread gleitet ihnen nach.
struct MixChannel
{
    std::atomic<float> gain { 1.f }, pan { 0.f };   // Pan -1 links .. 1 rechts
    std::atomic<bool> mute { false }, solo { false };
    Peak peak;                                      // nach dem Regler
    float gl = 1.f, gr = 1.f;                       // nur Audio-Thread
    void addTo (float* l, float* r, float* outL, float* outR, int n, bool anySolo) noexcept
    {
        const float g = mute.load() || (anySolo && ! solo.load()) ? 0.f : gain.load(), p = pan.load();
        const float tl = g * std::min (1.f, 1.f - p), tr = g * std::min (1.f, 1.f + p);   // Mitte = unveraendert
        for (int i = 0; i < n; ++i)
        {
            gl += (tl - gl) * .002f; gr += (tr - gr) * .002f;
            l[i] *= gl; r[i] *= gr; outL[i] += l[i]; outR[i] += r[i];
        }
        peak.push (l, r, n);
    }
};
enum MixBus { kMixSpace, kMixSynth, kMixVoice, kMixBuses };

class Engine
{
public:
    std::array<std::unique_ptr<Track>, kTracks> tracks;
    std::array<int, kTracks> order {};   // Zeile -> Spur (nur im Hauptthread benutzt)
    syn::Synth synth;
    PipeSource strudel;   // Ton aus dem Strudel-Browser (siehe CodePanel.h)
    std::atomic<float> masterVol { .9f }, masterPeak { 0 };
    std::array<MixChannel, kMixBuses> mix;   // Space, Synth, Voice
    Peak mixMaster;
    Recorder rec;   // Aufnahme des Master-Signals
    LineIn lineIn;   // Model:Cycles ueber USB

    // ---- fuer die Raumansicht
    MasterHistory hist; std::array<TrackEnv, kTracks> tenv;
    Peak roomMaster; std::array<Peak, kTracks> roomPeak;
    std::array<std::array<std::atomic<float>, kFreq>, kTracks> bandLv {};
    std::array<std::atomic<float>, kTracks> fxHall {}, fxFlanger {};
    double sampleRate = 48000;

    explicit Engine (double sr) : sampleRate (sr)
    {
        for (int i = 0; i < kTracks; ++i) { tracks[(size_t) i] = std::make_unique<Track> (i); tracks[(size_t) i]->prepare (sr); order[(size_t) i] = i; }
        synth.prepare (sr);
        for (auto& e : tenv) e.prepare (sr);
        for (auto& b : bands) b.prepare (sr);
        for (auto& f : flanger) f.sr = (float) sr;
        reverb.prepare (sr);
    }

    // Nicht im Audio-Thread aufrufen. WAV, FLAC, MP3.
    bool loadFile (int idx, const std::string& path)
    {
        ma_decoder_config cfg = ma_decoder_config_init (ma_format_f32, 2, 0);   // 0 = Samplerate der Datei behalten
        ma_decoder dec;
        if (ma_decoder_init_file (path.c_str(), &cfg, &dec) != MA_SUCCESS) return false;
        auto d = std::make_shared<TrackData>();
        d->sr = dec.outputSampleRate;
        std::vector<float> buf (2 * 4096);
        for (;;)
        {
            ma_uint64 got = 0;
            ma_decoder_read_pcm_frames (&dec, buf.data(), 4096, &got);
            if (got == 0) break;
            for (size_t i = 0; i < (size_t) got; ++i) { d->ch[0].push_back (buf[2 * i]); d->ch[1].push_back (buf[2 * i + 1]); }
        }
        ma_decoder_uninit (&dec);
        if (d->numSamples() == 0) return false;
        // Autogain: ganzes Lied absenken, falls seine Spitze ueber -1 dB geht (beide Kanaele gleich)
        const float g = std::min (autoGain (d->ch[0].data(), d->ch[0].size(), 1), autoGain (d->ch[1].data(), d->ch[1].size(), 1));
        if (g < 1.f) for (auto& c : d->ch) for (auto& v : c) v *= g;
        d->length = d->numSamples() / d->sr;
        d->name = path.substr (path.find_last_of ("/\\") + 1);
        d->peaks.build (d->ch[0].data(), d->ch[1].data(), d->numSamples(), d->sr);
        const auto r = detectBpm (d->ch[0].data(), d->ch[1].data(), d->numSamples(), d->sr);
        auto& t = *tracks[(size_t) idx];
        t.setData (d);
        t.bpm = (float) (r.ok ? r.bpm : 110); t.playBpm = t.bpm.load();
        return true;
    }

    // ---------------- Samples (Knoepfe unten): eigene einfache Stimmen, gehen in Master und Verlauf
    struct Sound { std::vector<float> l, r; };
    void setSample (int i, std::shared_ptr<const Sound> s) { sampleStop (i); std::atomic_store (&voices[(size_t) i].snd, std::move (s)); }
    bool hasSample (int i) const { return std::atomic_load (&voices[(size_t) i].snd) != nullptr; }
    void samplePlay (int i, bool loop) { auto& v = voices[(size_t) i]; v.loop = loop; v.restart = true; v.playing = true; }
    void sampleStop (int i) { voices[(size_t) i].playing = false; }
    bool samplePlaying (int i) const { return voices[(size_t) i].playing.load(); }

    // Datei in einen Klang mit der Samplerate der Engine laden (max. maxSec Sekunden)
    std::shared_ptr<const Sound> decode (const std::string& path, double maxSec) const
    {
        ma_decoder_config cfg = ma_decoder_config_init (ma_format_f32, 2, (ma_uint32) sampleRate);
        ma_decoder dec;
        if (ma_decoder_init_file (path.c_str(), &cfg, &dec) != MA_SUCCESS) return nullptr;
        auto s = std::make_shared<Sound>(); std::vector<float> buf (2 * 4096);
        const size_t max = (size_t) (maxSec * sampleRate);
        while (s->l.size() < max)
        {
            ma_uint64 got = 0; ma_decoder_read_pcm_frames (&dec, buf.data(), 4096, &got); if (got == 0) break;
            for (size_t i = 0; i < (size_t) got; ++i) { s->l.push_back (buf[2 * i]); s->r.push_back (buf[2 * i + 1]); }
        }
        ma_decoder_uninit (&dec);
        if (s->l.empty()) return nullptr;
        const float g = std::min (autoGain (s->l.data(), s->l.size(), 1), autoGain (s->r.data(), s->r.size(), 1));
        if (g < 1.f) { gainAnwenden (s->l.data(), s->l.size(), 1, g); gainAnwenden (s->r.data(), s->r.size(), 1, g); }
        return s;
    }

    // ---------------- Vorhoeren: direkt zum Ausgang, nicht in Master-Verlauf und Effekte
    bool startPreview (const std::string& path)
    {
        auto s = decode (path, 600); if (! s) return false;
        previewOn = false; std::atomic_store (&preview, s); previewPos = 0; previewOn = true; return true;
    }
    void stopPreview() { previewOn = false; }
    bool previewing() const { return previewOn.load(); }

    // Audio-Thread: schreibt n Frames Stereo, verschachtelt
    void render (float* out, int n) noexcept
    {
        for (int off = 0; off < n; off += kBlock)
        {
            const int m = std::min (kBlock, n - off);
            float mixL[kBlock] = {}, mixR[kBlock] = {}, sendL[kBlock] = {}, sendR[kBlock] = {};
            float revL[kBlock] = {}, revR[kBlock] = {};
            float spL[kBlock] = {}, spR[kBlock] = {}, syL[kBlock] = {}, syR[kBlock] = {}, voL[kBlock] = {}, voR[kBlock] = {};
            bool anySolo = false; for (auto& t : tracks) anySolo |= t->solo.load();
            const int64_t h0 = hist.head.load();
            for (int k = 0; k < kTracks; ++k)
            {
                // jede Spur zuerst in einen eigenen Puffer: Pegel, Verlauf, Baender, Hall und Flanger je Spur
                float l[kBlock] = {}, r[kBlock] = {};
                tracks[(size_t) k]->render (m, anySolo, l, r, sendL, sendR);
                const float fl = fxFlanger[(size_t) k].load(), hall = fxHall[(size_t) k].load();
                if (fl > 0.f) flanger[(size_t) k].process (l, r, m, fl);
                for (int i = 0; i < m; ++i) { spL[i] += l[i]; spR[i] += r[i]; revL[i] += l[i] * hall; revR[i] += r[i] * hall; }
                roomPeak[(size_t) k].push (l, r, m);
                tenv[(size_t) k].push (h0, l, r, m);
                bands[(size_t) k].process (l, r, m, bandLv[(size_t) k].data());
            }
            synth.addTo (syL, syR, m);
            strudel.mixInto (mixL, mixR, m);
            mixSamples (mixL, mixR, voL, voR, m);
            lineIn.mixInto (mixL, mixR, m);
            float revMax = 0; for (int i = 0; i < m; ++i) revMax = std::max (revMax, std::abs (revL[i]) + std::abs (revR[i]));
            if (revMax > 1e-6f) reverbTail = (int) (sampleRate * 4);
            if (reverbTail > 0) { reverbTail -= m; reverb.addTo (revL, revR, spL, spR, m); }
            bool mixSolo = false; for (auto& c : mix) mixSolo |= c.solo.load();
            mix[kMixSpace].addTo (spL, spR, mixL, mixR, m, mixSolo);
            mix[kMixSynth].addTo (syL, syR, mixL, mixR, m, mixSolo);
            mix[kMixVoice].addTo (voL, voR, mixL, mixR, m, mixSolo);
            const float mv = masterVol.load(); float pk = 0;
            for (int i = 0; i < m; ++i)
            {
                mg += (mv - mg) * .002f;
                mixL[i] = softClip (mixL[i] * mg); mixR[i] = softClip (mixR[i] * mg);
                out[2 * (off + i)] = mixL[i]; out[2 * (off + i) + 1] = mixR[i];
                pk = std::max ({ pk, std::abs (mixL[i]), std::abs (mixR[i]) });
            }
            if (pk > masterPeak.load()) masterPeak = pk;
            roomMaster.push (mixL, mixR, m);
            mixMaster.push (mixL, mixR, m);
            hist.push (mixL, mixR, m);
            rec.push (mixL, mixR, m);   // ohne Vorhoeren
            mixPreview (out + 2 * off, m);
        }
    }

private:
    static constexpr int kBlock = 512;
    struct Voice { std::shared_ptr<const Sound> snd; std::atomic<bool> playing { false }, loop { false }, restart { false }; size_t pos = 0; };
    std::array<Voice, kSamples + 1> voices;
    std::shared_ptr<const Sound> preview; std::atomic<bool> previewOn { false }; std::atomic<size_t> previewPos { 0 };
    std::array<Bands, kTracks> bands; std::array<Flanger, kTracks> flanger; Reverb reverb; int reverbTail = 0;
    float mg = .9f;

    // Master: bis ca. -2 dBFS unveraendert, darueber weich begrenzen; geht nie ueber -1 dBFS
    static float softClip (float x) noexcept
    {
        const float a = std::abs (x);
        return a <= .80f ? x : std::copysign (.80f + .091f * std::tanh ((a - .80f) / .091f), x);
    }

    void mixSamples (float* l, float* r, float* voiceL, float* voiceR, int n) noexcept   // Voice hat einen eigenen Kanal
    {
        for (size_t k = 0; k < voices.size(); ++k)
        {
            auto& v = voices[k];
            float* const dl = (int) k == kVoiceSlot ? voiceL : l;
            float* const dr = (int) k == kVoiceSlot ? voiceR : r;
            if (! v.playing.load()) continue;
            const auto s = std::atomic_load (&v.snd); if (! s) { v.playing = false; continue; }
            if (v.restart.exchange (false)) v.pos = 0;
            for (int i = 0; i < n; ++i)
            {
                if (v.pos >= s->l.size()) { if (v.loop.load()) v.pos = 0; else { v.playing = false; break; } }
                dl[i] += s->l[v.pos]; dr[i] += s->r[v.pos]; ++v.pos;
            }
        }
    }
    void mixPreview (float* out, int n) noexcept
    {
        if (! previewOn.load()) return;
        const auto s = std::atomic_load (&preview); if (! s) return;
        size_t p = previewPos.load();
        for (int i = 0; i < n && p < s->l.size(); ++i, ++p) { out[2 * i] += s->l[p]; out[2 * i + 1] += s->r[p]; }
        previewPos = p; if (p >= s->l.size()) previewOn = false;
    }
};
}
