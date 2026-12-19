// randomizer_dsp.h - Randomizer sound engines, voices and effects. Everything here is allocation free on the audio thread;
// the only buffers (delay, reverb) are sized in prepare(). The pluck string lives inside each voice.
//
// SPDX-License-Identifier: MIT
#ifndef RANDOMIZER_DSP_H
#define RANDOMIZER_DSP_H

#include "randomizer_params.h"
#include "dsp/math.h"

#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace dz {

using mpc::dsp::kPi;
using mpc::dsp::fastTanh;

// ---- shared tables and helpers -----------------------------------------------------------------------------
constexpr int kSinSize = 4096;
inline float* sinTable() { static float t[kSinSize + 1]; return t; }
inline void initGrainSource();
inline void initTables()
{
    float* t = sinTable();
    for (int i = 0; i <= kSinSize; ++i) t[i] = (float)std::sin(2.0 * 3.14159265358979 * (double)i / kSinSize);
    initGrainSource();
}
// sine of a phase in cycles (any value; wrapped)
inline float sinp(float ph)
{
    ph -= std::floor(ph);
    const float x = ph * (float)kSinSize;
    const int i = (int)x;
    const float f = x - (float)i;
    const float* t = sinTable();
    return t[i] + f * (t[i + 1] - t[i]);
}
inline float wrap01(float p) { return p - std::floor(p); }

// ---- the Granular engine's source ---------------------------------------------------------------------------
// One shared, seamlessly looping "recording" the grains read from: 65536 samples at a nominal 48 kHz (1.37 s) of a
// harmonic tone whose spectrum travels round a circle of four colours as the position moves (soft flute/choir ->
// "ah" vowel -> bright reed -> glassy organ -> back), each partial gently wobbling, with a little air in it. The
// fundamental is 179 cycles per loop (131.1 Hz, near C3), so every partial and wobble is a whole number of cycles
// and the loop has no seam. Built once, in the constructor (initTables), never on the audio thread.
constexpr int kGrainSrcSize = 65536;
constexpr float kGrainSrcRate = 48000.0f;
constexpr float kGrainSrcF0 = kGrainSrcRate * 179.0f / (float)kGrainSrcSize;   // 131.10 Hz
inline float* grainSource() { static float t[kGrainSrcSize]; return t; }
inline void initGrainSource()
{
    static bool done = false;
    if (done) return;
    float* t = grainSource();
    constexpr int kH = 40;
    // formant bumps for the vowel colour (Hz, width Hz, gain)
    static const float kForm[3][3] = { { 730.0f, 160.0f, 1.0f }, { 1090.0f, 200.0f, 0.55f }, { 2440.0f, 300.0f, 0.3f } };
    float amp[4][kH];
    for (int k = 0; k < kH; ++k)
    {
        const float n = (float)(k + 1), hz = n * kGrainSrcF0;
        const float tilt = 1.0f / (1.0f + (n / 24.0f) * (n / 24.0f));          // soft top, so fast grains alias less
        amp[0][k] = tilt / (n * n);                                              // soft
        float v = 0.0f;
        for (const auto& f : kForm) { const float x = (hz - f[0]) / f[1]; v += f[2] * std::exp(-0.5f * x * x); }
        amp[1][k] = tilt * (0.15f / n + v);                                      // vowel
        amp[2][k] = tilt * ((k & 1) ? 0.55f : 1.0f) / n;                         // reed
        const int kk = k + 1;
        amp[3][k] = tilt * ((kk == 1 || kk == 2 || kk == 4 || kk == 6 || kk == 9 || kk == 12 || kk == 16) ? 0.7f / std::sqrt(n) : 0.0f);   // glass
    }
    uint32_t ns = 0x6A09E667u;
    float lpN = 0.0f, peak = 0.0f;
    for (int i = 0; i < kGrainSrcSize; ++i)
    {
        const float x = (float)i / (float)kGrainSrcSize;                         // 0..1 round the colour circle
        const float zx = x * 4.0f;
        const int z0 = (int)zx & 3, z1 = (z0 + 1) & 3;
        float fr = zx - std::floor(zx); fr = fr * fr * (3.0f - 2.0f * fr);
        const double ph0d = std::fmod((double)i * 179.0 / (double)kGrainSrcSize, 1.0);
        const float ph0 = (float)ph0d;
        float s = 0.0f;
        for (int k = 0; k < kH; ++k)
        {
            const float a = amp[z0][k] + fr * (amp[z1][k] - amp[z0][k]);
            if (a < 1e-5f) continue;
            // each partial wobbles at its own whole number of cycles per loop
            const float wob = 1.0f + 0.35f * std::sin(2.0f * 3.14159265f * (x * (float)(2 + (k * 5) % 7) + 0.137f * (float)k));
            s += a * wob * std::sin(2.0f * 3.14159265f * (ph0 * (float)(k + 1)));
        }
        ns ^= ns << 13; ns ^= ns >> 17; ns ^= ns << 5;
        lpN += 0.25f * (((float)(ns >> 8) * (1.0f / 8388608.0f) - 1.0f) - lpN);
        const float air = 0.5f + 0.5f * std::cos(2.0f * 3.14159265f * x * 2.0f);  // more air in the soft and reed colours
        t[i] = s + 0.05f * air * lpN;
        peak = std::max(peak, std::fabs(t[i]));
    }
    const float g = peak > 0.0f ? 0.9f / peak : 1.0f;
    for (int i = 0; i < kGrainSrcSize; ++i) t[i] *= g;
    done = true;
}
inline float blep(float t, float dt)
{
    if (t < dt) { t /= dt; return t + t - t * t - 1.0f; }
    if (t > 1.0f - dt) { t = (t - 1.0f) / dt; return t * t + t + t + 1.0f; }
    return 0.0f;
}
inline float clampf(float x, float lo, float hi) { return x < lo ? lo : (x > hi ? hi : x); }
inline float exp2f_fast(float x) { return std::exp2(x); }

