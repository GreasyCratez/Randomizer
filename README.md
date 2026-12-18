# Randomizer

One button, endless ideas. A generative four-track instrument for Akai MPC standalones (MPC OS 3.10.1 or later,
Preferences → Enhancements (Beta) → Enable Enhancements and External Plugin Support). Instruments do not run on
the MPC Sample.

Inspired by one-button random-patch synths: press **Randomize** and a whole new musical idea plays: up to four
tracks, each with its own sound engine, rhythm, melody, envelope and modulation, all in one key and scale, through a
shared delay and reverb. Keep it, nudge it, undo it or roll again.

## What is in it (0.1.0)

- **4 tracks** (A–D), each **Mono** (with glide / slides) or **Poly** (4 voices, optional chords: Fifth, Triad,
  Seventh, Sus, Octave, built from the scale).
- **12 engines**, each with two macro knobs (Timbre, Color):
  Subtract (saw + pulse + sub), FM (2-op with feedback, ratio from Color), Acid (cascaded resonant filter, accent
  and slide sweep), Noise (white/pink/brown, tunable band), Speech (formant vowels A-E-I-O-U), Pluck
  (Karplus-Strong string), SuperSaw (5 saws, stereo), Additive (8 partials, hollow or stretched), Fold (wavefolder),
  Drum (pitched body + click), Chip (pulse/triangle + bit and rate crush), Bell (4 inharmonic modes).
- Per track: SVF filter (LP/BP/HP/Notch/Off, half key-tracked, envelope ±4 oct), drive, ADSR, an LFO (6 shapes,
  6 destinations), reverb and delay sends, level and pan.
- **Sequencer per track**: Euclidean Steps (1–32) / Hits / Rotate at 8 rates (1 bar … 1/32, triplets), a seeded
  **Melody** (0–9999) shaped by **Motion** (Walk, Leap, Arp Up/Down, Pendulum, Root, Random), Range and Degree, and
  per-step dice: Chance, Gate, Hold (ties), Slide, Accent, Ratchet (2–4), Oct Jump, Velocity. The dice are fixed per
  loop (it repeats, like a loop should); **Evolve** lets hits wander live.
- **Patch types**: Loop, Drone (stretched steps, everything tied), Jingle (plays N bars, then stops; a key or the
  transport restarts it).
- **20 scales** (Major, Minor, Harmonic Minor, Blues, pentatonics, the modes, Whole Tone, Double Harmonic,
  Hungarian Minor, Phrygian Dominant, Hirajoshi, In Sen, Prometheus, Octatonic, Persian) + Chromatic, 12 tonics.
- **Mod matrix**: 4 slots, sources LFO A–D, Drift 1/2, Random (per 16th), Env A–D (envelope followers, so one track
  can duck or open another), Bar Ramp; 27 destinations (pitch/cutoff/timbre/color/level/pan of each track, delay
  mix, reverb mix, delay feedback).
- **Master**: tempo-synced ping-pong delay, 4-line FDN reverb with modulation, tilt EQ, drive, glue compressor,
  stereo width, soft limiter.

220 parameters in all, plus the random choices hidden in every melody seed.

## The dice

| Key | What it does |
|---|---|
| **Randomize** | A new idea. **Style** steers it: Any, Chill, Dark, Bright, Acid, Perc, Ambient, Glitch, Pop, Chaos. Each idea gives the tracks roles (bass, lead, pad, perc, arp, texture) and rolls everything from ranges that suit the role and the style. |
| **Mutate** | Nudges the current idea by **Mutate Amt** (knobs move a little, some choices and melodies re-roll). |
| **Undo** | Back one step (16 steps of history, lost when the plugin closes). |
| **Recall Idea** | Rebuilds the idea whose number is in **Idea #** (same Style and Keep switches = same idea). |

**Keep Key / Tempo / Type / FX / Mix** lock those parts so Randomize leaves them alone.

## Saving ideas

There are no factory presets: Randomizer starts at **Init** and everything else comes from the dice. Every part of an
idea is a parameter (melodies are seeds, not stored notes), so the **MPC's own preset save** keeps it completely:
save it as a plugin preset from the MPC's preset menu and it comes back exactly, in any project. Saved projects keep
it too. Presets saved on the MPC can later be turned into a factory bank with `tools/presets.py import`.

## Playing it

- **Play**: Transport (runs with the MPC, locked to the song position; while stopped, holding a pad auditions it),
  Hold Key, Latch, Always.
- **Keys**: Tonic (a key transposes the idea, C3 = as written), Play A–D (the keys play that track's instrument
  and its sequence stops), Play All (all switched-on tracks from the keys, no sequences).
- Tempo: the MPC's, or **Free BPM**; **Time** ½× / 1× / 2×; Swing; Humanize.
- Pitch bend ±2 semitones; mod wheel and aftertouch open the filters.

## Status

- 0.1.0, first public release. Built for arm32 + arm64 (and native for the host simulator); host_sim PASS, preset-report
  PASS, validator 0 errors, UI preview clean. Tested on an MPC Key 61 (MPC OS 3.11.0.12), see `tested.json`.
- The touch UI is deliberately small: one **DICE** page with a big Randomize orb, and a **MENU** key that opens Delay,
  Reverb, Recall / MIDI Kill, Style and Volume. There is no touch page yet for the per-track controls (engines,
  sequencer, mod matrix, master), Mutate, Undo or the Keep switches: all 220 parameters are reachable from the MPC's
  parameter list and automation meanwhile, and a full set of pages is the next step.
- No factory presets (by design: the dice make the ideas, and the MPC's preset save keeps them).
- MPE: no. Desktop builds: not made (standalone MPCs only). Linux sanitizer checks: not run for this plugin.

## Changes

- **0.1.0**: first public release.

## CPU

Measured on the desktop with host_sim: 1–4 % of one core for typical ideas; the worst case (16 voices of the heaviest
engine sounding at once) about 4–5 %. Expect several times that on an MPC; ideas with four busy poly tracks are the
heaviest. Not measured separately on hardware.

## Contact

Found a bug? Open an issue here with the plugin version, your MPC model and MPC OS version.
Anything else: [support@greasy.wtf](mailto:support@greasy.wtf). New releases and announcements:
[Discord](https://greasy.wtf/discord). Made something with it? We love being tagged:
[X @GreasyCratez](https://x.com/GreasyCratez) · [Instagram @greasy.wtf](https://instagram.com/greasy.wtf) ·
[Reddit u/GreasyCratez](https://www.reddit.com/user/GreasyCratez/),
or post it in #show-and-tell on [Discord](https://greasy.wtf/discord).
All GreasyCratez plugins: [greasy.wtf/cratez](https://greasy.wtf/cratez).

## Licence

MIT, see LICENSE. All DSP here is original (polyBLEP, TPT SVF, Karplus-Strong, Chebyshev recurrence and FDN are
textbook methods). No samples, ROMs or code from any hardware maker. The scale list follows common music theory.
