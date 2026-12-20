// Randomizer - a one-button idea machine for the MPC, by GreasyCratez.
//
// Inspired by the idea of a one-button random-patch synth (roll, listen, keep or roll again), opened up: four
// tracks, thirteen sound engines, a Euclidean rhythm plus a seeded melody per track, a four-slot modulation
// matrix that can patch any track into any other, and a stereo delay and reverb on a glued master bus.
//
//   Roll / Mutate / Undo / Recall keys ──► Roller (Style + Keep locks) ──► every parameter (reported to the MPC)
//
//   clock (MPC tempo + song position, or Free BPM)
//        │
//        ▼
//   4 tracks: Euclid (Steps/Hits/Rotate, Rate) ─► melody table (Melody seed, Motion, Range, Degree, scale)
//        │      per-step dice: Chance, Hold, Slide, Accent, Ratchet, Oct Jump (fixed per loop) + Evolve (live)
//        ▼
//   voices (4 per track, Mono or Poly + Chord): engine (Timbre, Color) ─► SVF (type, cutoff, reso, env) ─► drive
//        │          ▲  track LFO (one destination)  ▲  mod matrix: LFO A-D, Drift 1-2, Random, Env A-D, Bar Ramp
//        ▼
//   track level/pan ─► Mixer strip (Off/LP/BP filter, Vol, Mix Pan; never rolled), then:
//   ──► dry bus ─────────────────────────────────────────────┐
//                  └──► Delay send ─► ping-pong tempo delay ─┬───────────────►(+)─► tilt ─► drive ─► glue ─► width
//                  └──► Reverb send ─► 4-line FDN reverb ◄───┘  (delay feeds the reverb a little)     ─► volume ─► out
//
// Playing it: Play = Transport runs the tracks while the MPC plays (locked to the song position) and auditions
// them while a key is held when stopped; Hold Key runs while a key is held; Latch toggles with each key; Always
// free-runs. Keys = Tonic: a key transposes the whole idea (C3 = as written). Keys = Play A..D: the keys play
// that track's instrument and its sequence stops (like the hardware's take-over channels); Play All plays every
// switched-on track from the keys with no sequences. Pitch bend: +-2 semitones; mod wheel and aftertouch open
// the filters.
//
// Saving: the whole idea lives in the parameters (the melodies are seeds, not stored notes), so the MPC's own
// preset save keeps everything. The plugin ships no presets: it starts at Init and everything else is rolled.
//
// Realtime notes: nothing is allocated in process(); the sequencer is integer work per step; filter, formant and
// envelope coefficients are computed per voice once per 32-sample chunk.
//
// SPDX-License-Identifier: MIT

#include "mpc_plugin.h"
#include "gc_preset_report.h"
#include "randomizer_params.h"
#include "randomizer_dsp.h"
#include "randomizer_random.h"
#include "dsp/svf.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

using namespace dz;

