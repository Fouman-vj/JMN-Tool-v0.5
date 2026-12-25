#pragma once
#include "Util.h"
#include <mutex>
#include "Dsp.h"
#include "Peaks.h"

namespace mp
{
// Eine Mischpultspur: Abspielen mit Varispeed, Kill-Filter (4. Ordnung), 3-Band-EQ, Flanger, Ping-Pong-Echo, Hall-Send, Pan.
// Parameter sind Atomics (UI schreibt, Audio-Thread liest).
class Track
{
public:
    explicit Track (int idx) : index (idx) {}

    // ---- Parameter (UI -> Audio)
    std::atomic<float> vol { .8f }, trimDb { 0 }, pan { 0 }, eqLow { 0 }, eqMid { 0 }, eqHigh { 0 }, killLow { 0 }, killHigh { 100 },
                       fxFlanger { 0 }, fxDecay { 0 }, fxHall { 0 }, bpm { 110 }, playBpm { 110 };
    std::atomic<bool> mute { false }, solo { false }, playing { false }, oneShot { true };   // ohne Wirkung: jede Spur spielt nur einmal (bleibt für den übrigen Code bestehen)
    std::atomic<double> cue { 0 }, endSec { 0 };       // Region in Datei-Sekunden
    // ---- Zustand (Audio -> UI)
    std::atomic<double> posSec { 0 }, posStamp { 0 }, seekReq { -1 };
    std::atomic<float> meterPeak { 0 };
    std::atomic<double> latencySec { 0.02 };
    static constexpr int kFreq = 8;
    std::atomic<float> bandLv[kFreq] {};   // RMS je Band dieser Spur: <70, <180, <420, <950, <2200, <5000, <10000 Hz, darüber
    std::vector<float> blk = std::vector<float> (1024, 0.f); int blkN = 0;   // zuletzt gerenderter Block (mono, Audio-Thread) für den Spurverlauf

    // ---- nur Message-Thread
    const int index; std::string name;

    // ---- Daten
    TrackData::Ptr getData() const { const std::lock_guard<SpinLock> l (lock); return data; }
    void setData (TrackData::Ptr d)
    {
        // Alte Daten aufheben, bis der Audio-Thread sie losgelassen hat: so wird nie im Audio-Thread freigegeben
        retired.erase (std::remove_if (retired.begin(), retired.end(), [] (const TrackData::Ptr& p) { return p.use_count() == 1; }), retired.end());
        TrackData::Ptr old;
        { const std::lock_guard<SpinLock> l (lock); old = data; data = d; }
        if (old) retired.push_back (old);
        playing = false; seekReq = 0; posSec = 0;
        cue = 0; endSec = d ? d->length : 0; name = d ? d->name : std::string();
    }
    bool hasAudio() const { return getData() != nullptr; }

    // ---- Zeit-Helfer (Message-Thread)
    double rate() const { const double b = bpm.load(); return b > 0 ? playBpm.load() / b : 1.0; }
    double effLength() const { auto d = getData(); return d ? d->length / rate() : 0; }
    void setOrigBpm (double v) { const double r0 = rate(); bpm = (float) std::max (20.0, v); playBpm = (float) (bpm.load() * r0); }

    double wrapFile (double p) const
    {
        const double e = endSec.load();   // nicht wiederholen: am Ende stehen bleiben
        return (e > 0 && p > e) ? e : p;
    }
    double effPos() const   // angezeigte (hörbare) Position in Effektiv-Sekunden
    {
        auto d = getData(); if (! d) return 0;
        double p = posSec.load();
        if (playing.load())
        {
            const double dt = jlimit (0.0, 0.25, (nowMs() - posStamp.load()) * 0.001);
            p = wrapFile (std::max (0.0, p + (dt - latencySec.load()) * rate()));
        }
        return p / rate();
    }
    void seekFile (double sec) { sec = jlimit (0.0, getData() ? getData()->length : 0.0, sec); posSec = sec; seekReq = sec; }
    void seekEff (double eff)  { seekFile (eff * rate()); }
    void start (double eff)
    {
        if (! hasAudio()) return;
        double p = eff * rate(); if (p < cue.load() || p >= endSec.load() - .001) p = cue.load();   // am Ende: wieder ab Cue
        seekFile (p); playing = true;
    }
    void pause() { if (playing.load()) { const double p = wrapFile (effPos() * rate()); playing = false; seekFile (p); } }
    void setCue (double sec) { cue = jlimit (0.0, endSec.load() - .05, sec); }
    void setEnd (double sec) { auto d = getData(); if (d) endSec = jlimit (cue.load() + .05, d->length, sec); }