inline uint32_t mix32(uint32_t h)
{
    h ^= h >> 16; h *= 0x7feb352dU; h ^= h >> 15; h *= 0x846ca68bU; h ^= h >> 16; return h;
}
inline float hashf(uint32_t a, uint32_t b, uint32_t c, uint32_t d)
{
    const uint32_t h = mix32(a * 0x9E3779B1U ^ mix32(b + 0x85EBCA77U) ^ mix32(c * 0xC2B2AE3DU + d * 0x27D4EB2FU));
    return (float)(h >> 8) * (1.0f / 16777216.0f);
}

struct Rng
{
    uint32_t s = 0x1234567u;
    uint32_t next() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
    float uni() { return (float)(next() >> 8) * (1.0f / 16777216.0f); }
    float bi() { return uni() * 2.0f - 1.0f; }
};

// Topology-preserving SVF, coefficients set per control chunk.
struct Svf
{
    float g = 0.1f, k = 1.4f, a1 = 0, a2 = 0, a3 = 0;
    float ic1 = 0, ic2 = 0;
    void set(float fc, float res, float sr)
    {
        fc = clampf(fc, 10.0f, 0.45f * sr);
        g = std::tan(kPi * fc / sr);
        k = 2.0f - 1.97f * clampf(res, 0.0f, 1.0f);
        a1 = 1.0f / (1.0f + g * (g + k)); a2 = g * a1; a3 = g * a2;
    }
    inline void run(float x, float& lp, float& bp, float& hp)
    {
        const float v3 = x - ic2;
        const float v1 = a1 * ic1 + a2 * v3;
        const float v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2.0f * v1 - ic1; ic2 = 2.0f * v2 - ic2;
        lp = v2; bp = v1; hp = x - k * v1 - v2;
    }
    void reset() { ic1 = ic2 = 0.0f; }
    void sanitize() { if (!std::isfinite(ic1) || !std::isfinite(ic2) || std::fabs(ic1) > 1e4f) reset(); }
};

// ---- voice ------------------------------------------------------------------------------------------------------
constexpr int kKsSize = 4096;
constexpr int kVoicesPerTrack = 4;
constexpr int kChunk = 32;

// What one control chunk tells a voice (computed by the plugin from parameters + modulation).
struct VoiceCtl
{
    int   engine = 0;
    int   ftype = 0;
    float timbre = 0.5f, color = 0.5f;
    float detune = 0.0f;          // cents
    float cutoff = 2000.0f;       // Hz, before envelope
    float reso = 0.2f;
    float fenv = 0.0f;            // octaves of envelope sweep (bipolar)
    float drive = 0.0f;           // 0..1
    float pitchMod = 0.0f;        // semitones
    float bend = 0.0f;            // semitones
    float gainL = 1.0f, gainR = 1.0f;
    float decayMs = 300.0f;       // for plucks/bells that ring on their own
    float sr = 48000.0f;
};

struct Voice
{
    bool  active = false;
    bool  released = false;
    int   live = -1;              // MIDI note when played from the keys, else -1
    long long gateLeft = 0;       // samples until release (sequenced notes); <0 = held
    float note = 60.0f, target = 60.0f, glideCoef = 0.0f;
    float vel = 1.0f, accent = 0.0f;
    float spread = 0.0f;          // chord-note pan offset
    uint32_t age = 0;
    // envelope
    int   stage = 0;              // 0 idle, 1 attack, 2 decay/sustain, 3 release
    float env = 0.0f, aInc = 0.01f, dCoef = 0.999f, sus = 0.5f, rCoef = 0.999f;
    float aux = 0.0f, auxCoef = 0.999f;   // fast decaying envelope: FM index, acid sweep, drum pitch, noise click
    // oscillators
    float ph[8] = {};
    float fbPrev = 0.0f;
    float bellEnv[4] = {}, bellCoef[4] = {};
    float holdVal = 0.0f; int holdCount = 0;
    // granular: up to kGrains overlapping grains, each a Hann-windowed read of the shared source
    static constexpr int kGrains = 6;
    bool  grOn[kGrains] = {};
    float grPos[kGrains] = {}, grMul[kGrains] = {}, grPh[kGrains] = {}, grDph[kGrains] = {}, grL[kGrains] = {}, grR[kGrains] = {};
    float grWait = 0.0f, grScan = 0.0f;
    float pink = 0.0f, brown = 0.0f;
    Rng   rng;
    // filters
    Svf   f1, f2, form[3];
    // pluck string
    float ks[kKsSize];
    int   ksW = 0;
    float ksLast = 0.0f;
    // gains, ramped across a chunk
    float gL = 0.0f, gR = 0.0f;
    float level = 0.0f;           // last chunk's envelope, for the envelope followers and stealing