namespace {

constexpr int kVoices = kTracks * kVoicesPerTrack;
constexpr int kMaxEvents = 128;
constexpr int kHistory = 16;

struct Event
{
    long long time = 0;
    int   track = 0;
    int   n = 0;                  // notes in the chord
    float notes[4] = {};
    float vel = 1.0f, accent = 0.0f;
    long long dur = 0;
    bool  slide = false;
};

// One track's sequence, rebuilt whenever its sequence parameters change.
struct SeqTable
{
    int   key[14] = { -1 };
    bool  hit[32] = {};
    int   deg[32] = {};
    uint8_t flags[32] = {};       // 1 plays (Chance), 2 hold, 4 slide, 8 accent, 16 octave up, 32 octave down
    uint8_t ratchet[32] = {};     // 1..4
    uint8_t next[32] = {};        // steps to the next hit
};

std::vector<std::string> names(const char* const* a, int n) { return std::vector<std::string>(a, a + n); }

class Randomizer : public mpc::Plugin
{
public:
    Randomizer() : mpc::Plugin(makeInfo())
    {
        using namespace mpc;
        initTables();
        auto key = [&](const char* id, const char* nm) { Param p = boolParam(id, nm, false); p.automatable = false; addParam(p); };

        // ---- globals (order = randomizer_params.h) ----
        addParam(floatParam("volume", "Volume", -60.0f, 6.0f, -6.0f, "dB", 1));
        key("roll", "Randomize");
        key("mutate", "Mutate");
        key("undo", "Undo");
        key("recall", "Recall Idea");
        addParam(intParam("idea", "Idea #", 0, 99999, 0));
        addParam(choiceParam("style", "Style", names(kStyleNames, kNumStyles), 0));
        addParam(floatParam("mutate_amt", "Mutate Amt", 0.0f, 100.0f, 30.0f, "%", 0));
        addParam(boolParam("keep_key", "Keep Key", false));
        addParam(boolParam("keep_tempo", "Keep Tempo", false));
        addParam(boolParam("keep_type", "Keep Type", false));
        addParam(boolParam("keep_fx", "Keep FX", false));
        addParam(boolParam("keep_mix", "Keep Mix", false));
        addParam(choiceParam("type", "Patch Type", names(kTypeNames, 3), 0));
        addParam(choiceParam("tonic", "Tonic", names(kNoteNames, 12), 9));
        std::vector<std::string> sc; for (const ScaleDef& s : kScales) sc.push_back(s.name);
        addParam(choiceParam("scale", "Scale", sc, 5));
        addParam(choiceParam("play", "Play", names(kPlayNames, 4), 0));
        addParam(choiceParam("keys", "Keys", names(kKeysNames, 6), 0));
        addParam(choiceParam("tempo_src", "Tempo", names(kTempoSrcNames, 2), 0));
        addParam(floatParam("bpm", "Free BPM", 40.0f, 220.0f, 110.0f, "", 0));
        addParam(choiceParam("time_mul", "Time", names(kTimeMulNames, 3), 1));
        addParam(floatParam("swing", "Swing", 0.0f, 75.0f, 0.0f, "%", 0));
        addParam(floatParam("evolve", "Evolve", 0.0f, 100.0f, 10.0f, "%", 0));
        addParam(intParam("jingle_bars", "Jingle Bars", 1, 8, 2));
        addParam(floatParam("humanize", "Humanize", 0.0f, 100.0f, 10.0f, "%", 0));
        addParam(choiceParam("dly_time", "Delay Time", names(kDlyTimeNames, kNumDlyTimes), 3));
        addParam(floatParam("dly_fb", "Delay Fdbk", 0.0f, 95.0f, 35.0f, "%", 0));
        addParam(floatParam("dly_tone", "Delay Tone", 0.0f, 100.0f, 55.0f, "%", 0));
        addParam(floatParam("dly_mix", "Delay Mix", 0.0f, 100.0f, 20.0f, "%", 0));
        addParam(floatParam("dly_width", "Delay Width", 0.0f, 100.0f, 70.0f, "%", 0));
        addParam(floatParam("rev_size", "Rev Size", 0.0f, 100.0f, 55.0f, "%", 0));
        addParam(floatParam("rev_tone", "Rev Tone", 0.0f, 100.0f, 55.0f, "%", 0));
        addParam(floatParam("rev_mix", "Rev Mix", 0.0f, 100.0f, 25.0f, "%", 0));
        addParam(floatParam("rev_mod", "Rev Mod", 0.0f, 100.0f, 30.0f, "%", 0));
        addParam(floatParam("glue", "Glue", 0.0f, 100.0f, 30.0f, "%", 0));
        addParam(floatParam("drive", "Drive", 0.0f, 100.0f, 10.0f, "%", 0));
        addParam(floatParam("tilt", "Tilt", -6.0f, 6.0f, 0.0f, "dB", 1));
        addParam(floatParam("width", "Width", 0.0f, 150.0f, 100.0f, "%", 0));
        for (int m = 0; m < 4; ++m)
        {
            const std::string i = std::to_string(m + 1);
            addParam(choiceParam(("mod" + i + "_src").c_str(), ("Mod " + i + " Src").c_str(), names(kModSrcNames, kNumModSrcs), 0));
            addParam(choiceParam(("mod" + i + "_dst").c_str(), ("Mod " + i + " Dst").c_str(), names(kModDstNames, kNumModDsts), 0));
            addParam(floatParam(("mod" + i + "_amt").c_str(), ("Mod " + i + " Amt").c_str(), -100.0f, 100.0f, 0.0f, "%", 0));
        }
        addParam(logParam("drift_rate", "Drift Speed", 0.01f, 2.0f, 0.1f, "Hz", 2));

        // ---- tracks ----
        const char* lo[kTracks] = { "a", "b", "c", "d" };
        const char* up[kTracks] = { "A", "B", "C", "D" };
        for (int t = 0; t < kTracks; ++t)
        {
            auto id = [&](const char* s) { return std::string(lo[t]) + "_" + s; };
            auto nm = [&](const char* s) { return std::string(up[t]) + " " + s; };
            const float* d = kInit[t];
            addParam(boolParam(id("on").c_str(), nm("On").c_str(), d[tOn] > 0.5f));
            addParam(choiceParam(id("engine").c_str(), nm("Engine").c_str(), names(kEngineNames, kNumEngines), (int)d[tEngine]));
            addParam(floatParam(id("level").c_str(), nm("Level").c_str(), 0.0f, 100.0f, d[tLevel], "%", 0));
            addParam(floatParam(id("pan").c_str(), nm("Pan").c_str(), -100.0f, 100.0f, d[tPan], "", 0));
            addParam(intParam(id("octave").c_str(), nm("Octave").c_str(), -3, 3, (int)d[tOctave]));
            addParam(floatParam(id("timbre").c_str(), nm("Timbre").c_str(), 0.0f, 100.0f, d[tTimbre], "%", 0));
            addParam(floatParam(id("color").c_str(), nm("Color").c_str(), 0.0f, 100.0f, d[tColor], "%", 0));
            addParam(floatParam(id("detune").c_str(), nm("Detune").c_str(), 0.0f, 50.0f, d[tDetune], "ct", 0));
            addParam(choiceParam(id("voices").c_str(), nm("Voices").c_str(), names(kVoicesNames, 2), (int)d[tVoices]));
            addParam(choiceParam(id("chord").c_str(), nm("Chord").c_str(), names(kChordNames, kNumChords), (int)d[tChord]));
            addParam(floatParam(id("glide").c_str(), nm("Glide").c_str(), 0.0f, 1000.0f, d[tGlide], "ms", 0, 0.5f));
            addParam(choiceParam(id("ftype").c_str(), nm("Filter").c_str(), names(kFTypeNames, 5), (int)d[tFType]));
            addParam(logParam(id("cutoff").c_str(), nm("Cutoff").c_str(), 30.0f, 18000.0f, d[tCutoff], "Hz", 0));
            addParam(floatParam(id("reso").c_str(), nm("Reso").c_str(), 0.0f, 100.0f, d[tReso], "%", 0));
            addParam(floatParam(id("fenv").c_str(), nm("Filter Env").c_str(), -100.0f, 100.0f, d[tFEnv], "%", 0));
            addParam(floatParam(id("drive").c_str(), nm("Drive").c_str(), 0.0f, 100.0f, d[tDrive], "%", 0));
            addParam(logParam(id("attack").c_str(), nm("Attack").c_str(), 0.5f, 5000.0f, d[tAttack], "ms", 1));
            addParam(logParam(id("decay").c_str(), nm("Decay").c_str(), 5.0f, 5000.0f, d[tDecay], "ms", 0));
            addParam(floatParam(id("sustain").c_str(), nm("Sustain").c_str(), 0.0f, 100.0f, d[tSustain], "%", 0));
            addParam(logParam(id("release").c_str(), nm("Release").c_str(), 5.0f, 8000.0f, d[tRelease], "ms", 0));
            addParam(logParam(id("lfo_rate").c_str(), nm("LFO Rate").c_str(), 0.02f, 20.0f, d[tLfoRate], "Hz", 2));
            addParam(choiceParam(id("lfo_shape").c_str(), nm("LFO Shape").c_str(), names(kLfoShapeNames, kNumLfoShapes), (int)d[tLfoShape]));
            addParam(choiceParam(id("lfo_dest").c_str(), nm("LFO Dest").c_str(), names(kLfoDestNames, kNumLfoDests), (int)d[tLfoDest]));
            addParam(floatParam(id("lfo_depth").c_str(), nm("LFO Depth").c_str(), 0.0f, 100.0f, d[tLfoDepth], "%", 0));
            addParam(floatParam(id("rev_send").c_str(), nm("Rev Send").c_str(), 0.0f, 100.0f, d[tRevSend], "%", 0));
            addParam(floatParam(id("dly_send").c_str(), nm("Dly Send").c_str(), 0.0f, 100.0f, d[tDlySend], "%", 0));
            addParam(intParam(id("steps").c_str(), nm("Steps").c_str(), 1, 32, (int)d[tSteps]));
            addParam(intParam(id("hits").c_str(), nm("Hits").c_str(), 0, 32, (int)d[tHits]));
            addParam(intParam(id("rotate").c_str(), nm("Rotate").c_str(), 0, 31, (int)d[tRotate]));
            addParam(choiceParam(id("rate").c_str(), nm("Rate").c_str(), names(kRateNames, kNumRates), (int)d[tRate]));
            addParam(intParam(id("melody").c_str(), nm("Melody").c_str(), 0, 9999, (int)d[tMelody]));
            addParam(intParam(id("range").c_str(), nm("Range").c_str(), 1, 14, (int)d[tRange]));
            addParam(choiceParam(id("motion").c_str(), nm("Motion").c_str(), names(kMotionNames, kNumMotions), (int)d[tMotion]));
            addParam(floatParam(id("chance").c_str(), nm("Chance").c_str(), 0.0f, 100.0f, d[tChance], "%", 0));
            addParam(floatParam(id("gate").c_str(), nm("Gate").c_str(), 5.0f, 200.0f, d[tGate], "%", 0));
            addParam(floatParam(id("hold").c_str(), nm("Hold").c_str(), 0.0f, 100.0f, d[tHold], "%", 0));
            addParam(floatParam(id("slide").c_str(), nm("Slide").c_str(), 0.0f, 100.0f, d[tSlide], "%", 0));
            addParam(floatParam(id("accent").c_str(), nm("Accent").c_str(), 0.0f, 100.0f, d[tAccent], "%", 0));
            addParam(floatParam(id("ratchet").c_str(), nm("Ratchet").c_str(), 0.0f, 100.0f, d[tRatchet], "%", 0));
            addParam(floatParam(id("oct_jump").c_str(), nm("Oct Jump").c_str(), 0.0f, 100.0f, d[tOctJump], "%", 0));
            addParam(floatParam(id("velocity").c_str(), nm("Velocity").c_str(), 10.0f, 100.0f, d[tVelocity], "%", 0));
            addParam(intParam(id("degree").c_str(), nm("Degree").c_str(), -7, 7, (int)d[tDegree]));
        }
        key("kill", "MIDI Kill");     // appended: silences every voice and clears held / latched keys
        // ---- mixer (0.3.0, appended): a channel strip per track, after the track and before the sends ----
        for (int t = 0; t < kTracks; ++t)
        {
            auto id = [&](const char* s) { return std::string("mix_") + lo[t] + "_" + s; };
            auto nm = [&](const char* s) { return std::string(up[t]) + " " + s; };
            addParam(floatParam(id("vol").c_str(), nm("Vol").c_str(), -60.0f, 6.0f, 0.0f, "dB", 1));
            addParam(floatParam(id("pan").c_str(), nm("Mix Pan").c_str(), -100.0f, 100.0f, 0.0f, "", 0));
            addParam(choiceParam(id("flt").c_str(), nm("Mix Flt").c_str(), names(kMixFltNames, 3), 0));
            addParam(logParam(id("freq").c_str(), nm("Freq").c_str(), 40.0f, 16000.0f, 1000.0f, "Hz", 0));
        }
        addParam(boolParam("poly_keys", "Poly Keys", false));   // appended: the keys ignore the patch's Chord / Mono
        // no addProgram: the plugin starts at Init; ideas come from the dice and are kept with the MPC's preset save
    }

