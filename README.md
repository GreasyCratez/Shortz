# Shortz

![Shortz](docs/screenshots/shortz.png)

A circuit bent synthesizer for Akai MPC standalone, by GreasyCratez: an 80s toy keyboard opened by force.

**Status: 0.1.0, built and tested offline; tested on an MPC Key 61 (MPC OS 3.11).**

## What it is

- Eight sound chips of our own: Pulse (square and noise), Oper (four operator FM), Table (8 bit wavetable), Phase (phase distortion),
  Talk (formant speech with invented syllables), Rom (a tiny sample ROM made by code: flute, dog, piano, drums), Pluck (string),
  Add (sixteen partials). Two sockets, A and B, with mix modes Mix, Ring, Cross FM, Swap (keys take turns) and Fight (one shared bus).
- Mono, 4 or 6 voices. Velocity, pitch bend, mod wheel vibrato, pressure to filter, sustain pedal.
- Seventeen bends that act on the chips: Clock, Drift, Address, Data, Ladder, Chip Select, Sync Short, Noise Taps, Loop, Refresh,
  Rot, Crash, Starve, Hum, Envelope Stick, Scramble, Tap. Each has its own switch and amount. Damage scales them all.
- Body Contacts: a touch plate (left to right: clock, bottom to top: feedback). HOLD keeps the last touch.
- Patch bay: eight outputs (Blink, Chip A, Chip B, Noise, Envelope, Key, Steps, Finger) to eight inputs, drawn as sagging cables.
- A 16 step bend sequencer in the MPC's time: each step throws one bend.
- ZAP throws a new set of bends (locked sections are left alone), UNDO takes it back (again to redo), HEAL takes everything off,
  RESET restarts the chips and ends a crash or rot.
- In Tune keeps pitch right while the clock is bent. Seed: the same program and notes give the same glitches.
- 48 programs: eight clean (one per chip), forty bent. Filter, envelope, toy speaker, echo, room. Limiter with a 0.9 ceiling.

## Pages

SHORTZ (play), CHIPS, BENDS 1/2/3, PATCH, STEPS 1-8 / 9-16, OUT. Every page is in vertical Q-Link columns.

## On the MPC

Needs MPC OS 3.10.1 or later, with Preferences → Enhancements (Beta) → Enable Enhancements and External Plugin Support.
Copy `GreasyCratez - VST - Shortz` into a `VST2 Plugins` folder on a drive. It is an instrument: it does not run on the MPC Sample.

## Limits

- Processor (one core of the build PC, six voices, seven runs on a shared PC): in the best run the worst case is 2.5 % and the mean
 program 1.5 %. The 3 % target was met in 3 runs of 7; in the other 4 the worst case (every bend up) was 3.5 to 3.9 %. Not measured
 on an MPC. If it crackles, set Voices to 4 Voices.
- The speech chip is formant synthesis, not an LPC copy of any chip; words are not real words.
- Crash repeats what it last heard and heals after Heal Time (or at RESET).
- The screen's lamps, chips and cables follow the parameters.

## Build

    python tools/build_all.py

Plates are baked with Blender only when the art changes (`tools/panel_paint.py`, `tools/render_plates.py`).

## Changes

- **0.1.0** (2026-12-29): first public release.

## Contact

Found a bug? Open an issue here with the plugin version, your MPC model and MPC OS version.
Anything else: [support@greasy.wtf](mailto:support@greasy.wtf). New releases and announcements:
[Discord](https://greasy.wtf/discord). Made something with it? We love being tagged:
[X @GreasyCratez](https://x.com/GreasyCratez) · [Instagram @greasy.wtf](https://instagram.com/greasy.wtf) ·
[Reddit u/GreasyCratez](https://www.reddit.com/user/GreasyCratez/),
or post it in #show-and-tell on [Discord](https://greasy.wtf/discord).
All GreasyCratez plugins: [greasy.wtf/cratez](https://greasy.wtf/cratez) and [mpcplug.com](https://mpcplug.com).
The plugins are free. [Leave a tip](https://ko-fi.com/greazy).

## Licence

Code and art: MIT, GreasyCratez. Fonts: Barlow Semi Condensed and Titillium Web (SIL OFL, in tools/fonts). No third party DSP or samples.