    void noteOn(float n, float v, float acc, bool legato, float glideMs, float aMs, float dMs, float s, float rMs,
                int engine, float timbre, float color, float decayMs, float sr)
    {
        const bool wasActive = active && stage != 0;
        target = n;
        if (!wasActive || glideMs <= 0.0f) note = n;
        glideCoef = glideMs > 0.0f ? std::exp(-1.0f / (glideMs * 0.001f * sr / (float)kChunk)) : 0.0f;
        vel = v; accent = acc;
        active = true; released = false;
        if (!legato || !wasActive)
        {
            stage = 1;
            if (!wasActive)
            {
                env = 0.0f; level = 0.0f; f1.reset(); f2.reset(); for (auto& f : form) f.reset();
                for (bool& g : grOn) g = false;
                grScan = 0.0f;
            }
            aInc = 1.0f / std::max(1.0f, aMs * 0.001f * sr);
            dCoef = std::exp(-1.0f / std::max(1.0f, dMs * 0.001f * sr * 0.3f));
            sus = s;
            rCoef = std::exp(-1.0f / std::max(1.0f, rMs * 0.001f * sr * 0.3f));
            excite(engine, timbre, color, decayMs, sr);
        }
    }
    void release() { if (active && stage != 3) { stage = 3; released = true; } }

    void excite(int engine, float timbre, float color, float decayMs, float sr)
    {
        switch (engine)
        {
            case eFM:   aux = 1.0f; auxCoef = std::exp(-1.0f / (sr * (0.05f + 0.6f * (1.0f - timbre) * decayMs * 0.001f))); break;
            case eAcid: aux = 1.0f + accent; auxCoef = std::exp(-1.0f / (sr * (0.06f + 0.5f * color * color))); break;
            case eDrum: aux = 1.0f; auxCoef = std::exp(-1.0f / (sr * (0.012f + 0.08f * (1.0f - timbre)))); ph[0] = 0.0f; break;
            case eNoise: aux = 1.0f; auxCoef = std::exp(-1.0f / (sr * 0.02f)); break;
            case eGranular: grWait = 0.0f; aux = 1.0f; auxCoef = std::exp(-1.0f / (sr * 0.05f)); break;   // first grain at once
            case eBell:
            {
                aux = 1.0f; auxCoef = std::exp(-1.0f / (sr * 0.004f));
                for (int k = 0; k < 4; ++k)
                {
                    const float t60 = std::max(0.05f, decayMs * 0.0025f / (1.0f + 1.2f * (float)k));
                    bellEnv[k] = 1.0f; bellCoef[k] = std::exp(-6.9f / (t60 * sr));
                }
                break;
            }
            case ePluck:
            {
                // fill the string with a burst of noise, darker for a low Color (a soft pick)
                const float a = 0.15f + 0.85f * color;
                float lp = 0.0f;
                for (int i = 0; i < kKsSize; ++i) { lp += a * (rng.bi() - lp); ks[i] = lp * (0.6f + 0.4f * (1.0f - a)) * 1.6f; }
                ksLast = 0.0f;
                break;
            }
            default: aux = 1.0f; auxCoef = std::exp(-1.0f / (sr * 0.05f)); break;
        }
    }

