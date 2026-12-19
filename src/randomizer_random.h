// randomizer_random.h - Roll: turns an idea number (a 32-bit seed) plus a Style into a whole patch.
//
// The RND idea, made steerable: every roll picks how many tracks play, gives each a role (bass, lead, pad, perc,
// arp, texture), then draws each role's engine, sound, envelope and sequence from ranges that suit that role and
// the chosen Style. The same idea number with the same Style and the same Keep locks always gives the same patch,
// which is what Recall relies on. All values written are plain parameter values.
//
// SPDX-License-Identifier: MIT
#ifndef RANDOMIZER_RANDOM_H
#define RANDOMIZER_RANDOM_H

#include "randomizer_params.h"
#include "randomizer_dsp.h"

#include <cmath>

namespace dz {

enum Role { rBass = 0, rLead, rPad, rPerc, rArp, rTexture, kNumRoles };

// lock bits
enum Lock { lkKey = 1, lkTempo = 2, lkType = 4, lkFx = 8, lkMix = 16 };

struct StyleDef
{
    float engMul[kNumEngines];
    float roleW[kNumRoles];
    float tempoLo, tempoHi;
    float cutoffBias;     // octaves
    float revBias, dlyBias;
    float density;        // multiplies hit counts
    float chaos;          // 0..1: modulation, ratchets, evolve, odd values
    float typeW[3];       // Loop, Drone, Jingle
    int   scales[12];     // preferred scales, -1 terminated; empty (first -1) = any
    float slide;          // extra slide probability (acid)
    float envMul;         // multiplies envelope times
};

//                                   Sub  FM  Acid Noi  Spc  Plk  Saw  Add  Fold Drum Chip Bell Gran
static const StyleDef kStyles[kNumStyles] = {
    /* Any     */ { { 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1 }, { 1.0f, 1.0f, 0.8f, 1.0f, 0.8f, 0.5f }, 80, 140, 0.0f, 0.0f, 0.0f, 1.0f, 0.3f,
                    { 70, 15, 15 }, { -1 }, 0.0f, 1.0f },
    /* Chill   */ { { 1.2f, 0.8f, 0.2f, 0.5f, 1.2f, 2.0f, 0.8f, 1.6f, 0.4f, 0.6f, 0.4f, 1.8f, 1.4f }, { 1.0f, 1.0f, 1.2f, 0.6f, 0.8f, 0.6f }, 70, 100, -0.6f, 0.2f, 0.2f, 0.8f, 0.15f,
                    { 60, 30, 10 }, { 0, 4, 6, 8, 9, 5, -1 }, 0.0f, 1.3f },
    /* Dark    */ { { 1.4f, 1.6f, 0.8f, 1.2f, 1.2f, 0.6f, 0.8f, 0.8f, 1.8f, 1.0f, 0.4f, 1.0f, 1.4f }, { 1.2f, 0.8f, 1.0f, 0.8f, 0.6f, 1.0f }, 70, 125, -1.0f, 0.2f, 0.1f, 0.9f, 0.3f,
                    { 55, 35, 10 }, { 1, 7, 2, 10, 13, 14, 16, 18, -1 }, 0.0f, 1.2f },
    /* Bright  */ { { 1.0f, 1.4f, 0.4f, 0.6f, 0.8f, 2.0f, 1.4f, 1.0f, 0.6f, 0.8f, 1.8f, 1.8f, 0.8f }, { 0.9f, 1.2f, 0.8f, 0.8f, 1.2f, 0.4f }, 100, 150, 0.9f, 0.05f, 0.1f, 1.1f, 0.25f,
                    { 70, 10, 20 }, { 0, 8, 4, 9, 11, -1 }, 0.0f, 0.9f },
    /* Acid    */ { { 0.8f, 0.5f, 6.0f, 1.0f, 0.4f, 0.4f, 0.6f, 0.3f, 0.6f, 1.6f, 0.4f, 0.3f, 0.2f }, { 1.6f, 0.8f, 0.4f, 1.2f, 0.6f, 0.3f }, 118, 138, 0.0f, 0.0f, 0.15f, 1.1f, 0.35f,
                    { 85, 5, 10 }, { 1, 7, 6, 3, 5, -1 }, 0.3f, 0.8f },
    /* Perc    */ { { 0.5f, 1.4f, 0.4f, 2.0f, 0.6f, 0.8f, 0.3f, 0.4f, 0.8f, 2.6f, 1.4f, 1.0f, 0.6f }, { 0.8f, 0.5f, 0.3f, 2.6f, 0.6f, 0.4f }, 90, 140, 0.4f, -0.05f, 0.0f, 1.3f, 0.35f,
                    { 85, 0, 15 }, { -1 }, 0.0f, 0.8f },
    /* Ambient */ { { 0.8f, 0.8f, 0.1f, 1.2f, 1.2f, 1.0f, 2.0f, 2.2f, 0.6f, 0.2f, 0.2f, 1.8f, 2.4f }, { 0.6f, 0.6f, 2.0f, 0.2f, 0.6f, 1.8f }, 60, 90, -0.4f, 0.4f, 0.3f, 0.6f, 0.3f,
                    { 35, 55, 10 }, { 0, 8, 4, 6, 9, 11, 17, -1 }, 0.0f, 2.0f },
    /* Glitch  */ { { 0.6f, 1.6f, 0.8f, 1.6f, 1.0f, 0.8f, 0.4f, 0.6f, 1.8f, 1.6f, 2.4f, 0.8f, 2.0f }, { 0.8f, 1.0f, 0.4f, 1.6f, 1.4f, 0.8f }, 90, 170, 0.5f, 0.0f, 0.2f, 1.2f, 0.8f,
                    { 75, 5, 20 }, { -1 }, 0.1f, 0.6f },
    /* Pop     */ { { 1.6f, 1.0f, 0.4f, 0.8f, 0.6f, 1.8f, 1.6f, 0.8f, 0.4f, 1.2f, 1.0f, 1.4f, 0.6f }, { 1.4f, 1.4f, 1.0f, 1.0f, 1.0f, 0.2f }, 95, 125, 0.3f, 0.05f, 0.15f, 1.0f, 0.15f,
                    { 75, 5, 20 }, { 0, 1, 4, 5, 9, -1 }, 0.05f, 1.0f },
    /* Chaos   */ { { 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1 }, { 1, 1, 1, 1, 1, 1 }, 50, 200, 0.0f, 0.1f, 0.1f, 1.3f, 1.0f,
                    { 50, 25, 25 }, { -1 }, 0.2f, 1.0f },
};

//                                          Sub  FM  Acid Noi  Spc  Plk  Saw  Add  Fold Drum Chip Bell Gran
static const float kRoleEng[kNumRoles][kNumEngines] = {
    /* Bass    */ { 3.0f, 2.0f, 3.0f, 0.0f, 0.0f, 1.0f, 0.5f, 0.5f, 2.0f, 0.5f, 1.0f, 0.0f, 0.3f },
    /* Lead    */ { 2.0f, 3.0f, 1.0f, 0.0f, 2.0f, 3.0f, 1.0f, 1.0f, 1.0f, 0.0f, 2.0f, 1.0f, 1.0f },
    /* Pad     */ { 2.0f, 1.0f, 0.0f, 0.5f, 1.0f, 0.0f, 3.0f, 3.0f, 0.5f, 0.0f, 0.0f, 1.0f, 3.0f },
    /* Perc    */ { 0.0f, 1.0f, 0.0f, 4.0f, 0.0f, 0.5f, 0.0f, 0.0f, 0.0f, 4.0f, 1.0f, 0.5f, 0.5f },
    /* Arp     */ { 1.0f, 2.0f, 0.5f, 0.0f, 0.5f, 3.0f, 0.5f, 1.0f, 0.5f, 0.0f, 2.0f, 2.0f, 1.0f },
    /* Texture */ { 0.0f, 1.0f, 0.0f, 2.0f, 2.0f, 1.0f, 1.0f, 2.0f, 2.0f, 0.0f, 0.0f, 2.0f, 3.0f },
};

// Chance that an idea gets a "harmony" track: one switched-on lead / arp / texture (else pad) turned into a Poly
// chord part that is easy to hear (stabs at 1/4..1/8, quick attack, mid register, a little louder). Pads already
// play chords, but they are slow and quiet, so without this most ideas sounded monophonic.
//                                        Any   Chill Dark  Brigh Acid  Perc  Amb   Glit  Pop   Chaos
static const float kHarmonyP[kNumStyles] = { 0.35f, 0.45f, 0.35f, 0.40f, 0.15f, 0.10f, 0.40f, 0.20f, 0.50f, 0.35f };

class Roller
{
public:
    Roller(uint32_t seed, int style) : st_(kStyles[style < 0 || style >= kNumStyles ? 0 : style]),
                                       style_(style < 0 || style >= kNumStyles ? 0 : style)
    {
        r_.s = mix32(seed ^ 0xD1CE5u) | 1u;
        for (int i = 0; i < 4; ++i) r_.next();
    }