    void prepare(double sampleRate, int maxBlockSize) override
    {
        (void)maxBlockSize;
        sr_ = (float)sampleRate;
        delay_.prepare(sr_);
        for (int t = 0; t < kTracks; ++t) { mixFltL_[t].setSampleRate(sr_); mixFltR_[t].setSampleRate(sr_); }
        reverb_.prepare(sr_);
        reset();
    }

    void reset() override
    {
        for (Voice& v : voices_) { v.active = false; v.stage = 0; v.env = 0.0f; v.level = 0.0f; v.gL = v.gR = 0.0f; }
        delay_.reset(); reverb_.reset();
        numEvents_ = 0;
        clock_ = 0; running_ = false; internalPos_ = 0.0; lastEnd_ = -1.0; jingleStart_ = 0.0;
        keysHeld_ = 0; latched_ = false;
        for (auto& t : tables_) t.key[0] = -1;
        for (int t = 0; t < kTracks; ++t) { lfoPh_[t] = 0.0f; lfoA_[t] = lfoB_[t] = 0.0f; envF_[t] = 0.0f; }
        tiltLp_ = 0.0f; glueEnv_ = 0.0f; glueGain_ = 1.0f; volGain_ = mpc::dsp::dbToGain(get(kVolume));
        for (int k = 0; k < 4; ++k) revFb_[k] = 0.0f;
        for (int t = 0; t < kTracks; ++t) { mixFltL_[t].reset(); mixFltR_[t].reset(); mixGL_[t] = mixGR_[t] = 1.0f; }
    }

    void process(mpc::ProcessContext& ctx) override
    {
        const int n = ctx.numFrames;
        float* outL = ctx.outputs[0];
        float* outR = ctx.numOutputs > 1 ? ctx.outputs[1] : nullptr;
        if (delay_.l.size == 0) { for (int i = 0; i < n; ++i) { outL[i] = 0.0f; if (outR) outR[i] = 0.0f; } return; }

        handleKill();
        handleKeys();
        reportSome();
        for (int t = 0; t < kTracks; ++t) buildTable(t);

        // ---- clock and sequencer: queue every step that falls inside this block --------------------------------
        const bool  hostTempo = ctx.transport.tempoValid && ctx.transport.bpm > 1.0;
        const float tempo = getInt(kTempoSrc) == 0 ? (hostTempo ? (float)ctx.transport.bpm : 120.0f) : get(kBpm);
        const float mul = kTimeMulVal[mpc::clamp(getInt(kTimeMul), 0, 2)];
        const double bps = (double)tempo * mul / 60.0 / (double)sr_;          // beats per sample
        bps_ = bps;
        scanMidiForRun(ctx);
        const int play = mpc::clamp(getInt(kPlay), 0, 3);
        const bool hostPlaying = ctx.transport.playing;
        const bool follow = hostPlaying && ctx.transport.ppqValid && getInt(kTempoSrc) == 0 && play != pmHold && play != pmLatch;
        bool run;
        switch (play)
        {
            case pmTransport: run = hostPlaying || keysHeld_ > 0; break;
            case pmHold: run = keysHeld_ > 0; break;
            case pmLatch: run = latched_; break;
            default: run = true; break;
        }
        double pos0 = follow ? ctx.transport.ppqPos * mul : internalPos_;
        if (run && (!running_ || restart_ || std::fabs(pos0 - lastEnd_) > 0.05))
        {
            if (!follow) { internalPos_ = 0.0; pos0 = 0.0; }
            jingleStart_ = pos0;
            lastEnd_ = pos0 - 1e-9;
        }
        restart_ = false;
        running_ = run;
        const bool kicked = kick_;
        const double pos1 = pos0 + bps * n;
        if (run)
        {
            for (int t = 0; t < kTracks; ++t) scheduleTrack(t, std::min(lastEnd_, pos0), pos1, pos0);
            lastEnd_ = pos1;
            if (kick_) kick(pos0);
            if (!follow) internalPos_ = pos1;
        }
        barPos_ = pos0;
        if (kicked) kick_ = false;

        // ---- render in chunks --------------------------------------------------------------------------------------
        int midiIdx = 0;
        for (int base = 0; base < n; base += kChunk)
        {
            const int len = std::min(kChunk, n - base);
            // MIDI and sequencer events due in this chunk
            while (midiIdx < ctx.numMidiEvents && ctx.midi[midiIdx].sampleOffset < base + len) handleMidi(ctx.midi[midiIdx++]);
            while (numEvents_ > 0 && events_[0].time < clock_ + base + len)
            {
                const Event ev = events_[0];
                for (int k = 1; k < numEvents_; ++k) events_[k - 1] = events_[k];
                --numEvents_;
                fire(ev);
            }
            renderChunk(outL + base, outR ? outR + base : nullptr, len, pos0 + bps * base);
        }
        clock_ += n;
    }

private:
    // ---------------------------------------------------------------------------------------------------------------
    static mpc::PluginInfo makeInfo()
    {
        mpc::PluginInfo i;
        i.name = "Randomizer";
        i.vendor = "GreasyCratez";
        i.uniqueId = MPC_FOURCC('D', 'c', 'e', 'z');
        i.version = 400;               // 0.4.0
        i.isInstrument = true;
        i.numInputs = 0;
        i.numOutputs = 2;
        i.tailSamples = 48000 * 10;
        return i;
    }

    // Init: a small, friendly idea so the plugin makes sound before the first roll.
    //                               On Eng  Lvl  Pan Oct  Tmb  Col Det V  Ch Gli FT  Cut   Res FEnv Drv  Att   Dec   Sus  Rel   LfoR LfoS LfoD Dep  Rev Dly Stp Hit Rot Rate Mel Rng Mot  Chc Gate Hold Sld Acc Rat Oct Vel Deg
    static constexpr float kInit[kTracks][kTrackParams] = {
        /* A bass  */ { 1, eSubtract, 78,   0, -2,  30,  40,  6, 0, 0, 40, 0,  600,  35,  50, 15,   2,   300,  50,  120, 0.3f, 0, 1, 10,   5,  0, 16,  6, 0, 5,   1,  4, mRoot,  100,  60,  10, 15, 30,  0, 10, 85, 0 },
        /* B pluck */ { 1, ePluck,    68, -25,  0,  70,  60,  3, 1, 0,  0, 0, 5000,  15,  20,  0,   1,  1200,  80,  400, 0.2f, 1, 5, 20,  30, 35, 12,  5, 2, 3,   2,  7, mWalk,   90,  70,  10,  0, 25,  3, 15, 80, 2 },
        /* C pad   */ { 1, eSuperSaw, 50,  20, -1,  40,  50, 12, 1, 2,  0, 0, 2200,  10,  10,  0, 800,  2000,  80, 2500, 0.08f, 0, 1, 25, 55, 15,  8,  2, 0, 1,   3,  4, mWalk,  100, 180,  50,  0,  0,  0,  0, 70, 0 },
        /* D hats  */ { 1, eNoise,    50,  30,  1,   0,  10,  0, 1, 0,  0, 2, 6000,  10,   0,  0, 0.5f,  60,   0,   40, 1.0f, 0, 1,  0, 10,  0, 16,  8, 2, 5,   4,  1, mRoot,   85,  20,   0,  0, 40, 10,  0, 75, 0 },
    };