    // Render one chunk (len <= kChunk) of this voice, adding into outL/outR. Returns false when it fell silent.
    bool render(const VoiceCtl& c, float* outL, float* outR, int len)
    {
        const float sr = c.sr;
        if (glideCoef > 0.0f) note = target + (note - target) * glideCoef; else note = target;
        const float n = note + c.pitchMod + c.bend;
        const float f = 440.0f * exp2f_fast((n - 69.0f) * (1.0f / 12.0f));
        const float dt = clampf(f / sr, 1e-6f, 0.45f);
        const float T = clampf(c.timbre, 0.0f, 1.0f), C = clampf(c.color, 0.0f, 1.0f);

        // filter for this chunk: the envelope sweeps it (acid has its own sweep)
        float sweep = c.fenv * env;
        if (c.engine == eAcid) sweep += aux * (0.5f + 4.0f * T) * (1.0f + accent);
        // half key-tracking around C3, so high notes are not muffled by a cutoff set for low ones
        const float fc = c.cutoff * exp2f_fast(clampf(sweep + (n - 60.0f) * (1.0f / 24.0f), -8.0f, 8.0f));
        const bool filt = c.ftype != ftOff || c.engine == eAcid;
        if (filt)
        {
            if (c.engine == eAcid) { f1.set(fc, 0.15f, sr); f2.set(fc, clampf(c.reso * 0.98f + 0.25f * accent, 0.0f, 0.985f), sr); }
            else f1.set(fc, c.reso * 0.97f, sr);
        }
        if (c.engine == eSpeech) setFormants(T, C, sr);
        if (c.engine == eNoise && T > 0.01f) form[0].set(f, 0.75f + 0.24f * T, sr);

        if ((c.engine == eSuperSaw || c.engine == eGranular) && c.ftype != ftOff) f2.set(fc, c.reso * 0.97f, sr);
        // granular, per chunk: Timbre = grain size (160 ms smooth cloud .. 17 ms buzzy, sparser, wider scatter),
        // Color = where in the source (its colour circle); Detune = random pitch spread of each grain (cents);
        // the position drifts slowly forward while a note holds, so long notes evolve.
        float grInc = 0.0f, grLen = 1.0f, grGap = 1.0f, grCentre = 0.0f, grSpray = 0.0f, grNorm = 1.0f, grSpread = 0.0f, grOct = 0.0f;
        if (c.engine == eGranular)
        {
            grInc = std::min(8.0f, f / kGrainSrcF0 * (kGrainSrcRate / sr));   // above ~C6 the grains stop rising
            grLen = sr * 0.16f * exp2f_fast(-3.2f * T);
            const float overlap = 3.0f - 1.4f * T;
            grGap = grLen / overlap;
            grNorm = 2.4f / std::sqrt(overlap);     // Hann grains sum quietly: level-matched to Subtract / SuperSaw
            grScan += (float)len * (0.04f + 0.10f * T) * (float)kGrainSrcSize / sr;
            if (grScan >= (float)kGrainSrcSize) grScan -= (float)kGrainSrcSize;
            grCentre = C * (float)kGrainSrcSize + grScan;
            grSpray = (0.01f + 0.10f * T) * (float)kGrainSrcSize;
            grSpread = c.detune * (1.0f / 1731.0f);                // cents -> ratio offset (small-angle 2^(c/1200))
            grOct = T > 0.5f ? (T - 0.5f) * 0.4f : 0.0f;          // short grains sometimes sparkle an octave up
        }
        // per-chunk constants (no transcendental functions inside the sample loop)
        const float dt2 = clampf(dt * exp2f_cached(c.detune), 1e-6f, 0.45f);
        const float chipLevels = exp2f_fast(7.0f - T * 5.0f);
        float drumDt = dt;
        if (c.engine == eDrum)
        {
            const float a0 = aux * std::pow(auxCoef, (float)len * 0.5f);
            drumDt = clampf(dt * exp2f_fast((6.0f + 42.0f * T) * a0 * a0 * (1.0f / 12.0f)), 0.0f, 0.45f);
        }
        if (c.engine == eAdditive && C > 0.5f)
        {
            const float stretch = (C - 0.5f) * 0.06f;
            rotN_ = 0;
            for (int k = 0; k < 8; ++k)
            {
                const float ratio = (float)(k + 1) * (1.0f + stretch * (float)k);
                if (dt * ratio >= 0.45f) break;
                rs_[k] = sinp(dt * ratio); rc_[k] = sinp(dt * ratio + 0.25f);
                const float m2 = rre_[k] * rre_[k] + rim_[k] * rim_[k];
                if (m2 < 0.25f || m2 > 4.0f || !std::isfinite(m2)) { rre_[k] = 1.0f; rim_[k] = 0.0f; }
                else { const float g = 1.5f - 0.5f * m2; rre_[k] *= g; rim_[k] *= g; }   // keep them on the unit circle
                rotN_ = k + 1;
            }
        }
        const float drv = 1.0f + c.drive * 6.0f;
        const float drvNorm = c.drive > 0.001f ? 1.0f / fastTanh(drv) : 1.0f;

        // amplitude ramp across the chunk
        const float velG = vel * (0.55f + 0.45f * vel) * (1.0f + 0.35f * accent);
        float peak = 0.0f;
        const float tL0 = gL, tR0 = gR;
        const float tL1 = c.gainL * velG, tR1 = c.gainR * velG;
        const float inv = 1.0f / (float)len;

        // stereo engines write their own L/R; the rest are mono
        for (int i = 0; i < len; ++i)
        {
            // envelope
            switch (stage)
            {
                case 1: env += aInc; if (env >= 1.0f) { env = 1.0f; stage = 2; } break;
                case 2: env = sus + (env - sus) * dCoef; break;
                case 3: env *= rCoef; break;
                default: env = 0.0f; break;
            }
            aux *= auxCoef;

            float sL = 0.0f, sR = 0.0f;
            float s = 0.0f;
            bool stereo = false;
            switch (c.engine)
            {
                case eSubtract:
                {
                    float p0 = ph[0], p1 = ph[1];
                    const float saw = 2.0f * p0 - 1.0f - blep(p0, dt);
                    const float pw = 0.5f - 0.42f * C;
                    float pul = (p1 < pw ? 1.0f : -1.0f) + blep(p1, dt2) - blep(wrap01(p1 - pw + 1.0f), dt2);
                    const float sub = sinp(ph[2]);
                    s = (1.0f - T) * saw + T * pul + C * 0.6f * sub;
                    ph[0] = wrap01(p0 + dt); ph[1] = wrap01(p1 + dt2); ph[2] = wrap01(ph[2] + dt * 0.5f);
                    s *= 0.55f;
                    break;
                }
                case eFM:
                {
                    static const float kRatio[] = { 0.5f, 1.0f, 1.0f, 2.0f, 2.0f, 3.0f, 3.5f, 4.0f, 5.0f, 6.0f, 7.0f, 1.414f };
                    const float ratio = kRatio[(int)(C * 11.0f + 0.5f)];
                    const float index = (T * 5.0f) * (0.25f + 0.75f * aux) + 1.5f * accent * aux;
                    const float m = sinp(ph[1] + 0.12f * T * fbPrev);
                    fbPrev = m;
                    s = sinp(ph[0] + index * m * 0.16f);
                    ph[0] = wrap01(ph[0] + dt); ph[1] = wrap01(ph[1] + dt * ratio);
                    s *= 0.6f;
                    break;
                }
                case eAcid:
                {
                    const float p0 = ph[0];
                    if (C < 0.5f) s = 2.0f * p0 - 1.0f - blep(p0, dt);
                    else s = (p0 < 0.5f ? 1.0f : -1.0f) + blep(p0, dt) - blep(wrap01(p0 + 0.5f), dt);
                    ph[0] = wrap01(p0 + dt);
                    s *= 0.6f;
                    break;
                }
                case eNoise:
                {
                    const float w = rng.bi();
                    pink = 0.97f * pink + 0.03f * w * 3.0f;
                    brown = 0.995f * brown + 0.02f * w;
                    float nz = w * (1.0f - C) + (C < 0.5f ? pink : brown * 4.0f) * C;
                    if (T > 0.01f)
                    {
                        float lp, bp, hp; form[0].run(nz, lp, bp, hp);
                        nz = nz * (1.0f - T) + bp * T * 2.5f;
                    }
                    s = nz * (0.5f + 0.5f * aux) * 0.5f;
                    break;
                }
                case eSpeech:
                {
                    const float p0 = ph[0];
                    float src = 2.0f * p0 - 1.0f - blep(p0, dt);
                    src = src * 0.8f + rng.bi() * (0.08f + 0.35f * C * C);
                    ph[0] = wrap01(p0 + dt * (1.0f + 0.004f * sinp(ph[1])));
                    ph[1] = wrap01(ph[1] + 5.3f / sr);
                    float lp, bp, hp, acc = 0.0f;
                    form[0].run(src, lp, bp, hp); acc += bp * 1.0f;
                    form[1].run(src, lp, bp, hp); acc += bp * 0.7f;
                    form[2].run(src, lp, bp, hp); acc += bp * 0.4f;
                    s = acc * 1.1f;
                    break;
                }
                case ePluck:
                {
                    // Karplus-Strong: a delay of one period with a damping lowpass in the loop
                    const float D = clampf(sr / f - 0.5f, 2.0f, (float)(kKsSize - 4));
                    float rp = (float)ksW - D;
                    if (rp < 0.0f) rp += (float)kKsSize;
                    const int i0 = (int)rp;
                    const float fr = rp - (float)i0;
                    const float y = ks[i0 & (kKsSize - 1)] + fr * (ks[(i0 + 1) & (kKsSize - 1)] - ks[i0 & (kKsSize - 1)]);
                    const float a = 0.25f + 0.75f * T;
                    const float filtered = ksLast + a * (y - ksLast);
                    ksLast = filtered;
                    const float t60 = std::max(0.08f, c.decayMs * 0.004f);
                    const float fb = std::exp(-6.9f / (t60 * f));
                    ks[ksW] = filtered * fb;
                    ksW = (ksW + 1) & (kKsSize - 1);
                    s = y * 0.8f;
                    break;
                }
                case eSuperSaw:
                {
                    static const float kOff[5] = { -1.0f, -0.42f, 0.0f, 0.47f, 1.0f };
                    const float spreadSt = 0.03f + 0.5f * T * T;
                    float l = 0.0f, r = 0.0f;
                    for (int k = 0; k < 5; ++k)
                    {
                        const float dk = dt * (1.0f + kOff[k] * spreadSt * 0.0578f);
                        const float p = ph[k];
                        const float v = 2.0f * p - 1.0f - blep(p, dk);
                        ph[k] = wrap01(p + dk);
                        const float g = k == 2 ? 1.0f - 0.6f * C : 0.5f + 0.5f * C;
                        if (k < 2) l += v * g; else if (k > 2) r += v * g; else { l += v * g * 0.7f; r += v * g * 0.7f; }
                    }
                    sL = l * 0.32f; sR = r * 0.32f; stereo = true;
                    break;
                }
                case eAdditive:
                {
                    float acc = 0.0f, norm = 0.0f;
                    if (C <= 0.5f)
                    {
                        // harmonic partials: sin(k x) by the Chebyshev recurrence, two table lookups per sample
                        const float s1 = sinp(ph[0]), c1 = sinp(ph[0] + 0.25f);
                        const float twoC = 2.0f * c1;
                        float sPrev = 0.0f, sK = s1;
                        const int kmax = std::min(8, (int)(0.45f / dt));
                        for (int k = 0; k < kmax; ++k)
                        {
                            acc += addAmp_[k] * sK;
                            norm += addAmp_[k];
                            const float sNext = twoC * sK - sPrev;
                            sPrev = sK; sK = sNext;
                        }
                        ph[0] = wrap01(ph[0] + dt);
                    }
                    else
                    {
                        // stretched (bell-like) partials: rotating phasors, the step set once a chunk
                        for (int k = 0; k < rotN_; ++k)
                        {
                            const float re = rre_[k] * rc_[k] - rim_[k] * rs_[k];
                            rim_[k] = rre_[k] * rs_[k] + rim_[k] * rc_[k];
                            rre_[k] = re;
                            acc += addAmp_[k] * rim_[k];
                            norm += addAmp_[k];
                        }
                    }
                    s = norm > 0.0f ? acc / norm * 0.7f : 0.0f;
                    break;
                }
                case eFold:
                {
                    const float x = sinp(ph[0]) * (1.0f + T * 5.0f) + (C - 0.5f) * 1.6f + 0.3f * C * sinp(ph[0] * 2.0f);
                    s = sinp(x * 0.25f) * 0.55f;
                    ph[0] = wrap01(ph[0] + dt);
                    break;
                }
                case eDrum:
                {
                    const float body = sinp(ph[0]);
                    ph[0] = wrap01(ph[0] + drumDt);
                    const float clickEnv = aux * aux * aux;
                    s = body * 0.8f + rng.bi() * C * 0.6f * clickEnv;
                    break;
                }
                case eChip:
                {
                    if (holdCount <= 0)
                    {
                        const float p = ph[0];
                        float v;
                        if (C < 0.25f) v = p < 0.125f ? 1.0f : -1.0f;
                        else if (C < 0.5f) v = p < 0.25f ? 1.0f : -1.0f;
                        else if (C < 0.75f) v = p < 0.5f ? 1.0f : -1.0f;
                        else { v = p < 0.5f ? 4.0f * p - 1.0f : 3.0f - 4.0f * p; v = std::floor(v * 7.5f) / 7.5f; }
                        holdVal = std::floor(v * chipLevels) / chipLevels;   // 2^(7..2) levels
                        holdCount = 1 + (int)(T * T * 14.0f);
                    }
                    ph[0] = wrap01(ph[0] + dt);
                    --holdCount;
                    s = holdVal * 0.42f;
                    break;
                }
                case eGranular:
                {
                    grWait -= 1.0f;
                    if (grWait <= 0.0f)
                    {
                        grWait += grGap * (1.0f + 0.6f * T * rng.bi());
                        for (int g = 0; g < kGrains; ++g)
                        {
                            if (grOn[g]) continue;
                            float pos = grCentre + grSpray * rng.bi();
                            pos -= std::floor(pos / (float)kGrainSrcSize) * (float)kGrainSrcSize;
                            grPos[g] = pos;
                            grMul[g] = (1.0f + grSpread * rng.bi()) * (rng.uni() < grOct ? 2.0f : 1.0f);
                            grPh[g] = 0.0f;
                            grDph[g] = 1.0f / std::max(16.0f, grLen);
                            const float p = rng.bi() * 0.7f;
                            grL[g] = 1.0f - std::max(0.0f, p); grR[g] = 1.0f + std::min(0.0f, p);
                            grOn[g] = true;
                            break;
                        }
                    }
                    const float* src = grainSource();
                    float l = 0.0f, r = 0.0f;
                    for (int g = 0; g < kGrains; ++g)
                    {
                        if (!grOn[g]) continue;
                        const float w = sinp(grPh[g] * 0.5f);              // sin(pi ph)^2 = Hann
                        const int i0 = (int)grPos[g];
                        const float fr = grPos[g] - (float)i0;
                        const float a = src[i0 & (kGrainSrcSize - 1)], b = src[(i0 + 1) & (kGrainSrcSize - 1)];
                        const float y = (a + fr * (b - a)) * w * w;
                        l += y * grL[g]; r += y * grR[g];
                        grPos[g] += grInc * grMul[g];
                        if (grPos[g] >= (float)kGrainSrcSize) grPos[g] -= (float)kGrainSrcSize;
                        grPh[g] += grDph[g];
                        if (grPh[g] >= 1.0f) grOn[g] = false;
                    }
                    sL = l * grNorm; sR = r * grNorm; stereo = true;
                    break;
                }
                case eBell:
                default:
                {
                    static const float kR[4] = { 1.0f, 2.756f, 5.404f, 8.933f };
                    const float stretch = 0.6f + 0.8f * C;
                    const float amps[4] = { 1.0f, 0.2f + 0.6f * T, 0.45f * T, 0.3f * T };
                    float acc = 0.0f;
                    for (int k = 0; k < 4; ++k)
                    {
                        const float r = k == 0 ? 1.0f : 1.0f + (kR[k] - 1.0f) * stretch;
                        if (dt * r >= 0.45f) break;
                        acc += amps[k] * bellEnv[k] * sinp(ph[k]);
                        bellEnv[k] *= bellCoef[k];
                        ph[k] = wrap01(ph[k] + dt * r);
                    }
                    s = acc * 0.38f + rng.bi() * aux * 0.15f * T;
                    break;
                }
            }

            // filter (mono engines; the supersaw is filtered per side through the two filters)
            if (stereo)
            {
                if (c.ftype != ftOff)
                {
                    float lp, bp, hp;
                    f1.run(sL, lp, bp, hp); sL = pick(c.ftype, lp, bp, hp, sL);
                    f2.run(sR, lp, bp, hp); sR = pick(c.ftype, lp, bp, hp, sR);
                }
            }
            else if (filt)
            {
                float lp, bp, hp;
                if (c.engine == eAcid)
                {
                    s = fastTanh(s * 1.8f);
                    f1.run(s, lp, bp, hp); f2.run(lp, lp, bp, hp); s = lp * 1.3f;
                }
                else { f1.run(s, lp, bp, hp); s = pick(c.ftype, lp, bp, hp, s); }
            }
            if (c.drive > 0.001f)
            {
                if (stereo) { sL = fastTanh(sL * drv) * drvNorm; sR = fastTanh(sR * drv) * drvNorm; }
                else s = fastTanh(s * drv) * drvNorm;
            }
            const float t = (float)(i + 1) * inv;
            const float gl = tL0 + (tL1 - tL0) * t, gr = tR0 + (tR1 - tR0) * t;
            if (stereo) { outL[i] += sL * env * gl; outR[i] += sR * env * gr; }
            else { const float e = s * env; outL[i] += e * gl; outR[i] += e * gr; }
            peak = std::max(peak, env);
        }
        gL = tL1; gR = tR1;
        level = peak;
        f1.sanitize(); f2.sanitize(); for (auto& fm : form) fm.sanitize();
        if (!std::isfinite(ksLast)) { ksLast = 0.0f; std::memset(ks, 0, sizeof(ks)); }
        age++;
        if (stage == 3 && env < 1.0e-4f) { active = false; stage = 0; env = 0.0f; return false; }
        if (stage == 0) { active = false; return false; }
        return true;
    }