    // v: current plain values (kept where locked); writes the new patch into v.
    void roll(float* v, int locks, uint32_t seed)
    {
        const StyleDef& S = st_;
        v[kIdea] = (float)(seed % 100000u);

        // ---- globals ----
        if (!(locks & lkKey))
        {
            v[kTonic] = (float)ri(0, 11);
            int n = 0; while (n < 12 && S.scales[n] >= 0) ++n;
            v[kScale] = (float)(n > 0 ? S.scales[ri(0, n - 1)] : ri(0, kNumScales - 2));
            if (S.chaos > 0.9f && u() < 0.1f) v[kScale] = (float)(kNumScales - 1);
        }
        if (!(locks & lkTempo))
        {
            v[kBpm] = std::round(lerp(S.tempoLo, S.tempoHi, u()));
            v[kTimeMul] = 1.0f;
            v[kSwing] = u() < 0.5f ? 0.0f : std::round(lerp(5.0f, 45.0f, u()));
        }
        if (!(locks & lkType))
        {
            v[kType] = (float)pickW(S.typeW, 3);
            v[kJingleBars] = (float)ri(1, 4);
        }
        const int type = (int)v[kType];
        v[kEvolve] = std::round(u() < 0.4f ? 0.0f : lerp(3.0f, 20.0f + 50.0f * S.chaos, u()));
        v[kHumanize] = std::round(lerp(0.0f, 30.0f, u()));

        if (!(locks & lkFx))
        {
            static const float kDlyW[kNumDlyTimes] = { 0.5f, 0.6f, 1.0f, 1.6f, 1.0f, 0.8f, 0.3f };
            v[kDlyTime] = (float)pickW(kDlyW, kNumDlyTimes);
            v[kDlyFb] = std::round(lerp(15.0f, 70.0f, u()));
            v[kDlyTone] = std::round(lerp(20.0f, 85.0f, u()));
            v[kDlyMix] = std::round(clampf(lerp(5.0f, 35.0f, u()) + 100.0f * S.dlyBias, 0.0f, 80.0f));
            v[kDlyWidth] = std::round(lerp(30.0f, 100.0f, u()));
            v[kRevSize] = std::round(clampf(lerp(30.0f, 90.0f, u()) + 60.0f * S.revBias, 10.0f, 100.0f));
            v[kRevTone] = std::round(lerp(25.0f, 80.0f, u()));
            v[kRevMix] = std::round(clampf(lerp(10.0f, 40.0f, u()) + 100.0f * S.revBias, 0.0f, 90.0f));
            v[kRevMod] = std::round(lerp(0.0f, 80.0f, u()));
            v[kGlue] = std::round(lerp(15.0f, 60.0f, u()));
            v[kDrive] = std::round(lerp(0.0f, 30.0f + 40.0f * S.chaos, u()));
            v[kTilt] = std::round(lerp(-2.5f, 2.5f, u()) * 10.0f) * 0.1f;
            v[kWidth] = std::round(lerp(80.0f, 130.0f, u()));
        }
        v[kDriftRate] = std::round(std::exp(lerp(std::log(0.02f), std::log(0.8f), u())) * 1000.0f) * 0.001f;

        // ---- how many tracks, and their roles ----
        static const float kCountW[4] = { 0.06f, 0.22f, 0.36f, 0.36f };
        const int count = 1 + pickW(kCountW, 4);
        int roles[kTracks];
        float rw[kNumRoles];
        for (int k = 0; k < kNumRoles; ++k) rw[k] = S.roleW[k];
        if (type == ptDrone) { rw[rPerc] *= 0.05f; rw[rArp] *= 0.3f; rw[rPad] *= 2.0f; rw[rTexture] *= 2.0f; }
        bool haveBass = false;
        for (int t = 0; t < kTracks; ++t)
        {
            float w[kNumRoles];
            for (int k = 0; k < kNumRoles; ++k) w[k] = rw[k];
            if (haveBass) w[rBass] = 0.0f;
            roles[t] = pickW(w, kNumRoles);
            if (roles[t] == rBass) haveBass = true;
        }
        // which tracks play: shuffle an order and switch on the first `count`
        int order[kTracks] = { 0, 1, 2, 3 };
        for (int i = kTracks - 1; i > 0; --i) { const int j = ri(0, i); const int tmp = order[i]; order[i] = order[j]; order[j] = tmp; }
        bool on[kTracks] = {};
        for (int i = 0; i < count; ++i) on[order[i]] = true;

        int percTrack = -1;
        for (int t = 0; t < kTracks; ++t)
        {
            rollTrack(v, t, roles[t], on[t], type, locks);
            if (on[t] && roles[t] == rPerc && percTrack < 0) percTrack = t;
        }
        if (u() < kHarmonyP[style_]) harmonize(v, roles, on, order, type, locks);

        // ---- modulation matrix ----
        for (int m = 0; m < 4; ++m)
        {
            const int b = kMod1Src + 3 * m;
            if (u() < 0.25f + 0.45f * S.chaos)
            {
                v[b] = (float)ri(1, kNumModSrcs - 1);
                v[b + 1] = (float)ri(1, kNumModDsts - 1);
                const int dst = (int)v[b + 1];
                const bool pitch = dst >= 1 && dst < kModDstGlobal && (dst - 1) % 6 == 0;
                float a = lerp(10.0f, 70.0f, u());
                if (pitch && S.chaos < 0.9f) a = lerp(2.0f, 12.0f, u());
                v[b + 2] = std::round(u() < 0.5f ? -a : a);
            }
            else { v[b] = 0.0f; v[b + 1] = 0.0f; v[b + 2] = 0.0f; }
        }
        // a perc track often ducks the others (sidechain pump)
        if (percTrack >= 0 && u() < 0.35f)
        {
            int other = -1;
            for (int i = 0; i < kTracks; ++i) { const int t = order[i]; if (on[t] && t != percTrack && (roles[t] == rPad || roles[t] == rBass || roles[t] == rTexture)) { other = t; break; } }
            if (other >= 0)
            {
                v[kMod1Src] = (float)(msEnvA + percTrack);
                v[kMod1Dst] = (float)(1 + other * 6 + 4);      // <track> Level
                v[kMod1Amt] = std::round(-lerp(35.0f, 80.0f, u()));
            }
        }
    }

private:
    StyleDef st_;
    int style_ = 0;
    Rng r_;