    // Frequenzgang der Filterkette je Band (tief/mittel/hoch) – für die Wellenformanzeige (Port von bandGains())
    void bandGains (double sr, float out[3]) const
    {
        static const double BF[10] = { 40, 80, 160, 320, 640, 1280, 2560, 4500, 8000, 14000 };
        Biquad hp1, hp2, lp1, lp2, lo, mi, hi; const double khi = std::min (21600.0, sr * .45);
        const float kl = killLow.load(), kh = killHigh.load();
        hp1.set (Biquad::HighPass, sr, std::max (20.0, knobToHz (kl)), .5412); hp2.set (Biquad::HighPass, sr, std::max (20.0, knobToHz (kl)), 1.3066);
        const double lf = kh >= 100 ? khi : std::max (20.0, knobToHz (kh));
        lp1.set (Biquad::LowPass, sr, lf, .5412); lp2.set (Biquad::LowPass, sr, lf, 1.3066);
        lo.set (Biquad::LowShelf, sr, 200, .70710678, eqLow.load()); mi.set (Biquad::Peaking, sr, 1000, .9, eqMid.load()); hi.set (Biquad::HighShelf, sr, 4000, .70710678, eqHigh.load());
        double M[10]; for (int i = 0; i < 10; ++i)
            M[i] = hp1.magnitude (BF[i], sr) * hp2.magnitude (BF[i], sr) * lp1.magnitude (BF[i], sr) * lp2.magnitude (BF[i], sr)
                 * lo.magnitude (BF[i], sr) * mi.magnitude (BF[i], sr) * hi.magnitude (BF[i], sr);
        const double kg = ((kl >= 100 || kh <= 0) ? 0.0 : 1.0) * std::pow (10.0, trimDb.load() / 20.0);
        auto pw = [&] (int a, int b) { double q = 0; for (int i = a; i < b; ++i) q += M[i] * M[i]; return (float) (kg * std::sqrt (q / (b - a))); };
        out[0] = pw (0, 3); out[1] = pw (3, 7); out[2] = pw (7, 10);
    }

    // ---- Audio-Thread
    void prepare (double sampleRate)
    {
        sr = sampleRate; fl.prepare ((int) (sr * .05) + 8); ed.prepare ((int) (sr * 2) + 8); ed2.prepare ((int) (sr * 2) + 8);
        for (auto* b : { &f1h, &f2h }) b->set (Biquad::HighPass, sr, 150, 1.122);
        for (auto* b : { &f1l, &f2l }) b->set (Biquad::LowPass, sr, 3200, 1.122);
        lastKL = lastKH = -1; lastLo = lastMi = lastHi = 1e9f; idle = 1 << 30;
        static const double BC[7] = { 70, 180, 420, 950, 2200, 5000, 10000 };
        for (int k = 0; k < 7; ++k) { bA[k] = (float) (1.0 - std::exp (-2.0 * M_PI * BC[k] / sr)); bl1[k] = bl2[k] = 0; }
    }