    float rre_[8] = { 1, 1, 1, 1, 1, 1, 1, 1 }, rim_[8] = {}, rc_[8] = {}, rs_[8] = {};
    int   rotN_ = 0;
    // the Additive engine's partial amplitudes, set per chunk by setAdditive()
    float addAmp_[8] = { 1, 0.5f, 0.33f, 0.25f, 0.2f, 0.16f, 0.14f, 0.12f };
    void setAdditive(float T, float C)
    {
        const float tilt = 0.4f + (1.0f - T) * 2.6f;
        for (int k = 0; k < 8; ++k)
        {
            const float nk = (float)(k + 1);
            float a = std::pow(nk, -tilt);
            if (C <= 0.5f && (k & 1)) a *= 1.0f - 2.0f * C;     // C 0 .. 0.5 removes the even partials (hollow)
            addAmp_[k] = a;
        }
    }

private:
    static float pick(int ft, float lp, float bp, float hp, float x)
    {
        switch (ft)
        {
            case ftLP: return lp;
            case ftBP: return bp * 1.6f;
            case ftHP: return hp;
            case ftNotch: return lp + hp;
            default: return x;
        }
    }
    // 2^(cents/1200), used with small, per-chunk-constant arguments
    static float exp2f_cached(float cents) { return exp2f_fast(cents * (1.0f / 1200.0f)); }