    float u() { return r_.uni(); }
    int ri(int lo, int hi) { return lo + (int)(u() * (float)(hi - lo + 1) * 0.99999f); }
    static float lerp(float a, float b, float t) { return a + (b - a) * t; }
    float logr(float lo, float hi) { return std::exp(lerp(std::log(lo), std::log(hi), u())); }
    int pickW(const float* w, int n)
    {
        float sum = 0.0f;
        for (int i = 0; i < n; ++i) sum += std::max(0.0f, w[i]);
        if (sum <= 0.0f) return 0;
        float x = u() * sum;
        for (int i = 0; i < n; ++i) { x -= std::max(0.0f, w[i]); if (x < 0.0f) return i; }
        return n - 1;
    }
    template <int N> int pickL(const int (&vals)[N], const float (&w)[N]) { return vals[pickW(w, N)]; }

    void rollTrack(float* v, int t, int role, bool on, int type, int locks)
    {
        const StyleDef& S = st_;
        auto P = [&](int p) -> float& { return v[tp(t, p)]; };
        const float chaos = S.chaos;
        const bool drone = type == ptDrone;

        P(tOn) = on ? 1.0f : 0.0f;
        float ew[kNumEngines];
        for (int e = 0; e < kNumEngines; ++e) ew[e] = (chaos >= 1.0f ? 1.0f : kRoleEng[role][e]) * S.engMul[e];
        const int eng = pickW(ew, kNumEngines);
        P(tEngine) = (float)eng;

        // ---- mix ----
        static const float kLvLo[kNumRoles] = { 66, 55, 45, 58, 45, 35 }, kLvHi[kNumRoles] = { 84, 78, 68, 84, 68, 58 };
        if (!(locks & lkMix))
        {
            P(tLevel) = std::round(lerp(kLvLo[role], kLvHi[role], u()));
            const float panW = role == rBass ? 10.0f : (role == rPad ? 30.0f : 70.0f);
            P(tPan) = std::round(lerp(-panW, panW, u()));
        }

        // ---- pitch and voicing ----
        int oct = 0;
        switch (role)
        {
            case rBass: oct = u() < 0.6f ? -2 : -1; break;
            case rLead: oct = u() < 0.6f ? 0 : 1; break;
            case rPad: oct = u() < 0.5f ? -1 : 0; break;
            case rPerc: oct = eng == eDrum ? (u() < 0.6f ? -2 : -1) : ri(0, 1); break;
            case rArp: oct = ri(0, 1); break;
            default: oct = ri(-1, 1); break;
        }
        P(tOctave) = (float)oct;
        P(tTimbre) = std::round(100.0f * timbreFor(eng, role));
        P(tColor) = std::round(100.0f * u());
        P(tDetune) = std::round(eng == eGranular ? lerp(3.0f, 30.0f, u())
                                : (role == rPad || eng == eSuperSaw ? lerp(4.0f, 25.0f, u()) : lerp(0.0f, 10.0f, u())));
        const float monoP[kNumRoles] = { 0.85f, 0.5f, 0.0f, 0.1f, 0.35f, 0.3f };
        const bool mono = u() < monoP[role];
        P(tVoices) = mono ? 0.0f : 1.0f;
        int chord = 0;
        if (!mono)
        {
            if (role == rPad) { static const int c[] = { 1, 2, 3, 4 }; static const float w[] = { 1, 3, 2, 1.5f }; chord = pickL(c, w); }
            else if ((role == rLead || role == rArp || role == rTexture) && u() < 0.25f)
            { static const int c[] = { 1, 2, 4, 5 }; static const float w[] = { 2, 1.5f, 1, 1.5f }; chord = pickL(c, w); }
        }
        P(tChord) = (float)chord;
        P(tGlide) = mono && u() < 0.5f ? std::round(lerp(15.0f, 250.0f, u())) : 0.0f;

        // ---- filter ----
        static const float kFtW[5] = { 75, 10, 8, 4, 3 };
        static const float kFtWPerc[5] = { 35, 30, 30, 5, 0 };
        P(tFType) = (float)pickW(role == rPerc && eng == eNoise ? kFtWPerc : kFtW, 5);
        static const float kCutLo[kNumRoles] = { 250, 800, 700, 1500, 1000, 700 }, kCutHi[kNumRoles] = { 1800, 8000, 5000, 15000, 9000, 8000 };
        float cut = logr(kCutLo[role], kCutHi[role]) * std::exp2(S.cutoffBias);
        if (P(tFType) == (float)ftHP) cut = std::min(cut, 1500.0f) * 0.5f;
        P(tCutoff) = std::round(clampf(cut, 30.0f, 18000.0f));
        P(tReso) = std::round(eng == eAcid ? lerp(45.0f, 92.0f, u()) : lerp(0.0f, 55.0f + 25.0f * chaos, u()));
        float fenv = (role == rBass || eng == eAcid) ? lerp(0.8f, 4.0f, u()) : lerp(-1.0f, 3.0f, u());
        if (role == rPad || role == rTexture) fenv = lerp(0.0f, 1.5f, u());
        P(tFEnv) = std::round(fenv * 25.0f);          // % of 4 octaves
        P(tDrive) = std::round(lerp(0.0f, 25.0f + 50.0f * chaos + (eng == eAcid ? 30.0f : 0.0f), u()));

        // ---- envelope ----
        float a, d, s, r;
        switch (role)
        {
            case rPerc: a = logr(0.5f, 3.0f); d = logr(40.0f, 400.0f); s = 0.0f; r = logr(20.0f, 200.0f); break;
            case rBass: a = logr(1.0f, 10.0f); d = logr(80.0f, 600.0f); s = lerp(0.2f, 0.8f, u()); r = logr(30.0f, 300.0f); break;
            case rLead: a = logr(1.0f, 40.0f); d = logr(100.0f, 800.0f); s = lerp(0.3f, 0.9f, u()); r = logr(50.0f, 600.0f); break;
            case rPad: a = logr(150.0f, 2500.0f); d = logr(500.0f, 3000.0f); s = lerp(0.5f, 1.0f, u()); r = logr(600.0f, 4000.0f); break;
            case rArp: a = logr(0.5f, 10.0f); d = logr(60.0f, 500.0f); s = lerp(0.0f, 0.5f, u()); r = logr(50.0f, 500.0f); break;
            default: a = logr(50.0f, 3000.0f); d = logr(300.0f, 3000.0f); s = lerp(0.3f, 1.0f, u()); r = logr(500.0f, 5000.0f); break;
        }
        if (eng == ePluck || eng == eBell) { s = lerp(0.7f, 1.0f, u()); d = std::max(d, logr(300.0f, 2500.0f)); }
        if (eng == eDrum) { s = 0.0f; d = logr(80.0f, 700.0f); a = 0.5f; }
        a *= S.envMul; d *= S.envMul; r *= S.envMul;
        if (drone) { a = clampf(a * 2.0f, 200.0f, 2500.0f); r = std::max(r * 2.0f, 1500.0f); s = std::max(s, 0.6f); }
        P(tAttack) = clampf(std::round(a * 10.0f) * 0.1f, 0.5f, 3000.0f);
        P(tDecay) = clampf(std::round(d), 5.0f, 5000.0f);
        P(tSustain) = std::round(s * 100.0f);
        P(tRelease) = clampf(std::round(r), 5.0f, 8000.0f);

        // ---- LFO ----
        P(tLfoRate) = std::round(logr(0.05f, 8.0f) * 100.0f) * 0.01f;
        P(tLfoShape) = (float)ri(0, kNumLfoShapes - 1);
        static const float kLdW[kNumLfoDests] = { 15, 35, 20, 10, 10, 10 };
        const int ld = pickW(kLdW, kNumLfoDests);
        P(tLfoDest) = (float)ld;
        float depth = u() < 0.3f ? 0.0f : lerp(5.0f, 50.0f + 50.0f * chaos, u());
        if (ld == ldPitch && chaos < 0.9f) depth = std::min(depth, lerp(3.0f, 18.0f, u()));
        if (drone) depth = std::max(depth, lerp(15.0f, 50.0f, u()));
        P(tLfoDepth) = std::round(depth);

        // ---- sends ----
        static const float kRevHi[kNumRoles] = { 15, 45, 70, 30, 45, 80 }, kDlyHi[kNumRoles] = { 8, 50, 30, 25, 50, 50 };
        P(tRevSend) = std::round(lerp(0.0f, kRevHi[role], u()));
        P(tDlySend) = std::round(u() < 0.35f ? 0.0f : lerp(0.0f, kDlyHi[role], u()));

        // ---- sequence ----
        int steps;
        { static const int c[] = { 16, 8, 12, 32, 0 }; static const float w[] = { 40, 20, 10, 5, 25 }; steps = pickL(c, w); if (steps == 0) steps = ri(3, 15); }
        static const float kDenLo[kNumRoles] = { 0.2f, 0.2f, 0.06f, 0.3f, 0.6f, 0.05f }, kDenHi[kNumRoles] = { 0.5f, 0.5f, 0.25f, 0.75f, 1.0f, 0.3f };
        const int hits = std::max(1, std::min(steps, (int)std::lround(steps * lerp(kDenLo[role], kDenHi[role], u()) * S.density)));
        P(tSteps) = (float)steps;
        P(tHits) = (float)hits;
        P(tRotate) = (float)ri(0, steps - 1);
        int rate;
        switch (role)
        {
            case rBass: { static const int c[] = { 3, 5 }; static const float w[] = { 1, 2 }; rate = pickL(c, w); break; }
            case rLead: { static const int c[] = { 3, 5, 4, 6 }; static const float w[] = { 2, 3, 1, 0.6f }; rate = pickL(c, w); break; }
            case rPad: { static const int c[] = { 0, 1, 2 }; static const float w[] = { 1, 2, 1 }; rate = pickL(c, w); break; }
            case rPerc: { static const int c[] = { 5, 3, 7, 6 }; static const float w[] = { 4, 1, 0.5f + chaos, 0.4f }; rate = pickL(c, w); break; }
            case rArp: { static const int c[] = { 5, 6, 7, 4 }; static const float w[] = { 3, 1.5f, 0.8f, 1 }; rate = pickL(c, w); break; }
            default: { static const int c[] = { 1, 2, 0, 3 }; static const float w[] = { 2, 2, 1, 1 }; rate = pickL(c, w); break; }
        }
        P(tRate) = (float)rate;
        if (drone || rate <= 2) P(tRotate) = 0.0f;     // slow tracks and drones start on the downbeat
        P(tMelody) = (float)ri(0, 9999);
        static const int kRgLo[kNumRoles] = { 2, 4, 2, 1, 5, 3 }, kRgHi[kNumRoles] = { 7, 10, 6, 3, 14, 10 };
        P(tRange) = (float)ri(kRgLo[role], kRgHi[role]);
        int motion;
        switch (role)
        {
            case rBass: { static const int c[] = { mRoot, mWalk, mLeap }; static const float w[] = { 4, 2, 1 }; motion = pickL(c, w); break; }
            case rLead: { static const int c[] = { mWalk, mLeap, mPendulum, mRandom }; static const float w[] = { 3, 2, 1, 1 }; motion = pickL(c, w); break; }
            case rPad: { static const int c[] = { mWalk, mRoot, mLeap }; static const float w[] = { 2, 2, 1 }; motion = pickL(c, w); break; }
            case rPerc: { static const int c[] = { mRoot, mRandom, mLeap }; static const float w[] = { 3, 1, 1 }; motion = pickL(c, w); break; }
            case rArp: { static const int c[] = { mArpUp, mArpDown, mPendulum, mWalk }; static const float w[] = { 3, 2, 3, 1 }; motion = pickL(c, w); break; }
            default: { static const int c[] = { mLeap, mRandom, mWalk }; static const float w[] = { 2, 2, 1 }; motion = pickL(c, w); break; }
        }
        P(tMotion) = (float)motion;
        P(tChance) = std::round(role == rPerc ? lerp(70.0f, 100.0f, u()) : (u() < 0.6f ? 100.0f : lerp(50.0f, 95.0f, u())));
        static const float kGtLo[kNumRoles] = { 30, 30, 100, 10, 20, 80 }, kGtHi[kNumRoles] = { 90, 100, 200, 50, 70, 200 };
        P(tGate) = std::round(lerp(kGtLo[role], kGtHi[role], u()));
        float hold = (role == rPad || role == rTexture) ? lerp(30.0f, 80.0f, u()) : lerp(0.0f, 30.0f, u());
        if (drone) hold = lerp(60.0f, 100.0f, u());
        P(tHold) = std::round(hold);
        float slide = role == rBass ? lerp(0.0f, 30.0f, u()) : (role == rLead ? lerp(0.0f, 20.0f, u()) : lerp(0.0f, 8.0f, u()));
        if (eng == eAcid) slide += 100.0f * S.slide + lerp(5.0f, 25.0f, u());
        P(tSlide) = std::round(clampf(slide, 0.0f, 100.0f));
        P(tAccent) = std::round(lerp(0.0f, 50.0f, u()));
        P(tRatchet) = std::round(role == rPerc ? lerp(0.0f, 25.0f + 40.0f * chaos, u()) : lerp(0.0f, 8.0f * (1.0f + 3.0f * chaos), u()));
        P(tOctJump) = std::round(lerp(0.0f, 25.0f, u()));
        P(tVelocity) = std::round(lerp(60.0f, 100.0f, u()));
        P(tDegree) = (float)(role == rLead ? ri(0, 4) : (role == rArp ? ri(0, 2) : 0));
    }

