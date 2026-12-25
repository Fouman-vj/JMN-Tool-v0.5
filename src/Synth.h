#pragma once
// Modularer Analog-Synth (digital gerechnet), monophon. Reines STL.
#include "Util.h"
#include <algorithm>
#include <array>
#include <cstdint>
#include <mutex>
#include <vector>

namespace mp
{
namespace syn
{
enum Out { kPitch, kGate, Saw1, Sqr1, Tri2, Sqr2, NoiseO, LfoO, Env1O, Env2O, VcfO, VcaO, DelO, FoldO, RingO, PhsO, SeqPit, SeqGate, ShO, DivO, SubO, DistO, Lfo2O, RevO, ChoO, MixO, CompO, NumOut };
enum In  { Pit1, Fm1, Pit2, Fm2, VcfIn, VcfCv, Gate1, Gate2, VcaIn, VcaCv, DelIn, MainIn, FoldIn, FoldCv, RingA, RingB, PhsIn, ShIn, ShClk, DivIn, SubPit, DistIn, RevIn, ChoIn, MixA, MixB, MixC, CompIn, NumIn };
enum P   { Tune1, PW, FmAmt1, Tune2, Fine2, FmAmt2, Rate, Cut, Res, CvAmt, A1, D1, S1, R1, A2, D2, S2, R2, Gain, Time, Fdbk, Mix_, Vol, FoldAmt, PhsRate, PhsDepth, PhsFb, Bpm, Chance, Range, ShSlew, DivN, SubTune, SubShape, Drive, Tone, Rate2, RevSize, RevDamp, RevMix, ChoRate, ChoDepth, ChoMix, LvlA, LvlB, LvlC, Thresh, Ratio, Makeup, NumP };

struct Param { const char* name; float lo, hi, def; const char* unit; };
inline constexpr Param kParams[NumP] = {
    {"Tune",-24,24,0,"st"}, {"Pulse width",.05f,.95f,.5f,""}, {"FM amount",0,1,0,""}, {"Tune",-24,24,-12,"st"}, {"Fine tune",-50,50,7,"ct"}, {"FM amount",0,1,0,""}, {"Rate",.05f,40,4,"Hz"},
    {"Cutoff",30,16000,600,"Hz"}, {"Resonance",0,1,.35f,""}, {"Mod amount",-1,1,.6f,""}, {"Attack",.002f,4,.005f,"s"}, {"Decay",.01f,4,.3f,"s"}, {"Sustain",0,1,.2f,""}, {"Release",.01f,6,.3f,"s"},
    {"Attack",.002f,4,.005f,"s"}, {"Decay",.01f,4,.4f,"s"}, {"Sustain",0,1,.7f,""}, {"Release",.01f,6,.3f,"s"}, {"Level",0,1,0,""}, {"Time",.02f,1,.3f,"s"}, {"Feedback",0,.9f,.35f,""}, {"Mix",0,1,.2f,""}, {"Volume",0,1,.6f,""},
    {"Fold",0,1,.2f,""}, {"Rate",.02f,5,.3f,"Hz"}, {"Depth",0,1,.7f,""}, {"Resonance",0,.8f,.4f,""}, {"BPM",40,220,110,""}, {"Mutate",0,1,.15f,""}, {"Range",.2f,3,1.4f,"oct"},
    {"Slew",0,1,0,"s"}, {"Divide",2,16,4,"x"}, {"Tune",-36,0,-12,"st"}, {"Shape",0,1,1,""}, {"Drive",0,1,.4f,""}, {"Tone",0,1,.6f,""}, {"Rate",.02f,20,.5f,"Hz"},
    {"Size",0,1,.6f,""}, {"Damping",0,1,.4f,""}, {"Mix",0,1,.3f,""}, {"Rate",.05f,5,.8f,"Hz"}, {"Depth",0,1,.5f,""}, {"Mix",0,1,.5f,""},
    {"Level A",0,1,.8f,""}, {"Level B",0,1,.8f,""}, {"Level C",0,1,.8f,""}, {"Threshold",-40,0,-18,"dB"}, {"Ratio",1,20,4,""}, {"Makeup",0,24,6,"dB"} };

class Synth
{
public:
    std::array<std::atomic<float>, NumP> p {};
    std::atomic<bool> cable[NumIn][NumOut] {};
    // Messwerte Audio-Thread -> GUI
    static constexpr int kScope = 4096;
    std::array<std::atomic<float>, kScope> scope {};
    std::atomic<int> scopePos { 0 }, stepNow { 0 };
    std::atomic<float> level[NumOut] {}, seqView[8] {};