    void setFormants(float T, float C, float sr)
    {
        static const float kF[5][3] = { {730, 1090, 2440}, {530, 1840, 2480}, {270, 2290, 3010}, {570, 840, 2410}, {300, 870, 2240} };
        const float x = T * 4.0f;
        const int i = std::min(3, (int)x);
        const float fr = x - (float)i;
        const float shift = 0.8f + 0.5f * C;
        for (int k = 0; k < 3; ++k)
        {
            const float fq = (kF[i][k] + fr * (kF[i + 1][k] - kF[i][k])) * shift;
            form[k].set(fq, 0.88f, sr);
        }
    }
};

// ---- effects ----------------------------------------------------------------------------------------------------
struct DelayLineF
{
    std::vector<float> buf; int w = 0, size = 0;
    void prepare(int n) { size = 1; while (size < n) size <<= 1; buf.assign((size_t)size, 0.0f); w = 0; }
    void reset() { if (!buf.empty()) std::fill(buf.begin(), buf.end(), 0.0f); w = 0; }
    inline void write(float x) { buf[(size_t)w] = x; w = (w + 1) & (size - 1); }
    inline float read(float d) const
    {
        float rp = (float)w - d - 1.0f;
        while (rp < 0.0f) rp += (float)size;
        const int i = (int)rp; const float f = rp - (float)i;
        const float a = buf[(size_t)(i & (size - 1))], b = buf[(size_t)((i + 1) & (size - 1))];
        return a + f * (b - a);
    }
    inline float readInt(int d) const { return buf[(size_t)((w - d - 1) & (size - 1))]; }
};

