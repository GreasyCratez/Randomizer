# Randomizer

![Randomizer](docs/screenshots/randomizer.png)

One button, endless ideas. A generative four-track instrument for Akai MPC standalones (MPC OS 3.10.1 or later,
Preferences → Enhancements (Beta) → Enable Enhancements and External Plugin Support). Instruments do not run on
the MPC Sample.

Inspired by one-button random-patch synths: press **Randomize** and a whole new musical idea plays: up to four
tracks, each with its own sound engine, rhythm, melody, envelope and modulation, all in one key and scale, through a
shared delay and reverb. Keep it, nudge it, undo it or roll again.

## What is in it (0.4.1)

- **4 tracks** (A–D), each **Mono** (with glide / slides) or **Poly** (4 voices, optional chords: Fifth, Triad,
  Seventh, Sus, Octave, built from the scale).
- **13 engines**, each with two macro knobs (Timbre, Color):
  Subtract (saw + pulse + sub), FM (2-op with feedback, ratio from Color), Acid (cascaded resonant filter, accent
  and slide sweep), Noise (white/pink/brown, tunable band), Speech (formant vowels A-E-I-O-U), Pluck
  (Karplus-Strong string), SuperSaw (5 saws, stereo), Additive (8 partials, hollow or stretched), Fold (wavefolder),
  Drum (pitched body + click), Chip (pulse/triangle + bit and rate crush), Bell (4 inharmonic modes), Granular (a
  cloud of up to 6 stereo grains per voice read from a built-in looping source tone whose colour travels soft →
  vowel → reed → glass; Timbre = grain size, 160 ms smooth cloud to 17 ms buzz with wider scatter and octave
  sparkles; Color = where in the source; Detune = each grain's random pitch spread; the position drifts while a note
  holds, so long notes evolve).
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

236 parameters in all (220 for the idea, 16 for the Mixer), plus the random choices hidden in every melody seed.

## The dice

| Key | What it does |
|---|---|
| **Randomize** | A new idea. **Style** steers it: Any, Chill, Dark, Bright, Acid, Perc, Ambient, Glitch, Pop, Chaos. Each idea gives the tracks roles (bass, lead, pad, perc, arp, texture) and rolls everything from ranges that suit the role and the style. |
| **Mutate** | Nudges the current idea by **Mutate Amt** (knobs move a little, some choices and melodies re-roll). |
| **Undo** | Back one step (16 steps of history, lost when the plugin closes). |
| **Recall Idea** | Goes back to the previous patch (the one before your latest Randomize or Mutate); press it again to come back. It does nothing right after loading, before the first Randomize. **Idea #** is shown for reference only. |

**Keep Key / Tempo / Type / FX / Mix** lock those parts so Randomize leaves them alone.

## Mixer

The **MIXER** page has one column per track (A–D), after the track and before its delay and reverb sends:
**Mix Flt** (Off / LP / BP), **Freq** (40 Hz–16 kHz), **Mix Pan** (balance, L 100 … C … R 100) and **Vol**
(−60 … +6 dB; −60 is off). The dice never touch the mixer: Randomize, Mutate, Undo and Recall leave it where you set it,
so it stays your mix on top of whatever idea is playing. It is saved with the project and with MPC presets.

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

- 0.4.1 (the Poly Keys switch of 0.4.0 is removed; the 0.3.0 engines, Mixer page and Recall fix are unchanged): tested on an
  MPC Key 61 (MPC OS 3.11.0.12), see `tested.json`. Built for arm32 + arm64 (and native for the host simulator); host_sim PASS, preset-report
  PASS, validator 0 errors, UI preview clean.
- The touch UI has three pages: **RAND** (the big Randomize orb), **MENU** (Delay, Reverb, Recall / MIDI Kill, Style
  and Volume) and **MIXER** (per-track filter, pan and volume). There is no touch page yet for the per-track controls (engines,
  sequencer, mod matrix, master), Mutate, Undo or the Keep switches: all the parameters are reachable from the MPC's
  parameter list and automation meanwhile, and a full set of pages is the next step.
- No factory presets (by design: the dice make the ideas, and the MPC's preset save keeps them).
- MPE: no. Desktop builds: not made (standalone MPCs only). Linux sanitizer checks: not run for this plugin.

## Changes

- **0.4.1**: removed the **Poly Keys** switch added in 0.4.0: it did not work as intended on the MPC. The keys follow each
  track's Chord and Mono settings again. It was the last parameter (236 remain, nothing else moved), so projects saved with
  0.4.0 load as before. Tested on an MPC Key 61 (MPC OS 3.11.0.12), see `tested.json`.
- **0.4.0**: new **Poly Keys** switch on the MENU page (removed again in 0.4.1).
- **0.3.0**: **Recall Idea** now always swaps with the previous patch and never looks at Idea #. In 0.2.0 it rebuilt
  the "dialled" idea when Idea # had moved, and on the MPC that number can come back a step off (or a touched Q-Link
  moves it), so Recall rolled a new idea in the current Style: the delay and reverb knobs jumped and the old patch
  never came back. New **MIXER** page (16 parameters appended after MIDI Kill; nothing else moved). The **DICE** page is
  now **RAND**, the menu is its own **MENU** page, and the MENU / BACK button is gone. Idea # is off the screen.
- **0.2.0**: new **Granular** engine (13th, appended, so saved projects keep their engines). Randomize now often
  makes a **harmony part**: one lead / arp / texture (else a pad) turned into an audible Poly chord part (Triad,
  Seventh, Sus, Fifth or Octave stabs at 1/4–1/8, quick attack, mid register); the chance depends on the Style (Pop
  50 %, Chill 45 %, Bright / Ambient 40 %, Any / Dark / Chaos 35 %, Glitch 20 %, Acid 15 %, Perc 10 %). Poly leads,
  arps and textures also pick a chord more often (25 %, was 15 %). Before, chords were almost only on slow, quiet
  pads, so most ideas sounded monophonic. Idea numbers roll to different patches than in 0.1.0 (saved presets and
  projects are unchanged: they keep values, not numbers). `tests/stats.cpp` counts what the dice make per Style.
- **0.1.0**: first public release.

## CPU

Measured on the desktop with host_sim: 1–4 % of one core for typical ideas; the worst case (16 voices of the heaviest
engine sounding at once: Granular with its longest, densest grains) about 5 %. Expect several times that on an MPC; ideas with four busy poly tracks are the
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

MIT, see LICENSE. All DSP here is original (polyBLEP, TPT SVF, Karplus-Strong, Chebyshev recurrence, Hann-windowed
granular synthesis and FDN are textbook methods; the granular source tone is generated in code). No samples, ROMs or code from any hardware maker. The scale list follows common music theory.