    // Make one playing track a chord part you can hear (see kHarmonyP). Prefers a lead or arp, then a texture, then
    // a pad; skips Noise and Drum (chords mean nothing there) and drones get the pad treatment only.
    void harmonize(float* v, const int* roles, const bool* on, const int* order, int type, int locks)
    {
        const StyleDef& S = st_;
        static const int kPref[kNumRoles] = { 0, 3, 1, 0, 3, 2 };     // bass, lead, pad, perc, arp, texture
        int best = -1, bestScore = 0;
        for (int i = 0; i < kTracks; ++i)
        {
            const int t = order[i];
            const int eng = (int)v[tp(t, tEngine)];
            if (!on[t] || eng == eNoise || eng == eDrum) continue;
            int sc = kPref[roles[t]];
            if (type == ptDrone && roles[t] != rPad && roles[t] != rTexture) sc = 0;
            if (sc > bestScore) { bestScore = sc; best = t; }
        }
        if (best < 0) return;
        auto P = [&](int p) -> float& { return v[tp(best, p)]; };
        const int role = roles[best];
        P(tVoices) = 1.0f;
        P(tGlide) = 0.0f;
        { static const int c[] = { 1, 2, 3, 4, 5 }; static const float w[] = { 1, 3, 2.5f, 1.5f, 0.5f }; P(tChord) = (float)pickL(c, w); }
        if (!(locks & lkMix)) P(tLevel) = std::min(85.0f, P(tLevel) + 6.0f);
        if (role == rPad || role == rTexture || type == ptDrone)
        {
            // keep it a pad, but one that arrives in time and sits forward
            P(tAttack) = clampf(std::round(std::min(P(tAttack), logr(20.0f, 400.0f) * S.envMul) * 10.0f) * 0.1f, 0.5f, 3000.0f);
            if (P(tCutoff) < 1500.0f) P(tCutoff) = std::round(logr(1500.0f, 4000.0f));
            return;
        }
        // stabs: quick envelope, mid register, a steady chordal rhythm with small moves between chords
        P(tOctave) = std::min(P(tOctave), 0.0f);
        P(tAttack) = clampf(std::round(logr(0.5f, 8.0f) * 10.0f) * 0.1f, 0.5f, 3000.0f);
        P(tDecay) = clampf(std::round(logr(150.0f, 700.0f) * S.envMul), 5.0f, 5000.0f);
        P(tSustain) = std::round(lerp(20.0f, 60.0f, u()));
        P(tRelease) = clampf(std::round(logr(150.0f, 900.0f) * S.envMul), 5.0f, 8000.0f);
        { static const int c[] = { 2, 3, 1 }; static const float w[] = { 2, 3, 1 }; P(tRate) = (float)pickL(c, w); }
        P(tGate) = std::round(lerp(40.0f, 90.0f, u()));
        P(tRange) = (float)ri(2, 5);
        { static const int c[] = { mWalk, mRoot, mPendulum }; static const float w[] = { 3, 2, 1 }; P(tMotion) = (float)pickL(c, w); }
        P(tSlide) = 0.0f;
        P(tRatchet) = 0.0f;
        P(tDegree) = 0.0f;
        if (P(tCutoff) < 1200.0f) P(tCutoff) = std::round(logr(1200.0f, 5000.0f));
    }

    float timbreFor(int eng, int role)
    {
        switch (eng)
        {
            case eFM: return lerp(0.1f, 0.75f, u());
            case eSpeech: return u();
            case ePluck: return lerp(0.35f, 0.95f, u());
            case eNoise: return u() < 0.4f ? 0.0f : lerp(0.2f, 0.9f, u());
            case eDrum: return lerp(0.2f, 0.8f, u());
            case eChip: return u() < 0.5f ? lerp(0.0f, 0.3f, u()) : u();
            case eGranular: return role == rPerc ? lerp(0.6f, 1.0f, u()) : (role == rPad || role == rTexture ? lerp(0.0f, 0.55f, u()) : lerp(0.15f, 0.8f, u()));
            default: return u();
        }
    }
};

} // namespace dz

#endif