// Stereo tempo delay: Width 0 = two straight echoes, 100 = full ping-pong.
struct StereoDelay
{
    DelayLineF l, r;
    float lpL = 0, lpR = 0, hpL = 0, hpR = 0;
    float time = 10000.0f, sr = 48000.0f;
    void prepare(float s) { sr = s; l.prepare((int)(4.2f * s)); r.prepare((int)(4.2f * s)); reset(); }
    void reset() { l.reset(); r.reset(); lpL = lpR = hpL = hpR = 0.0f; }
    inline void process(float inL, float inR, float target, float fb, float tone, float width, float& oL, float& oR)
    {
        time += (target - time) * 0.0005f;
        const float d = clampf(time, 16.0f, (float)l.size - 8.0f);
        const float el = l.read(d), er = r.read(d);
        const float a = 0.08f + 0.6f * tone;
        lpL += a * (el - lpL); lpR += a * (er - lpR);
        hpL += 0.01f * (lpL - hpL); hpR += 0.01f * (lpR - hpR);
        const float yl = lpL - hpL, yr = lpR - hpR;
        const float mono = 0.5f * (inL + inR);
        // ping-pong: left line gets the input, each side feeds the other
        const float inLw = width * mono + (1.0f - width) * inL;
        const float inRw = (1.0f - width) * inR;
        l.write(fastTanh(inLw + fb * (width * yr + (1.0f - width) * yl)));
        r.write(fastTanh(inRw + fb * (width * yl + (1.0f - width) * yr)));
        oL = el; oR = er;
    }
};