    // ---- the keys: Randomize, Mutate, Undo, Recall ----------------------------------------------------------------
    static bool neverRolled(int i)
    {
        return i == kVolume || i == kKill || i == kRoll || i == kMutate || i == kUndo || i == kRecall || i == kStyle || i == kMutateAmt
            || (i >= kKeepKey && i <= kKeepMix) || i == kPlay || i == kKeys || i == kTempoSrc || i >= kMixBase;
    }
    int locks() const
    {
        return (getBool(kKeepKey) ? lkKey : 0) | (getBool(kKeepTempo) ? lkTempo : 0) | (getBool(kKeepType) ? lkType : 0)
             | (getBool(kKeepFx) ? lkFx : 0) | (getBool(kKeepMix) ? lkMix : 0);
    }
    static bool locked(int i, int lk)
    {
        if ((lk & lkKey) && (i == kTonic || i == kScale)) return true;
        if ((lk & lkTempo) && (i == kBpm || i == kTimeMul || i == kSwing)) return true;
        if ((lk & lkType) && (i == kType || i == kJingleBars)) return true;
        if ((lk & lkFx) && i >= kDlyTime && i <= kWidth) return true;
        if ((lk & lkMix) && i >= kTrackBase) { const int p = (i - kTrackBase) % kTrackParams; if (p == tLevel || p == tPan) return true; }
        return false;
    }

    // MIDI Kill: a panic key. Every voice is released and the pending steps, held keys and latch are cleared.
    void handleKill()
    {
        if (!getBool(kKill)) return;
        set(kKill, 0.0f);
        for (Voice& v : voices_) { v.release(); v.live = -1; }
        numEvents_ = 0;
        keysHeld_ = 0; latched_ = false; restart_ = false; kick_ = false;
    }

    void handleKeys()
    {
        const bool roll = getBool(kRoll), mut = getBool(kMutate), undo = getBool(kUndo), recall = getBool(kRecall);
        if (!(roll || mut || undo || recall)) return;
        set(kRoll, 0.0f); set(kMutate, 0.0f); set(kUndo, 0.0f); set(kRecall, 0.0f);
        for (int i = 0; i < kNumParams; ++i) work_[i] = get(i);
        const int lk = locks();
        if (undo)
        {
            if (histCount_ == 0) { startReport(); return; }
            histHead_ = (histHead_ + kHistory - 1) % kHistory; --histCount_;
            const float* h = hist_[histHead_];
            for (int i = 0; i < kNumParams; ++i) if (!neverRolled(i)) work_[i] = h[i];
        }
        else if (recall)
        {
            // Recall = the previous patch: swap with the patch before the latest Randomize / Mutate; press again to
            // come back. It never looks at Idea #: on the MPC that number can come back from the host a step off
            // (or a touched Q-Link moves it), and the old "rebuild the dialled idea" path then rolled a new idea in
            // the current Style, which is what "Recall randomizes the delay and reverb" was. Nothing to go back to
            // (fresh load): nothing happens.
            if (histCount_ == 0) { startReport(); return; }
            const int top = (histHead_ + kHistory - 1) % kHistory;
            float* h = hist_[top];
            for (int i = 0; i < kNumParams; ++i)
                if (!neverRolled(i)) { const float cur = work_[i]; work_[i] = h[i]; h[i] = cur; }
        }
        else
        {
            pushHistory();
            const int style = mpc::clamp(getInt(kStyle), 0, kNumStyles - 1);
            if (roll)
            {
                entropy_ = mix32(entropy_ ^ (uint32_t)clock_ ^ (uint32_t)(clock_ >> 32) ^ 0x51ED27u) + 0x9E3779B9u;
                const uint32_t seed = entropy_ % 100000u;
                Roller(seed, style).roll(work_, lk, seed);
            }
            else mutate(lk);
        }
        for (int i = 0; i < kNumParams; ++i) if (!neverRolled(i)) set(i, work_[i]);
        // stop what was playing so the new idea starts clean, and start the new one at once
        for (Voice& v : voices_) v.release();
        numEvents_ = 0;
        kick_ = true;
        startReport();
    }

    void pushHistory()
    {
        float* h = hist_[histHead_];
        for (int i = 0; i < kNumParams; ++i) h[i] = get(i);
        histHead_ = (histHead_ + 1) % kHistory;
        if (histCount_ < kHistory) ++histCount_;
    }

    // Mutate: move every unlocked parameter a little (in the host's 0..1 range), re-roll some choices and seeds.
    void mutate(int lk)
    {
        const float amt = get(kMutateAmt) * 0.01f;
        for (int i = 0; i < kNumParams; ++i)
        {
            if (neverRolled(i) || i == kIdea || locked(i, lk)) continue;
            const mpc::Param& p = param(i);
            if (i >= kTrackBase)
            {
                const int tpi = (i - kTrackBase) % kTrackParams;
                if (tpi == tOn) continue;
                if (tpi == tEngine) { if (rng_.uni() < amt * 0.2f) work_[i] = (float)(rng_.next() % kNumEngines); continue; }
                if (tpi == tMelody) { if (rng_.uni() < amt * 0.5f) work_[i] = (float)(rng_.next() % 10000u); continue; }
            }
            if (i == kType) continue;
            if (rng_.uni() >= amt) continue;
            if (p.kind == mpc::Param::Kind::Float)
            {
                const float nrm = p.toNormalised(work_[i]) + rng_.bi() * amt * 0.3f;
                work_[i] = p.toPlain(mpc::clamp(nrm, 0.0f, 1.0f));
            }
            else if (p.kind == mpc::Param::Kind::Int)
            {
                if (rng_.uni() < 0.5f) work_[i] = mpc::clamp(work_[i] + (rng_.uni() < 0.5f ? -1.0f : 1.0f) * (float)(1 + (rng_.next() & 1)), p.min, p.max);
            }
            else if (p.kind == mpc::Param::Kind::Choice)
            {
                if (rng_.uni() < 0.35f) work_[i] = (float)(rng_.next() % (uint32_t)p.choices.size());
            }
            else if (p.kind == mpc::Param::Kind::Bool) { /* switches stay */ }
        }
    }

    // Tell the MPC every value moved: at most 48 a block, then one display refresh (house rule, engineering.md).
    void startReport() { reportNext_ = 0; }
    void reportSome()
    {
        if (reportNext_ < 0) return;
        const int end = std::min(kNumParams, reportNext_ + 48);
        for (int i = reportNext_; i < end; ++i) notifyHostParameterChanged(i);
        reportNext_ = end;
        if (reportNext_ >= kNumParams) { reportNext_ = -1; requestDisplayUpdate(); }
    }

    // ---- MIDI ----------------------------------------------------------------------------------------------------------
    // The run state (Hold / Latch / transport audition) is decided once a block from the keys; the notes themselves
    // are handled at their chunk.
    void scanMidiForRun(const mpc::ProcessContext& ctx)
    {
        for (int k = 0; k < ctx.numMidiEvents; ++k)
        {
            const mpc::MidiEvent& e = ctx.midi[k];
            if (e.isNoteOn())
            {
                // Transpose mode: take the new key NOW, before this block's steps are scheduled (their pitch is fixed
                // when they are queued), and restart what is sounding so the new key is heard at once, not a press late.
                if (getInt(kKeys) == 0 && e.note() - 60 != transpose_)
                {
                    transpose_ = e.note() - 60;
                    for (Voice& v : voices_) v.release();
                    numEvents_ = 0;
                    kick_ = true;
                }
                if (keysHeld_++ == 0)
                {
                    restart_ = true;
                    if (getInt(kPlay) == pmLatch) latched_ = !latched_;
                }
            }
            else if (e.isNoteOff()) keysHeld_ = std::max(0, keysHeld_ - 1);
            else if (e.isAllNotesOff()) keysHeld_ = 0;
        }
        if (getInt(kPlay) == pmLatch && !latched_) restart_ = false;
    }