    Synth() { for (int i = 0; i < NumP; ++i) p[(size_t) i] = kParams[i].def; }
    void prepare (double rate)
    {
        sr = (float) rate; dly.assign ((size_t) (rate * 1.2), 0.f); w = 0;
        static constexpr int len[6] = { 1557, 1617, 1491, 1422, 556, 225 };   // Hall: 4 Kammfilter, 2 Allpaesse
        for (int i = 0; i < 6; ++i) { rev[i].assign ((size_t) std::max (1.0, len[i] * rate / 44100.0), 0.f); revPos[i] = 0; }
        for (float& d : revLp) d = 0.f;
        cho.assign ((size_t) (rate * .05), 0.f); choW = 0;
    }

    // Noten: von GUI- und MIDI-Thread aufrufbar, wirken ab dem naechsten Block
    void noteOn  (int n)   { push ({ Event::On, n }); }
    void noteOff (int n)   { push ({ Event::Off, n }); }
    void allNotesOff()     { push ({ Event::AllOff, 0 }); }
    void pitchBend (int v) { push ({ Event::Bend, v }); }   // -8192 .. 8191, +-2 Halbtoene

    // Audio-Thread: addiert n Samples auf l und r
    void addTo (float* l, float* r, int n) noexcept
    {
        if (dly.empty()) return;
        takeEvents();
        float k[NumP]; for (int i = 0; i < NumP; ++i) k[i] = p[(size_t) i].load();
        bool c[NumIn][NumOut]; for (int a = 0; a < NumIn; ++a) for (int b = 0; b < NumOut; ++b) c[a][b] = cable[a][b].load();
        auto in = [&] (int a) { float x = 0; for (int b = 0; b < NumOut; ++b) if (c[a][b]) x += o[b]; return x; };

        float peak[NumOut] {}; int pos = scopePos.load();
        // Rueckkopplungen ueber Kabel duerfen die neuen Speicher nicht sprengen
        auto safe = [] (float x) { return std::isfinite (x) ? jlimit (-4.f, 4.f, x) : 0.f; };
        const float slew = k[ShSlew] > .001f ? 1.f - std::exp (-1.f / (k[ShSlew] * sr)) : 1.f;
        const int divN = (int) std::lround (k[DivN]);
        const float toneC = 1.f - std::exp (-kTwoPi * std::min (.45f * sr, 300.f * std::exp2 (5.5f * k[Tone])) / sr);
        const float attC = 1.f - std::exp (-1.f / (.005f * sr)), relC = 1.f - std::exp (-1.f / (.15f * sr));
        for (int s = 0; s < n; ++s)
        {
            o[kPitch] = (float) (note - 60) / 12.f + bend; o[kGate] = numHeld == 0 ? 0.f : 1.f;
            seed = seed * 1664525u + 1013904223u; o[NoiseO] = (float) (int32_t) seed / 2147483648.f;
            lfo = frac (lfo + k[Rate] / sr); o[LfoO] = std::sin (kTwoPi * lfo);

            const float d1 = freq (k[Tune1], in (Pit1) + 2.f * k[FmAmt1] * in (Fm1)) / sr;
            o[Saw1] = 2.f * ph1 - 1.f - blep (ph1, d1); o[Sqr1] = square (ph1, d1, k[PW]); ph1 = frac (ph1 + d1);
            const float d2 = freq (k[Tune2] + k[Fine2] / 100.f, in (Pit2) + 2.f * k[FmAmt2] * in (Fm2)) / sr;
            o[Tri2] = 4.f * std::abs (ph2 - .5f) - 1.f; o[Sqr2] = square (ph2, d2, .5f); ph2 = frac (ph2 + d2);

            o[Env1O] = env[0].next (in (Gate1) > .5f, k[A1], k[D1], k[S1], k[R1], sr);
            o[Env2O] = env[1].next (in (Gate2) > .5f, k[A2], k[D2], k[S2], k[R2], sr);

            const float hz = jlimit (20.f, .45f * sr, k[Cut] * std::exp2 (jlimit (-10.f, 10.f, 5.f * k[CvAmt] * in (VcfCv))));
            o[VcfO] = filter (in (VcfIn) * .6f, std::tan (kPi * hz / sr), 4.f * k[Res]);
            o[VcaO] = in (VcaIn) * jlimit (0.f, 1.f, k[Gain] + in (VcaCv));

            const int len = (int) dly.size(), rd = (w - (int) (k[Time] * sr) + len) % len;
            const float x = in (DelIn), wet = dly[(size_t) rd];
            dly[(size_t) w] = std::tanh (x + wet * k[Fdbk]); w = (w + 1) % len; o[DelO] = x + wet * k[Mix_];

            // Wavefolder: je mehr Drive, desto oefter faltet der Sinus
            const float drive = 1.f + 8.f * jlimit (0.f, 1.f, k[FoldAmt] + .5f * in (FoldCv));
            o[FoldO] = std::sin (in (FoldIn) * drive * kPi * .5f);

            o[RingO] = in (RingA) * in (RingB);

            // Phaser: 4 Allpaesse mit Rueckkopplung
            phsLfo = frac (phsLfo + k[PhsRate] / sr);
            const float fc = std::min (.45f * sr, 600.f * std::exp2 (2.5f * k[PhsDepth] * std::sin (kTwoPi * phsLfo)));
            const float t = std::tan (kPi * fc / sr), ap = (t - 1.f) / (t + 1.f);
            const float dry = in (PhsIn); float v = dry + k[PhsFb] * phsLast;
            for (auto& st : phsZ) { const float y = ap * v + st; st = v - ap * y; v = y; }
            phsLast = v; o[PhsO] = .5f * (dry + v);

            // Sequencer: 8 Schritte in 16teln, Chance = Wahrscheinlichkeit fuer Mutation
            seqPh += k[Bpm] / (15.f * sr);
            if (seqPh >= 1.f) { seqPh -= 1.f; step = (step + 1) % 8; if (random() < k[Chance]) seq[(size_t) step] = random(); }
            static constexpr int scale[5] = { 0, 3, 5, 7, 10 };   // Moll-Pentatonik
            const int deg = (int) (seq[(size_t) step] * k[Range] * 5.f);
            o[SeqPit] = (float) (12 * (deg / 5) + scale[deg % 5]) / 12.f;
            o[SeqGate] = seqPh < .5f ? 1.f : 0.f;

            // Sample & Hold: bei jeder Clock-Flanke, ohne Kabel an "In" vom Rauschen
            const bool clk = in (ShClk) > .5f;
            if (clk && ! shGate)
            {
                bool patched = false; for (int b = 0; b < NumOut; ++b) patched = patched || c[ShIn][b];
                shTarget = safe (patched ? in (ShIn) : o[NoiseO]);
            }
            shGate = clk; shVal += (shTarget - shVal) * slew; o[ShO] = shVal;

            // Clock-Teiler
            const bool dg = in (DivIn) > .5f;
            if (dg && ! divGate) divCount = (divCount + 1) % divN;
            divGate = dg; o[DivO] = divCount >= 0 && divCount < (divN + 1) / 2 ? 1.f : 0.f;

            // Sub-Oszillator: von Sinus bis Rechteck
            const float ds = freq (k[SubTune], in (SubPit)) / sr;
            o[SubO] = (1.f - k[SubShape]) * std::sin (kTwoPi * phSub) + k[SubShape] * square (phSub, ds, .5f); phSub = frac (phSub + ds);

            // Verzerrer mit Klangregler
            const float g = 1.f + 30.f * k[Drive];
            distLp += (std::tanh (safe (in (DistIn)) * g) - distLp) * toneC; o[DistO] = distLp;

            lfo2 = frac (lfo2 + k[Rate2] / sr); o[Lfo2O] = 4.f * std::abs (lfo2 - .5f) - 1.f;

            // Hall
            const float rin = safe (in (RevIn)); float wetR = 0.f;
            const float rfb = .7f + .28f * k[RevSize];
            for (int i = 0; i < 4; ++i)
            {
                const float y = rev[i][(size_t) revPos[i]];
                revLp[i] = y + (revLp[i] - y) * (.7f * k[RevDamp]);
                rev[i][(size_t) revPos[i]] = rin * .25f + revLp[i] * rfb;
                revPos[i] = (revPos[i] + 1) % (int) rev[i].size(); wetR += y;
            }
            for (int i = 4; i < 6; ++i)
            {
                const float d = rev[i][(size_t) revPos[i]];
                rev[i][(size_t) revPos[i]] = wetR + d * .5f;
                revPos[i] = (revPos[i] + 1) % (int) rev[i].size(); wetR = d - wetR;
            }
            o[RevO] = rin + wetR * k[RevMix];

            // Chorus: modulierte kurze Verzoegerung
            const float cin = safe (in (ChoIn)); const int cl = (int) cho.size();
            cho[(size_t) choW] = cin;
            choLfo = frac (choLfo + k[ChoRate] / sr);
            float read = (float) choW - (.012f + .008f * k[ChoDepth] * std::sin (kTwoPi * choLfo)) * sr;
            if (read < 0.f) read += (float) cl;
            const int r0 = (int) read % cl; const float fr = read - std::floor (read);
            const float wetC = cho[(size_t) r0] + (cho[(size_t) ((r0 + 1) % cl)] - cho[(size_t) r0]) * fr;
            choW = (choW + 1) % cl; o[ChoO] = cin + wetC * k[ChoMix];

            o[MixO] = in (MixA) * k[LvlA] + in (MixB) * k[LvlB] + in (MixC) * k[LvlC];

            // Kompressor
            const float comp = safe (in (CompIn)), mag = std::abs (comp);
            compEnv += (mag - compEnv) * (mag > compEnv ? attC : relC);
            const float over = std::max (0.f, 20.f * std::log10 (std::max (1e-6f, compEnv)) - k[Thresh]);
            o[CompO] = comp * std::pow (10.f, (k[Makeup] - over * (1.f - 1.f / k[Ratio])) / 20.f);

            const float y = std::tanh (in (MainIn) * .5f) * k[Vol];
            l[s] += y; r[s] += y;
            scope[(size_t) pos].store (y, std::memory_order_relaxed); pos = (pos + 1) % kScope;
            for (int b = 0; b < NumOut; ++b) peak[b] = std::max (peak[b], std::abs (o[b]));
        }
        scopePos = pos; stepNow = step;
        for (int b = 0; b < NumOut; ++b) level[b] = std::min (1.f, peak[b]);
        for (int i = 0; i < 8; ++i) seqView[i] = seq[(size_t) i];
    }

private:
    static constexpr float kPi = 3.14159265358979f, kTwoPi = 2.f * kPi;
    static constexpr int kEvents = 128, kHeld = 128;
    struct Event { enum Type { On, Off, AllOff, Bend } type; int value; };
    struct Env
    {
        float v = 0; bool gate = false, attack = false;
        float next (bool g, float a, float d, float s, float r, float sr)
        {
            if (g && ! gate) attack = true;
            gate = g;
            if (! g) v += (0.f - v) * std::min (1.f, 5.f / (r * sr));
            else if (attack) { v += 1.f / (a * sr); if (v >= 1.f) { v = 1.f; attack = false; } }
            else v += (s - v) * std::min (1.f, 5.f / (d * sr));
            return v;
        }
    };