// 4-line feedback delay network with input diffusion and slow modulation.
struct Reverb
{
    DelayLineF line[4], ap[4];
    int len[4] = {}, apLen[4] = {};
    float damp[4] = {};
    float modPh = 0.0f, sr = 48000.0f;
    void prepare(float s)
    {
        sr = s;
        static const int kBase[4] = { 2203, 2719, 3187, 3659 };
        static const int kAp[4] = { 142, 379, 277, 211 };
        const float k = s / 44100.0f;
        for (int i = 0; i < 4; ++i)
        {
            len[i] = (int)(kBase[i] * k); line[i].prepare(len[i] + 64);
            apLen[i] = (int)(kAp[i] * k); ap[i].prepare(apLen[i] + 4);
        }
        reset();
    }
    void reset() { for (auto& d : line) d.reset(); for (auto& a : ap) a.reset(); for (float& d : damp) d = 0.0f; modPh = 0.0f; }
    // size 0..1 -> decay 0.4 .. 14 s; tone 0..1 dark..bright; mod 0..1
    inline void process(float in, float size, float tone, float mod, float& oL, float& oR, float fbCache[4], float dampA)
    {
        float x = in;
        for (int k = 0; k < 4; ++k)
        {
            const float d = ap[k].readInt(apLen[k]);
            const float w = x + 0.6f * d;
            ap[k].write(w);
            x = d - 0.6f * w;
        }
        modPh += 0.37f / sr; if (modPh >= 1.0f) modPh -= 1.0f;
        const float m0 = sinp(modPh) * mod * 14.0f, m1 = sinp(modPh + 0.31f) * mod * 11.0f;
        float y[4];
        y[0] = line[0].read((float)len[0] - 20.0f + m0);
        y[1] = line[1].readInt(len[1]);
        y[2] = line[2].read((float)len[2] - 20.0f + m1);
        y[3] = line[3].readInt(len[3]);
        for (int i = 0; i < 4; ++i) { damp[i] += dampA * (y[i] - damp[i]); }
        const float s = 0.5f * (damp[0] + damp[1] + damp[2] + damp[3]);
        for (int i = 0; i < 4; ++i)
        {
            const float fbv = (damp[i] - s) * fbCache[i];
            line[i].write(fbv + (i & 1 ? -x : x) * 0.5f);
        }
        (void)size; (void)tone;
        oL = y[0] - y[2] * 0.6f + y[1] * 0.3f;
        oR = y[1] - y[3] * 0.6f + y[2] * 0.3f;
    }
    void feedbacks(float size, float out[4]) const
    {
        const float t60 = 0.4f + 13.6f * size * size;
        for (int i = 0; i < 4; ++i) out[i] = std::pow(10.0f, -3.0f * (float)len[i] / (t60 * sr));
    }
};

} // namespace dz

#endif