    void handleMidi(const mpc::MidiEvent& e)
    {
        const int keys = mpc::clamp(getInt(kKeys), 0, 5);
        if (e.isNoteOn())
        {
            if (keys == 0) return;      // transpose was already applied in scanMidiForRun
            const float vel = (float)e.velocity() / 127.0f;
            for (int t = 0; t < kTracks; ++t)
            {
                if (!(keys == 5 ? getBool(tp(t, tOn)) : keys - 1 == t)) continue;
                Event ev;
                ev.time = 0; ev.track = t; ev.vel = vel; ev.accent = 0.0f; ev.dur = -1;
                const float base = (float)e.note() + 12.0f * (float)getInt(tp(t, tOctave));
                const int ch = getBool(kPolyKeys) ? 0 : mpc::clamp(getInt(tp(t, tChord)), 0, kNumChords - 1);
                ev.n = 0;
                for (int k = 0; k < 4; ++k)
                {
                    const int dg = kChordDeg[ch][k];
                    if (dg < 0) break;
                    ev.notes[ev.n++] = base + (float)chordSemis(dg);
                }
                fire(ev, e.note());
            }
        }
        else if (e.isNoteOff())
        {
            for (Voice& v : voices_) if (v.active && v.live == e.note()) { v.release(); v.live = -1; }
        }
        else if (e.isAllNotesOff())
        {
            for (Voice& v : voices_) { v.release(); v.live = -1; }
        }
        else if (e.isPitchBend()) bend_ = (float)e.pitchBend() / 8192.0f * 2.0f;
        else if (e.isAftertouch()) press_ = (float)e.data[1] / 127.0f;
        else if (e.isController() && e.controller() == 1) wheel_ = (float)e.controllerValue() / 127.0f;
    }

    // semitones of a chord degree above the root, in the current scale (from the root note of the scale)
    int chordSemis(int dg) const
    {
        const ScaleDef& sc = kScales[mpc::clamp(getInt(kScale), 0, kNumScales - 1)];
        const int oct = dg / sc.n;
        return sc.st[dg % sc.n] + 12 * oct;
    }

    // ---- sequencer --------------------------------------------------------------------------------------------------------
    void buildTable(int t)
    {
        SeqTable& T = tables_[t];
        const int keyNow[14] = {
            getInt(tp(t, tSteps)), getInt(tp(t, tHits)), getInt(tp(t, tRotate)), getInt(tp(t, tMelody)),
            getInt(tp(t, tRange)), getInt(tp(t, tMotion)), getInt(tp(t, tChance)), getInt(tp(t, tHold)),
            getInt(tp(t, tSlide)), getInt(tp(t, tAccent)), getInt(tp(t, tRatchet)), getInt(tp(t, tOctJump)), 0, 0 };
        if (std::memcmp(keyNow, T.key, sizeof(keyNow)) == 0) return;
        std::memcpy(T.key, keyNow, sizeof(keyNow));
        const int steps = mpc::clamp(keyNow[0], 1, 32);
        const int hits = mpc::clamp(keyNow[1], 0, steps);
        const int rot = mpc::clamp(keyNow[2], 0, 31) % steps;
        const uint32_t seed = (uint32_t)keyNow[3];
        const int range = mpc::clamp(keyNow[4], 1, 14);
        const int motion = mpc::clamp(keyNow[5], 0, kNumMotions - 1);
        int walk = (int)(hashf(seed, (uint32_t)t, 999, 7) * (float)(range / 2 + 1));
        const int m = std::max(1, range / 2);
        for (int i = 0; i < steps; ++i)
        {
            const int idx = (i + rot) % steps;
            T.hit[i] = hits > 0 && (idx * hits) % steps < hits;
            const float h = hashf(seed, (uint32_t)t, (uint32_t)i, 1);
            int d = 0;
            switch (motion)
            {
                case mWalk:
                {
                    static const int kMv[7] = { -2, -1, -1, 0, 1, 1, 2 };
                    if (i > 0) walk += kMv[(int)(h * 7.0f) % 7];
                    if (walk < 0) walk = -walk;
                    if (walk > range) walk = 2 * range - walk;
                    walk = mpc::clamp(walk, 0, range);
                    d = walk; break;
                }
                case mLeap: d = (int)(h * (float)(range + 1)) % (range + 1); break;
                case mArpUp: d = (i * 2) % (range + 1); break;
                case mArpDown: d = range - (i * 2) % (range + 1); break;
                case mPendulum: { const int p = i % (2 * m); d = std::min(range, (p < m ? p : 2 * m - p) * 2); break; }
                case mRoot: d = h < 0.6f ? 0 : (h < 0.75f ? 4 : (h < 0.9f ? 7 : (int)(hashf(seed, t, i, 2) * (float)(range + 1)))); break;
                default: d = 0; break;      // Random: chosen when the step plays
            }
            T.deg[i] = d;
            uint8_t f = 0;
            if (hashf(seed, t, i, 3) * 100.0f < (float)keyNow[6]) f |= 1;
            if (hashf(seed, t, i, 4) * 100.0f < (float)keyNow[7]) f |= 2;
            if (hashf(seed, t, i, 5) * 100.0f < (float)keyNow[8]) f |= 4;
            if (hashf(seed, t, i, 6) * 100.0f < (float)keyNow[9]) f |= 8;
            const float oj = hashf(seed, t, i, 8) * 100.0f;
            if (oj < (float)keyNow[11]) f |= hashf(seed, t, i, 9) < 0.6f ? 16 : 32;
            T.flags[i] = f;
            T.ratchet[i] = (uint8_t)(hashf(seed, t, i, 10) * 100.0f < (float)keyNow[10] ? 2 + (int)(hashf(seed, t, i, 11) * 2.99f) : 1);
        }
        for (int i = 0; i < steps; ++i)
        {
            int dist = 1;
            while (dist < steps && !T.hit[(i + dist) % steps]) ++dist;
            T.next[i] = (uint8_t)dist;
        }
    }

    bool trackTakenOver(int t) const
    {
        const int keys = getInt(kKeys);
        return keys == 5 || keys - 1 == t;
    }

    // A step's length in beats. Drones stretch their steps (x4) but keep them between 2 and 8 beats.
    double stepBeats(int t) const
    {
        const int rate = mpc::clamp(getInt(tp(t, tRate)), 0, kNumRates - 1);
        double sb = (double)kRateBeats[rate];
        if (getInt(kType) == ptDrone) sb = std::min(8.0, std::max(2.0, sb * 4.0));
        return sb;
    }

    // After a roll the new idea should be heard at once: slow tracks (a beat or more a step, and every drone) play
    // their most recent hit now instead of waiting for the next one.
    void kick(double pos)
    {
        const bool drone = getInt(kType) == ptDrone;
        for (int t = 0; t < kTracks; ++t)
        {
            if (!getBool(tp(t, tOn)) || trackTakenOver(t)) continue;
            const double sb = stepBeats(t);
            if (sb < 0.99 && !drone) continue;
            const SeqTable& T = tables_[t];
            const int steps = mpc::clamp(T.key[0], 1, 32);
            const long long k = (long long)std::floor(pos / sb);
            for (int j = 0; j < steps && k - j >= 0; ++j)
            {
                const int i = (int)((k - j) % steps);
                if (T.hit[i] && (T.flags[i] & 1)) { triggerStep(t, k - j, clock_, sb); break; }
            }
        }
    }

