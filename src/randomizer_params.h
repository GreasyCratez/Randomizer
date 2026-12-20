// randomizer_params.h - Randomizer parameter map. Indices, ids and order are permanent once a user has projects:
// append new parameters at the end, never reorder or rename ids.
//
// SPDX-License-Identifier: MIT
#ifndef RANDOMIZER_PARAMS_H
#define RANDOMIZER_PARAMS_H

namespace dz {

// ---- globals ---------------------------------------------------------------------------------------------
enum Global
{
    kVolume = 0,    // dB. Parameter 0: the host nudges it on every load, harmless.
    kRoll,          // key: a brand-new idea (all unlocked parameters re-rolled)
    kMutate,        // key: nudge the current idea by Mutate Amt
    kUndo,          // key: back to the idea before the last Roll / Mutate / Recall / Undo
    kRecall,        // key: swap with the patch before the last Randomize / Mutate (press again to come back)
    kIdea,          // the number of the last rolled idea (0..99999), shown for reference
    kStyle,         // what kind of ideas Roll makes
    kMutateAmt,     // %, how far Mutate moves things
    kKeepKey,       // locks: Roll / Mutate leave these alone (like the RND keeping its CC values)
    kKeepTempo,
    kKeepType,
    kKeepFx,
    kKeepMix,
    kType,          // Loop / Drone / Jingle
    kTonic,         // C..B
    kScale,         // 20 RND scales + Chromatic
    kPlay,          // Transport / Hold Key / Latch / Always
    kKeys,          // what the keys do: set the tonic, or play track A..D / all tracks live
    kTempoSrc,      // MPC / Free
    kBpm,           // free tempo
    kTimeMul,       // 1/2x, 1x, 2x
    kSwing,         // %
    kEvolve,        // %, chance a hit drifts away from its written note on each pass
    kJingleBars,    // bars a Jingle plays before it stops
    kHumanize,      // %, timing and velocity looseness
    kDlyTime, kDlyFb, kDlyTone, kDlyMix, kDlyWidth,
    kRevSize, kRevTone, kRevMix, kRevMod,
    kGlue,          // %, bus compressor
    kDrive,         // %, bus saturation
    kTilt,          // dB, dark .. bright
    kWidth,         // %, stereo width
    kMod1Src, kMod1Dst, kMod1Amt,
    kMod2Src, kMod2Dst, kMod2Amt,
    kMod3Src, kMod3Dst, kMod3Amt,
    kMod4Src, kMod4Dst, kMod4Amt,
    kDriftRate,     // Hz, speed of the two Drift sources
    kTrackBase      // then kTrackParams per track, tracks A..D
};

// ---- per track -------------------------------------------------------------------------------------------
enum TrackParam
{
    tOn = 0, tEngine, tLevel, tPan, tOctave, tTimbre, tColor, tDetune, tVoices, tChord, tGlide,
    tFType, tCutoff, tReso, tFEnv, tDrive,
    tAttack, tDecay, tSustain, tRelease,
    tLfoRate, tLfoShape, tLfoDest, tLfoDepth,
    tRevSend, tDlySend,
    tSteps, tHits, tRotate, tRate, tMelody, tRange, tMotion, tChance, tGate,
    tHold, tSlide, tAccent, tRatchet, tOctJump, tVelocity, tDegree,
    kTrackParams
};

constexpr int kTracks = 4;
constexpr int kKill = kTrackBase + kTracks * kTrackParams;   // key: MIDI Kill, appended last so no index moves
// Mixer (0.3.0): a channel strip after each track, appended after MIDI Kill. Never rolled, mutated, undone or
// recalled: it is the user's mix on top of whatever idea is playing.
enum MixParam { mVol = 0, mPan, mFlt, mFreq, kMixParams };
constexpr int kMixBase = kKill + 1;
inline int mp(int track, int p) { return kMixBase + track * kMixParams + p; }
// Poly Keys (0.4.0, appended): on = the keys play single notes polyphonically instead of the patch's chord / Mono.
constexpr int kPolyKeys = kMixBase + kTracks * kMixParams;
constexpr int kNumParams = kPolyKeys + 1;
static const char* const kMixFltNames[] = { "Off", "LP", "BP" };
static_assert(kTrackBase == 51, "global parameter count is permanent");
static_assert(kTrackParams == 42, "track parameter count is permanent");
inline int tp(int track, int p) { return kTrackBase + track * kTrackParams + p; }

// ---- choice lists ----------------------------------------------------------------------------------------
// Granular (0.2.0) is appended last: saved projects keep their engine (the state's plain value wins when the
// list grows), so never insert an engine in the middle.
enum Engine { eSubtract = 0, eFM, eAcid, eNoise, eSpeech, ePluck, eSuperSaw, eAdditive, eFold, eDrum, eChip, eBell, eGranular, kNumEngines };
static const char* const kEngineNames[kNumEngines] = {
    "Subtract", "FM", "Acid", "Noise", "Speech", "Pluck", "SuperSaw", "Additive", "Fold", "Drum", "Chip", "Bell", "Granular" };

static const char* const kStyleNames[] = { "Any", "Chill", "Dark", "Bright", "Acid", "Perc", "Ambient", "Glitch", "Pop", "Chaos" };
constexpr int kNumStyles = 10;

static const char* const kTypeNames[] = { "Loop", "Drone", "Jingle" };
enum PatchType { ptLoop = 0, ptDrone, ptJingle };

static const char* const kNoteNames[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
static const char* const kPlayNames[] = { "Transport", "Hold Key", "Latch", "Always" };
enum PlayMode { pmTransport = 0, pmHold, pmLatch, pmAlways };
static const char* const kKeysNames[] = { "Tonic", "Play A", "Play B", "Play C", "Play D", "Play All" };
static const char* const kTempoSrcNames[] = { "MPC", "Free" };
static const char* const kTimeMulNames[] = { "1/2x", "1x", "2x" };
static const float kTimeMulVal[] = { 0.5f, 1.0f, 2.0f };
static const char* const kDlyTimeNames[] = { "1/16", "1/8T", "1/8", "1/8D", "1/4", "1/4D", "1/2" };
static const float kDlyBeats[] = { 0.25f, 1.0f / 3.0f, 0.5f, 0.75f, 1.0f, 1.5f, 2.0f };
constexpr int kNumDlyTimes = 7;

static const char* const kVoicesNames[] = { "Mono", "Poly" };
static const char* const kChordNames[] = { "Single", "Fifth", "Triad", "Seventh", "Sus", "Octave" };
constexpr int kNumChords = 6;
static const int kChordDeg[kNumChords][4] = { {0,-1,-1,-1}, {0,4,-1,-1}, {0,2,4,-1}, {0,2,4,6}, {0,3,4,-1}, {0,7,-1,-1} };
static const char* const kFTypeNames[] = { "LP", "BP", "HP", "Notch", "Off" };
enum FType { ftLP = 0, ftBP, ftHP, ftNotch, ftOff };
static const char* const kLfoShapeNames[] = { "Sine", "Tri", "Saw", "Square", "S&H", "Drift" };
constexpr int kNumLfoShapes = 6;
static const char* const kLfoDestNames[] = { "Pitch", "Cutoff", "Timbre", "Color", "Level", "Pan" };
enum LfoDest { ldPitch = 0, ldCutoff, ldTimbre, ldColor, ldLevel, ldPan, kNumLfoDests };
static const char* const kRateNames[] = { "1 Bar", "1/2", "1/4", "1/8", "1/8T", "1/16", "1/16T", "1/32" };
static const float kRateBeats[] = { 4.0f, 2.0f, 1.0f, 0.5f, 1.0f / 3.0f, 0.25f, 1.0f / 6.0f, 0.125f };
constexpr int kNumRates = 8;
static const char* const kMotionNames[] = { "Walk", "Leap", "Arp Up", "Arp Down", "Pendulum", "Root", "Random" };
enum Motion { mWalk = 0, mLeap, mArpUp, mArpDown, mPendulum, mRoot, mRandom, kNumMotions };

// Mod matrix sources and destinations.
static const char* const kModSrcNames[] = { "Off", "LFO A", "LFO B", "LFO C", "LFO D", "Drift 1", "Drift 2",
                                            "Random", "Env A", "Env B", "Env C", "Env D", "Bar Ramp" };
enum ModSrc { msOff = 0, msLfoA, msLfoB, msLfoC, msLfoD, msDrift1, msDrift2, msRandom, msEnvA, msEnvB, msEnvC, msEnvD, msBar, kNumModSrcs };
// destinations: Off, then 6 per track (Pitch, Cutoff, Timbre, Color, Level, Pan), then the global ones
static const char* const kModDstNames[] = { "Off",
    "A Pitch", "A Cutoff", "A Timbre", "A Color", "A Level", "A Pan",
    "B Pitch", "B Cutoff", "B Timbre", "B Color", "B Level", "B Pan",
    "C Pitch", "C Cutoff", "C Timbre", "C Color", "C Level", "C Pan",
    "D Pitch", "D Cutoff", "D Timbre", "D Color", "D Level", "D Pan",
    "Delay Mix", "Reverb Mix", "Delay Fdbk" };
constexpr int kNumModDsts = 28;
constexpr int kModDstGlobal = 25;   // first non-track destination

// Scales: the RND's 20, in its order, then Chromatic.
struct ScaleDef { const char* name; int n; int st[12]; };
static const ScaleDef kScales[] = {
    { "Major",         7, { 0, 2, 4, 5, 7, 9, 11 } },
    { "Minor",         7, { 0, 2, 3, 5, 7, 8, 10 } },
    { "Harm Minor",    7, { 0, 2, 3, 5, 7, 8, 11 } },
    { "Blues",         6, { 0, 3, 5, 6, 7, 10 } },
    { "Major Penta",   5, { 0, 2, 4, 7, 9 } },
    { "Minor Penta",   5, { 0, 3, 5, 7, 10 } },
    { "Dorian",        7, { 0, 2, 3, 5, 7, 9, 10 } },
    { "Phrygian",      7, { 0, 1, 3, 5, 7, 8, 10 } },
    { "Lydian",        7, { 0, 2, 4, 6, 7, 9, 11 } },
    { "Mixolydian",    7, { 0, 2, 4, 5, 7, 9, 10 } },
    { "Locrian",       7, { 0, 1, 3, 5, 6, 8, 10 } },
    { "Whole Tone",    6, { 0, 2, 4, 6, 8, 10 } },
    { "Dbl Harmonic",  7, { 0, 1, 4, 5, 7, 8, 11 } },
    { "Hung Minor",    7, { 0, 2, 3, 6, 7, 8, 11 } },
    { "Phryg Dom",     7, { 0, 1, 4, 5, 7, 8, 10 } },
    { "Hirajoshi",     5, { 0, 2, 3, 7, 8 } },
    { "In Sen",        5, { 0, 1, 5, 7, 10 } },
    { "Prometheus",    6, { 0, 2, 4, 6, 9, 10 } },
    { "Octatonic",     8, { 0, 2, 3, 5, 6, 8, 9, 11 } },
    { "Persian",       7, { 0, 1, 4, 5, 6, 8, 11 } },
    { "Chromatic",    12, { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 } },
};
constexpr int kNumScales = 21;

} // namespace dz

#endif