    void render (int n, bool anySolo, float* mixL, float* mixR, float* sendL, float* sendR)
    {
        blkN = 0;
        // Audio-Thread hält eine eigene Referenz (rt). Ist der Lock gerade vom UI-Thread belegt, wird mit der bisherigen Referenz
        // weitergerendert statt den Block zu verwerfen (verworfene Blöcke = hörbares Knacken/Knuspern).
        { const std::unique_lock<SpinLock> lk (lock, std::try_to_lock); if (lk.owns_lock() && data != rt) rt = data; }
        const TrackData* d = rt.get();
        bool play = playing.load() && d != nullptr;
        if (play) { idle = 0; quiet = 0; } else if (idle < (1 << 30)) idle += n;
        // gestoppt: ruhen, sobald Echo und Flanger 3 s lang still sind (spaetestens nach 15 s)
        if (idle > (int) (sr * 15) || (! play && quiet > (int) (sr * 3)))
        {
            if (! cleared) { clearState(); cleared = true; }
            // Sprung-/Scrub-Wunsch auch im Leerlauf uebernehmen (neu geladene oder >15 s gestoppte Spur): sonst wird er ignoriert, posOut() meldet die alte Stelle
            // zurueck, die Anzeige springt zurueck und die Spur startet an der alten Position
            const double rq = seekReq.exchange (-1.0); if (rq >= 0 && d) pos = rq * d->sr;
            posOut (d); return;
        }
        cleared = false;

        const double req = seekReq.exchange (-1.0);
        const double fsr = d ? d->sr : sr;
        if (req >= 0 && d) pos = req * fsr;
        const float* srcL = d ? d->ch[0].data() : nullptr; const float* srcR = d ? d->ch[1].data() : nullptr;
        const int len = d ? d->numSamples() : 0;
        float blockPeak = 0, en[kFreq] = {};

        for (int done = 0; done < n;)
        {
            const int m = std::min (32, n - done);
            auto sm = [&] (double& s, double target, double tau) { s += (target - s) * (1.0 - std::exp (-m / (sr * tau))); };
            const bool on = ! mute.load() && (! anySolo || solo.load());
            sm (gainS, on ? vol.load() : 0.f, .015); sm (trimS, std::pow (10.0, trimDb.load() / 20.0), .02);
            const float kl = killLow.load(), kh = killHigh.load();
            sm (klHz, std::max (20.0, knobToHz (kl)), .08);
            sm (khHz, kh >= 100 ? std::min (21600.0, sr * .45) : std::max (20.0, knobToHz (kh)), .06);
            sm (kgS, (kl >= 100 || kh <= 0) ? 0.0 : 1.0, .01);
            if (std::abs (klHz - lastKL) > 5e-4 * klHz) { hp1.set (Biquad::HighPass, sr, klHz, .5412); hp2.set (Biquad::HighPass, sr, klHz, 1.3066); lastKL = klHz; }
            if (std::abs (khHz - lastKH) > 5e-4 * khHz) { lp1.set (Biquad::LowPass, sr, khHz, .5412); lp2.set (Biquad::LowPass, sr, khHz, 1.3066); lastKH = khHz; }
            if (eqLow.load() != lastLo) { lo.set (Biquad::LowShelf, sr, 200, .70710678, lastLo = eqLow.load()); }
            if (eqMid.load() != lastMi) { mi.set (Biquad::Peaking, sr, 1000, .9, lastMi = eqMid.load()); }
            if (eqHigh.load() != lastHi) { hi.set (Biquad::HighShelf, sr, 4000, .70710678, lastHi = eqHigh.load()); }
            const double fx = fxFlanger.load(), dc = fxDecay.load(), hl = fxHall.load();
            sm (flW, .9 * std::sqrt (fx), .03); sm (edW, .75 * std::sqrt (dc), .03); sm (edFb, .7 * dc, .03); sm (hsS, 1.1 * std::sqrt (hl), .03);
            sm (edT, std::min (1.99, 60.0 / std::max (20.0, (double) playBpm.load()) * .75), .05);

            const double step = rate() * fsr / sr, cueS = cue.load() * fsr, endS = std::min ((double) len, endSec.load() * fsr);
            const float pn = pan.load();
            const double xp = pn <= 0 ? pn + 1 : pn, pgA = std::cos (xp * M_PI / 2), pgB = std::sin (xp * M_PI / 2);

            for (int i = 0; i < m; ++i)
            {
                float L = 0, R = 0;
                if (play && pos >= endS) { play = false; playing = false; pos = cueS; }   // Track ist zu Ende: stoppen, zurück zum Cue
                if (play)
                {
                    L = herm (srcL, len, pos); R = herm (srcR, len, pos); pos += step;
                }
                L *= (float) (trimS * gainS); R *= (float) (trimS * gainS);
                L = lp2.process (0, lp1.process (0, hp2.process (0, hp1.process (0, L)))) * (float) kgS;
                R = lp2.process (1, lp1.process (1, hp2.process (1, hp1.process (1, R)))) * (float) kgS;
                L = hi.process (0, mi.process (0, lo.process (0, L))); R = hi.process (1, mi.process (1, lo.process (1, R)));

                float oL = L, oR = R;
                if (flW > 1e-4 || fxFlanger.load() > 0)   // Flanger: LFO 0,25 Hz, 5,6 ms ± 2,6 ms, Rückkopplung 0,6
                {
                    const double dl = (.0056 + .0026 * std::sin (flPh)) * sr; flPh += 2 * M_PI * .25 / sr; if (flPh > 2 * M_PI) flPh -= 2 * M_PI;
                    const float a = fl.read (0, dl), b = fl.read (1, dl);
                    fl.write (0, L + .6f * a); fl.write (1, R + .6f * b); fl.advance();
                    oL += (float) flW * a; oR += (float) flW * b;
                }
                if (edW > 1e-4 || edFb > 1e-4)            // Ping-Pong-Echo, jede Wiederholung dunkler
                {
                    const double dl = edT * sr; const float mono = .5f * (L + R);
                    const float e1 = ed.read (0, dl), e2 = ed2.read (0, dl);
                    const float g1 = f1l.process (0, f1h.process (0, e1)) * (float) edFb, g2 = f2l.process (0, f2h.process (0, e2)) * (float) edFb;
                    ed.write (0, mono + g2); ed2.write (0, g1); ed.advance(); ed2.advance();
                    // Panner -0,55 / +0,55 auf Mono (gleichleistungs)
                    const float wl = (float) (edW * (e1 * .938 + e2 * .346)), wr = (float) (edW * (e1 * .346 + e2 * .938));
                    oL += wl; oR += wr;
                }
                if (hsS > 1e-4) { sendL[done + i] += L * (float) hsS; sendR[done + i] += R * (float) hsS; }

                // Stereo-Panner (Web-Audio-Regel)
                float yL, yR;
                if (pn <= 0) { yL = oL + oR * (float) pgA; yR = oR * (float) pgB; } else { yL = oL * (float) pgA; yR = oR + oL * (float) pgB; }
                mixL[done + i] += yL; mixR[done + i] += yR;
                blockPeak = std::max ({ blockPeak, std::abs (yL), std::abs (yR) });
                const float xm = .5f * (yL + yR); blk[(size_t) (done + i)] = xm; float pv = 0;
                for (int k = 0; k < 7; ++k) { bl1[k] += bA[k] * (xm - bl1[k]); bl2[k] += bA[k] * (bl1[k] - bl2[k]); const float bb = bl2[k] - pv; en[k] += bb * bb; pv = bl2[k]; }
                { const float bb = xm - pv; en[kFreq - 1] += bb * bb; }
            }
            done += m;
        }
        if (! play && blockPeak < 1e-5f) quiet += n; else quiet = 0;
        if (blockPeak > meterPeak.load()) meterPeak = blockPeak;
        for (int k = 0; k < kFreq; ++k) bandLv[k].store (std::sqrt (en[k] / (float) std::max (1, n)));
        blkN = n;
        posOut (d);
    }

private:
    void posOut (const TrackData* d)
    {
        if (d) { posSec.store (pos / d->sr); } posStamp.store (nowMs());
    }
    void clearState()
    {
        for (auto* b : { &hp1, &hp2, &lp1, &lp2, &lo, &mi, &hi, &f1h, &f1l, &f2h, &f2l }) b->clear();
        fl.clear(); ed.clear(); ed2.clear();
        for (int k = 0; k < 7; ++k) bl1[k] = bl2[k] = 0;
        for (auto& b : bandLv) b.store (0.f);
    }
    static inline float herm (const float* x, int len, double p) noexcept
    {
        const int i = (int) p; const float f = (float) (p - i);
        auto at = [&] (int k) { return x[jlimit (0, len - 1, k)]; };
        const float y0 = at (i - 1), y1 = at (i), y2 = at (i + 1), y3 = at (i + 2);
        const float c1 = .5f * (y2 - y0), c2 = y0 - 2.5f * y1 + 2 * y2 - .5f * y3, c3 = .5f * (y3 - y0) + 1.5f * (y1 - y2);
        return ((c3 * f + c2) * f + c1) * f + y1;
    }

    mutable SpinLock lock; std::vector<TrackData::Ptr> retired; TrackData::Ptr data; TrackData::Ptr rt;   // rt: nur Audio-Thread
    double sr = 48000, pos = 0, gainS = 0, trimS = 1, klHz = 20, khHz = 20000, kgS = 1, flW = 0, edW = 0, edFb = 0, hsS = 0, edT = .27, flPh = 0, lastKL = -1, lastKH = -1;
    float bA[7] {}, bl1[7] {}, bl2[7] {};
    float lastLo = 1e9f, lastMi = 1e9f, lastHi = 1e9f; int idle = 1 << 30, quiet = 0; bool cleared = false;
    Biquad hp1, hp2, lp1, lp2, lo, mi, hi, f1h, f1l, f2h, f2l; DelayLine fl, ed, ed2;
};
}