    // Queue the steps of track t whose time is in [a, b) (beats). pos0 = the beat at the start of this block.
    void scheduleTrack(int t, double a, double b, double pos0)
    {
        if (!getBool(tp(t, tOn)) || trackTakenOver(t)) return;
        const int type = getInt(kType);
        const int rate = mpc::clamp(getInt(tp(t, tRate)), 0, kNumRates - 1);
        const double sb = stepBeats(t);
        const bool swingable = rate == 3 || rate == 5 || rate == 7;
        const double sw = swingable ? (double)get(kSwing) * 0.01 * 0.5 * sb : 0.0;
        long long k0 = (long long)std::floor(a / sb) - 1, k1 = (long long)std::floor(b / sb) + 1;
        if (k1 - k0 > 64) k0 = k1 - 64;
        for (long long k = std::max(0LL, k0); k <= k1; ++k)
        {
            const double tk = (double)k * sb + ((k & 1) ? sw : 0.0);
            if (tk < a || tk >= b) continue;
            if (type == ptJingle && tk - jingleStart_ >= 4.0 * (double)getInt(kJingleBars)) continue;
            const long long at = clock_ + std::max(0LL, (long long)((tk - pos0) / bps_));
            triggerStep(t, k, at, sb);
        }
    }

    void triggerStep(int t, long long k, long long at, double sb)
    {
        const SeqTable& T = tables_[t];
        const int steps = mpc::clamp(T.key[0], 1, 32);
        const int i = (int)(k % steps);
        if (!T.hit[i]) return;
        const uint8_t f = T.flags[i];
        if (!(f & 1)) return;
        const ScaleDef& sc = kScales[mpc::clamp(getInt(kScale), 0, kNumScales - 1)];
        const int range = mpc::clamp(T.key[4], 1, 14);
        int d = T.deg[i];
        if (T.key[5] == mRandom) d = (int)(rng_.uni() * (float)(range + 1));
        if (rng_.uni() * 100.0f < get(kEvolve) * 0.3f) { static const int kMv[4] = { -2, -1, 1, 2 }; d += kMv[rng_.next() & 3]; }
        d += getInt(tp(t, tDegree));
        if (f & 16) d += sc.n;
        if (f & 32) d -= sc.n;

        const float human = get(kHumanize) * 0.01f;
        const bool accent = (f & 8) != 0;
        float vel = get(tp(t, tVelocity)) * 0.01f * (accent ? 1.0f : 0.82f);
        vel *= 1.0f - 0.3f * human * rng_.uni();
        const double stepSamples = sb / bps_;
        const bool drone = getInt(kType) == ptDrone;
        const bool hold = drone || (f & 2) != 0;
        long long dur = hold ? (long long)(stepSamples * (double)T.next[i] + 0.02 * sr_)
                             : (long long)(stepSamples * (double)get(tp(t, tGate)) * 0.01);
        dur = std::max<long long>(dur, 64);

        Event ev;
        ev.track = t; ev.vel = mpc::clamp(vel, 0.05f, 1.0f); ev.accent = accent ? 1.0f : 0.0f; ev.slide = (f & 4) != 0;
        const int base = 60 + mpc::clamp(getInt(kTonic), 0, 11) + transpose_ + 12 * getInt(tp(t, tOctave));
        const int ch = getInt(tp(t, tVoices)) == 1 ? mpc::clamp(getInt(tp(t, tChord)), 0, kNumChords - 1) : 0;
        ev.n = 0;
        for (int c = 0; c < 4; ++c)
        {
            const int dg = kChordDeg[ch][c];
            if (dg < 0) break;
            const int dd = d + dg;
            const int oct = (int)std::floor((float)dd / (float)sc.n);
            ev.notes[ev.n++] = (float)mpc::clamp(base + sc.st[dd - oct * sc.n] + 12 * oct, 12, 120);
        }
        const long long jitter = (long long)(human * rng_.uni() * std::min(0.010 * sr_, 0.2 * stepSamples));
        const int rat = std::max(1, (int)T.ratchet[i]);
        if (rat == 1) { ev.time = at + jitter; ev.dur = dur; queue(ev); }
        else
        {
            const long long sub = (long long)(stepSamples / rat);
            for (int r = 0; r < rat; ++r)
            {
                Event e2 = ev;
                e2.time = at + jitter + r * sub;
                e2.dur = std::max<long long>(64, (long long)(sub * 0.6));
                e2.vel = ev.vel * (1.0f - 0.12f * (float)r);
                e2.slide = false;
                queue(e2);
            }
        }
    }

    void queue(const Event& ev)
    {
        if (numEvents_ >= kMaxEvents) return;
        int k = numEvents_++;
        while (k > 0 && events_[k - 1].time > ev.time) { events_[k] = events_[k - 1]; --k; }
        events_[k] = ev;
    }

    // Start the notes of an event on the track's voices.
    void fire(const Event& ev, int liveNote = -1)
    {
        const int t = ev.track;
        const int eng = mpc::clamp(getInt(tp(t, tEngine)), 0, kNumEngines - 1);
        const bool mono = getInt(tp(t, tVoices)) == 0 && !(liveNote >= 0 && getBool(kPolyKeys));
        const float glide = get(tp(t, tGlide));
        const float a = get(tp(t, tAttack)), d = get(tp(t, tDecay)), s = get(tp(t, tSustain)) * 0.01f, r = get(tp(t, tRelease));
        const float T = get(tp(t, tTimbre)) * 0.01f, C = get(tp(t, tColor)) * 0.01f;
        Voice* pool = &voices_[t * kVoicesPerTrack];
        if (mono)
        {
            Voice& v = pool[0];
            const bool legato = ev.slide && v.active && !v.released;
            v.noteOn(ev.notes[0], ev.vel, ev.accent, legato, legato ? std::max(glide, 70.0f) : glide, a, d, s, r, eng, T, C, d, sr_);
            v.gateLeft = ev.dur; v.live = liveNote; v.spread = 0.0f; v.age = 0;
            for (int k = 1; k < kVoicesPerTrack; ++k) pool[k].release();
            return;
        }
        for (int c = 0; c < ev.n; ++c)
        {
            Voice* best = nullptr;
            for (int k = 0; k < kVoicesPerTrack; ++k) if (!pool[k].active) { best = &pool[k]; break; }
            if (!best)
                for (int k = 0; k < kVoicesPerTrack; ++k)
                {
                    Voice& v = pool[k];
                    const bool rel = v.released;
                    if (!best || (rel && !best->released) || (rel == best->released && v.age > best->age)) best = &v;
                }
            best->noteOn(ev.notes[c], ev.vel, ev.accent, false, 0.0f, a, d, s, r, eng, T, C, d, sr_);
            best->gateLeft = ev.dur; best->live = liveNote; best->age = 0;
            best->spread = ev.n > 1 ? ((float)c - 0.5f * (float)(ev.n - 1)) * 0.3f : 0.0f;
        }
    }

    // ---- modulation and rendering -------------------------------------------------------------------------------------
    float lfoValue(int t, float rate, int shape, int len)
    {
        float& ph = lfoPh_[t];
        ph += rate * (float)len / sr_;
        if (ph >= 1.0f) { ph -= std::floor(ph); lfoA_[t] = lfoB_[t]; lfoB_[t] = rng_.bi(); }
        switch (shape)
        {
            case 0: return sinp(ph);
            case 1: return ph < 0.5f ? 4.0f * ph - 1.0f : 3.0f - 4.0f * ph;
            case 2: return 1.0f - 2.0f * ph;
            case 3: return ph < 0.5f ? 1.0f : -1.0f;
            case 4: return lfoB_[t];
            default: { const float x = ph * ph * (3.0f - 2.0f * ph); return lfoA_[t] + (lfoB_[t] - lfoA_[t]) * x; }
        }
    }
    float driftValue(int k, int len)
    {
        float& ph = driftPh_[k];
        ph += get(kDriftRate) * (k == 0 ? 1.0f : 0.73f) * (float)len / sr_;
        if (ph >= 1.0f) { ph -= std::floor(ph); driftA_[k] = driftB_[k]; driftB_[k] = rng_.bi(); }
        const float x = ph * ph * (3.0f - 2.0f * ph);
        return driftA_[k] + (driftB_[k] - driftA_[k]) * x;
    }