    void push (Event e)
    {
        const std::lock_guard<SpinLock> l (lock);
        if (numEvents < kEvents) events[(size_t) numEvents++] = e;
        else { events[0] = { Event::AllOff, 0 }; numEvents = 1; }   // Ueberlauf (Audio steht): lieber still als haengende Noten
    }
    void takeEvents()   // Audio-Thread wartet nie: ist der Lock belegt, kommen die Noten im naechsten Block
    {
        const std::unique_lock<SpinLock> l (lock, std::try_to_lock);
        if (! l.owns_lock()) return;
        for (int i = 0; i < numEvents; ++i) handle (events[(size_t) i]);
        numEvents = 0;
    }
    void handle (const Event& e)   // letzte Note gewinnt
    {
        auto release = [this] (int n) { numHeld = (int) (std::remove (held.begin(), held.begin() + numHeld, n) - held.begin()); };
        if (e.type == Event::On) { release (e.value); if (numHeld < kHeld) held[(size_t) numHeld++] = e.value; }
        else if (e.type == Event::Off) release (e.value);
        else if (e.type == Event::AllOff) numHeld = 0;
        else bend = (float) e.value / 8192.f / 6.f;
        if (numHeld > 0) note = held[(size_t) numHeld - 1];
    }

    float random() { seed2 = seed2 * 1664525u + 1013904223u; return (float) (seed2 >> 8) / 16777216.f; }
    static float frac (float x) { return x - std::floor (x); }
    static float freq (float semi, float oct) { return jlimit (.1f, 16000.f, 261.63f * std::exp2 (semi / 12.f + oct)); }
    static float blep (float t, float dt)
    {
        if (t < dt) { t /= dt; return t + t - t * t - 1.f; }
        if (t > 1.f - dt) { t = (t - 1.f) / dt; return t * t + t + t + 1.f; }
        return 0.f;
    }
    static float square (float ph, float dt, float pw) { return (ph < pw ? 1.f : -1.f) + blep (ph, dt) - blep (frac (ph + 1.f - pw), dt); }
    float filter (float x, float g, float k)   // 24-dB-Ladder mit Saettigung
    {
        const float G = g / (1.f + g), S = G * G * G * z[0] + G * G * z[1] + G * z[2] + z[3];
        float v = std::tanh ((x - k * S / (1.f + g)) / (1.f + k * G * G * G * G));
        for (auto& st : z) { const float d = (v - st) * G, y = d + st; st = y + d; v = y; }
        if (! std::isfinite (v)) { for (auto& st : z) st = 0; return 0.f; }
        return v;
    }

    float sr = 48000, o[NumOut] {}, z[4] {}, ph1 = 0, ph2 = 0, lfo = 0, bend = 0;
    float phsZ[4] {}, phsLfo = 0, phsLast = 0, seqPh = 0;
    int note = 60, w = 0, step = 0, numHeld = 0, numEvents = 0; uint32_t seed = 1, seed2 = 7;
    std::array<float, 8> seq { 0.f, .4f, .2f, .8f, 0.f, .6f, .2f, .9f };
    std::array<int, kHeld> held {}; std::array<Event, kEvents> events {};
    SpinLock lock; Env env[2]; std::vector<float> dly;
    bool shGate = false, divGate = false; float shTarget = 0, shVal = 0, phSub = 0, distLp = 0, lfo2 = 0, choLfo = 0, compEnv = 0, revLp[4] {};
    int divCount = -1, revPos[6] {}, choW = 0; std::vector<float> rev[6], cho;
};
}
}