    // Mixer channel strip (0.3.0): Off / LP / BP filter, then volume and balance, before the dry bus and the sends.
    // Filter coefficients once a chunk; gains ramp across the chunk so a turned Q-Link does not zipper.
    void mixStrip(int t, float* tl, float* tr, int len)
    {
        const int flt = mpc::clamp(getInt(mp(t, mFlt)), 0, 2);
        if (flt == 0) { mixFltL_[t].reset(); mixFltR_[t].reset(); }
        else
        {
            const float f = clampf(get(mp(t, mFreq)), 40.0f, 16000.0f);
            const float res = flt == 1 ? 0.3f : 0.5f;              // LP about Q 0.7; BP about Q 1 (unity at the centre)
            mixFltL_[t].set(f, res); mixFltR_[t].set(f, res);
            const auto mode = flt == 1 ? mpc::dsp::SVF::Mode::Lowpass : mpc::dsp::SVF::Mode::Bandpass;
            for (int i = 0; i < len; ++i) { tl[i] = mixFltL_[t].process(tl[i], mode); tr[i] = mixFltR_[t].process(tr[i], mode); }
        }
        const float db = get(mp(t, mVol));
        const float g = db <= -59.5f ? 0.0f : mpc::dsp::dbToGain(db);
        const float p = clampf(get(mp(t, mPan)) * 0.01f, -1.0f, 1.0f);
        const float tgL = g * (p > 0.0f ? 1.0f - p : 1.0f), tgR = g * (p < 0.0f ? 1.0f + p : 1.0f);
        const float gL0 = mixGL_[t], gR0 = mixGR_[t], inv = 1.0f / (float)std::max(1, len);
        for (int i = 0; i < len; ++i)
        {
            const float k = (float)(i + 1) * inv;
            tl[i] *= gL0 + (tgL - gL0) * k;
            tr[i] *= gR0 + (tgR - gR0) * k;
        }
        mixGL_[t] = tgL; mixGR_[t] = tgR;
    }

    void renderChunk(float* outL, float* outR, int len, double beat)
    {
        // ---- modulation sources ----
        float src[kNumModSrcs] = {};
        float lfo[kTracks];
        for (int t = 0; t < kTracks; ++t)
        {
            lfo[t] = lfoValue(t, get(tp(t, tLfoRate)), getInt(tp(t, tLfoShape)), len);
            src[msLfoA + t] = lfo[t];
            src[msEnvA + t] = envF_[t];
        }
        src[msDrift1] = driftValue(0, len);
        src[msDrift2] = driftValue(1, len);
        const long long sixteenth = (long long)std::floor(beat * 4.0);
        if (sixteenth != lastSixteenth_) { lastSixteenth_ = sixteenth; randomStep_ = rng_.bi(); }
        src[msRandom] = randomStep_;
        src[msBar] = (float)(beat * 0.25 - std::floor(beat * 0.25));
        float dst[kNumModDsts] = {};
        for (int m = 0; m < 4; ++m)
        {
            const int s = mpc::clamp(getInt(kMod1Src + 3 * m), 0, kNumModSrcs - 1);
            const int d = mpc::clamp(getInt(kMod1Dst + 3 * m), 0, kNumModDsts - 1);
            if (s == 0 || d == 0) continue;
            dst[d] += src[s] * get(kMod1Amt + 3 * m) * 0.01f;
        }

        // ---- tracks: voices into per-track buffers, then the buses ----
        float dryL[kChunk] = {}, dryR[kChunk] = {}, dlyL[kChunk] = {}, dlyR[kChunk] = {}, rev[kChunk] = {};
        for (int t = 0; t < kTracks; ++t)
        {
            Voice* pool = &voices_[t * kVoicesPerTrack];
            bool any = false;
            for (int k = 0; k < kVoicesPerTrack; ++k) any = any || pool[k].active;
            if (!any) { envF_[t] *= 0.9f; continue; }
            const float* md = &dst[1 + t * 6];
            const int ld = getInt(tp(t, tLfoDest));
            const float depth = get(tp(t, tLfoDepth)) * 0.01f;
            const float lv = lfo[t] * depth;
            VoiceCtl c;
            c.sr = sr_;
            c.engine = mpc::clamp(getInt(tp(t, tEngine)), 0, kNumEngines - 1);
            c.ftype = mpc::clamp(getInt(tp(t, tFType)), 0, 4);
            c.timbre = get(tp(t, tTimbre)) * 0.01f + md[2] + (ld == ldTimbre ? lv * 0.5f : 0.0f);
            c.color = get(tp(t, tColor)) * 0.01f + md[3] + (ld == ldColor ? lv * 0.5f : 0.0f);
            c.detune = get(tp(t, tDetune));
            c.cutoff = get(tp(t, tCutoff)) * std::exp2(clampf(md[1] * 4.0f + (ld == ldCutoff ? lv * 3.0f : 0.0f) + wheel_ * 3.0f + press_ * 2.0f, -8.0f, 8.0f));
            c.reso = get(tp(t, tReso)) * 0.01f;
            c.fenv = get(tp(t, tFEnv)) * 0.04f;
            c.drive = get(tp(t, tDrive)) * 0.01f;
            c.pitchMod = md[0] * 12.0f + (ld == ldPitch ? lfo[t] * 2.0f * depth * depth : 0.0f);
            c.bend = bend_;
            c.decayMs = get(tp(t, tDecay));
            float level = get(tp(t, tLevel)) * 0.01f;
            level = std::pow(level, 1.6f) * clampf(1.0f + md[4], 0.0f, 2.0f);
            if (ld == ldLevel) level *= 1.0f - 0.5f * depth * (1.0f - lfo[t]);
            const float pan = get(tp(t, tPan)) * 0.01f + md[5] + (ld == ldPan ? lv : 0.0f);
            const bool chordal = getInt(tp(t, tVoices)) == 1 && getInt(tp(t, tChord)) > 0 && !(trackTakenOver(t) && getBool(kPolyKeys));
            const float chordNorm = chordal ? 0.7f : 1.0f;

            float tl[kChunk] = {}, tr[kChunk] = {};
            float envMax = 0.0f;
            for (int k = 0; k < kVoicesPerTrack; ++k)
            {
                Voice& v = pool[k];
                if (!v.active) continue;
                if (v.gateLeft > 0) { v.gateLeft -= len; if (v.gateLeft <= 0) v.release(); }
                const float p = clampf(pan + v.spread, -1.0f, 1.0f);
                c.gainL = level * chordNorm * sinp(0.25f + (p + 1.0f) * 0.125f) * 1.2f;   // cos((p+1)pi/4)
                c.gainR = level * chordNorm * sinp((p + 1.0f) * 0.125f) * 1.2f;           // sin((p+1)pi/4)
                if (c.engine == eAdditive) v.setAdditive(clampf(c.timbre, 0.0f, 1.0f), clampf(c.color, 0.0f, 1.0f));
                v.render(c, tl, tr, len);
                envMax = std::max(envMax, v.level);
            }
            envF_[t] = envMax > envF_[t] ? envMax : envF_[t] * 0.92f + envMax * 0.08f;
            mixStrip(t, tl, tr, len);
            const float rs = get(tp(t, tRevSend)) * 0.01f, ds = get(tp(t, tDlySend)) * 0.01f;
            for (int i = 0; i < len; ++i)
            {
                dryL[i] += tl[i]; dryR[i] += tr[i];
                dlyL[i] += tl[i] * ds; dlyR[i] += tr[i] * ds;
                rev[i] += (tl[i] + tr[i]) * 0.5f * rs;
            }
        }

        // ---- effects and master ----
        const int dt = mpc::clamp(getInt(kDlyTime), 0, kNumDlyTimes - 1);
        const float dTarget = clampf((float)(kDlyBeats[dt] / std::max(1e-9, bps_)), 32.0f, 4.0f * sr_);
        const float dfb = clampf(get(kDlyFb) * 0.01f + dst[27] * 0.5f, 0.0f, 0.97f);
        const float dtone = get(kDlyTone) * 0.01f, dwidth = get(kDlyWidth) * 0.01f;
        const float dmix = clampf(get(kDlyMix) * 0.01f + dst[25] * 0.5f, 0.0f, 1.0f);
        const float rmix = clampf(get(kRevMix) * 0.01f + dst[26] * 0.5f, 0.0f, 1.0f);
        const float rsize = get(kRevSize) * 0.01f, rtone = get(kRevTone) * 0.01f, rmod = get(kRevMod) * 0.01f;
        if (std::fabs(rsize - revSizeCached_) > 1e-4f || revFb_[0] == 0.0f) { revSizeCached_ = rsize; reverb_.feedbacks(rsize, revFb_); }
        const float dampA = clampf(0.1f + 0.85f * rtone * rtone, 0.05f, 0.98f);
        const float glue = get(kGlue) * 0.01f, drive = get(kDrive) * 0.01f;
        const float tiltG = std::pow(10.0f, get(kTilt) / 40.0f);
        const float tiltA = 1.0f - std::exp(-2.0f * kPi * 700.0f / sr_);
        const float width = get(kWidth) * 0.01f;
        const float dk = 1.0f + drive * 5.0f, dMake = (1.0f + 0.4f * drive) / dk;
        // glue: a gain target per chunk from the level follower, ramped across the chunk
        const float thr = mpc::dsp::dbToGain(-8.0f - 16.0f * glue);
        const float ratio = 1.5f + 2.5f * glue;
        float target = 1.0f;
        if (glueEnv_ > thr) target = std::pow(glueEnv_ / thr, 1.0f / ratio - 1.0f);
        target *= mpc::dsp::dbToGain(5.0f * glue);
        const float vol = mpc::dsp::dbToGain(get(kVolume));
        const float g0 = glueGain_, v0 = volGain_;
        const float gAtt = std::exp(-1.0f / (0.004f * sr_)), gRel = std::exp(-1.0f / (0.15f * sr_));
        for (int i = 0; i < len; ++i)
        {
            float el, er, rl, rr;
            delay_.process(dlyL[i], dlyR[i], dTarget, dfb, dtone, dwidth, el, er);
            reverb_.process(rev[i] + 0.15f * (el + er), rsize, rtone, rmod, rl, rr, revFb_, dampA);
            float L = dryL[i] + el * dmix + rl * rmix * 0.6f;
            float R = dryR[i] + er * dmix + rr * rmix * 0.6f;
            // tilt
            const float m = 0.5f * (L + R);
            tiltLp_ += tiltA * (m - tiltLp_);
            const float hiAdd = (m - tiltLp_) * (tiltG - 1.0f) + tiltLp_ * (1.0f / tiltG - 1.0f);
            L += hiAdd; R += hiAdd;
            // drive
            if (drive > 0.001f) { L = fastTanh(L * dk) * dMake; R = fastTanh(R * dk) * dMake; }
            // glue
            const float pk = std::max(std::fabs(L), std::fabs(R));
            glueEnv_ = pk > glueEnv_ ? pk + (glueEnv_ - pk) * gAtt : pk + (glueEnv_ - pk) * gRel;
            const float tt = (float)(i + 1) / (float)len;
            const float gg = glue > 0.001f ? g0 + (target - g0) * tt : 1.0f;
            L *= gg; R *= gg;
            // width
            const float mid = 0.5f * (L + R), side = 0.5f * (L - R) * width;
            L = mid + side; R = mid - side;
            const float vv = v0 + (vol - v0) * tt;
            outL[i] = limit(L * vv);
            if (outR) outR[i] = limit(R * vv);
        }
        glueGain_ = glue > 0.001f ? target : 1.0f;
        volGain_ = vol;
        if (!std::isfinite(glueEnv_)) glueEnv_ = 0.0f;
        if (!std::isfinite(tiltLp_)) tiltLp_ = 0.0f;
    }

    static float limit(float x)
    {
        if (!std::isfinite(x)) return 0.0f;
        const float a = std::fabs(x);
        if (a <= 0.8f) return x;
        const float y = 0.8f + 0.15f * fastTanh((a - 0.8f) * 6.6667f);
        return x < 0.0f ? -y : y;
    }

    bool formatValue(int index, float plain, std::string& out) override
    {
        if (index == kIdea) { char b[16]; std::snprintf(b, sizeof b, "#%05d", (int)std::lround(plain)); out = b; return true; }
        if (index >= kMixBase && (index - kMixBase) % kMixParams == mPan)
        {
            const int v = (int)std::lround(plain);
            out = v == 0 ? std::string("C") : (v < 0 ? "L " + std::to_string(-v) : "R " + std::to_string(v));
            return true;
        }
        if (index >= kTrackBase && index < kKill)
        {
            const int t = (index - kTrackBase) / kTrackParams, p = (index - kTrackBase) % kTrackParams;
            if (p == tHits)
            {
                const int steps = mpc::clamp(getInt(tp(t, tSteps)), 1, 32);
                out = std::to_string(std::min((int)std::lround(plain), steps)) + " of " + std::to_string(steps);
                return true;
            }
            if (p == tFEnv) { char b[24]; std::snprintf(b, sizeof b, "%+.1f oct", plain * 0.04); out = b; return true; }
        }
        return false;
    }

    // ---- state ----
    float sr_ = 48000.0f;
    double bps_ = 0.0;
    Voice voices_[kVoices];
    SeqTable tables_[kTracks];
    Event events_[kMaxEvents];
    int numEvents_ = 0;
    long long clock_ = 0;
    double internalPos_ = 0.0, lastEnd_ = -1.0, jingleStart_ = 0.0, barPos_ = 0.0;
    bool running_ = false, restart_ = false, latched_ = false, kick_ = false;
    int keysHeld_ = 0, transpose_ = 0;
    float bend_ = 0.0f, wheel_ = 0.0f, press_ = 0.0f;
    float lfoPh_[kTracks] = {}, lfoA_[kTracks] = {}, lfoB_[kTracks] = {};
    float driftPh_[2] = { 0.0f, 0.5f }, driftA_[2] = {}, driftB_[2] = {};
    float envF_[kTracks] = {};
    long long lastSixteenth_ = -1;
    float randomStep_ = 0.0f;
    StereoDelay delay_;
    Reverb reverb_;
    float revFb_[4] = {}, revSizeCached_ = -1.0f;
    float tiltLp_ = 0.0f, glueEnv_ = 0.0f, glueGain_ = 1.0f, volGain_ = 1.0f;
    Rng rng_;
    uint32_t entropy_ = 0xC0FFEEu;
    float work_[kNumParams] = {};
    float hist_[kHistory][kNumParams] = {};
    int histHead_ = 0, histCount_ = 0;
    mpc::dsp::SVF mixFltL_[kTracks], mixFltR_[kTracks];
    float mixGL_[kTracks] = { 1, 1, 1, 1 }, mixGR_[kTracks] = { 1, 1, 1, 1 };
    int reportNext_ = -1;
};

constexpr float Randomizer::kInit[kTracks][kTrackParams];

} // namespace

GC_PLUGIN_ENTRY(Randomizer)
