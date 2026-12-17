# ZOETROPE

<p align="center">
  <img src="docs/screenshots/boot.png" width="320" alt="ZOETROPE boot screen: a slotted drum on a stand; through its slits, the frames of a bouncing ball lit in amber; ZOETROPE, FOUR MOTORS, ONE LIGHT">
  <img src="docs/screenshots/home.png" width="320" alt="HOME page: four spinning discs with rings of print, an amber dot of light on each, the notes C4 F4 G4 C5 under them; DISC CRESCENT, RING INNER+MID, FOCUS 46%, TORQUE 127 MS">
</p>
<p align="center">
  <img src="docs/screenshots/edit.png" width="320" alt="EDIT MOTORS page: four lanes, each motor's note as a tick and its speed as a dot; BRAKE, WOBBLE, CUT, BOUNCE">
  <img src="docs/screenshots/shutter.png" width="320" alt="FX SHUTTER page: a slotted strip going past the light; RATE 1/16, SLOT 50% OPEN, EDGE 30%, MIX 60%">
</p>

> [!WARNING]
> Tested on a real FM-1, but use at your own risk.

ZOETROPE is a **motor synth** for the **M‑VAVE FM‑1**. Four motors spin printed discs in front of a light sensor, and
what the sensor reads is the sound. A key doesn't switch a note on: it **drives a motor** to that note's speed. The
motor has weight, so it **spins up** from nothing, can **swing past** the note and settle, **slows down** when you let
go, and never runs quite even. The idea comes from electromechanical synths like Gamechanger Audio's MOTOR Synth;
here the motors, discs and sensor are modelled in the firmware.

- **The motors**: **TORQUE** (how fast a motor gets to its note: 8 ms to 4 s), **BOUNCE** (how far it swings past),
  **BRAKE** (how fast it stops once let go: the pitch falls as the note fades), **WOBBLE** (its speed drifts a little).
- **The discs**: 8 **DISCS**, each with three rings of print (GRADIENT, SPOKES, TEETH, SLITS, STAIRS, CRESCENT, MOIRE,
  COMB). The outer rings repeat their pattern more times in a turn, so they sound higher. **RING** moves the sensor
  across them (between two rings it reads both), and **FOCUS** is the sensor's distance: close up it reads every sharp
  edge, further away the print blurs into a soft wave. Fast rings are always read a little blurred, so nothing aliases.
- **SEL**: tap for **HOLD** (the four motors stay driven; play over them and one retunes, sliding to its new note).
  Hold for **POWER CUT**: the motors lose power and wind down together, each at its own rate (**CUT**), then spin
  back up when you let go.
- **Three effects in series**: **LAMP** (a filter opened by a lamp: the louder the sound, the brighter the lamp, and
  the glow fades slowly), **SHUTTER** (a slotted disc chopping the light, on the tempo and its **SWING**, or at audio
  rates for ring-mod tones), **ROTOR** (a spinning horn whose speed changes with weight; POWER CUT stops it too).
- An ADSR, an LFO (PITCH through the motors' weight, RING, FOCUS, ROTOR), the ARP (LATCH: hold ARP), a 32-step SEQ
  with 4 lanes of recorded knob moves, **SWING** for the ARP, the SEQ and the SHUTTER, 48 scales at the end, 8 sounds
  and 8 USER slots. Every button does what it says; one page each.
- **Dinghy inside**: MIDI clock sync, MIDI in and out, USB audio, FM‑1 Mirror, the backup page.

[Read the operator manual](docs/OPERATOR-MANUAL.md) · [Credits and licenses](LICENSING.md) · [Changelog](CHANGELOG.md)

**Version 0.0.1** builds as `zoetrope_0.0.1.fwsc` (on the `build` branch; a tagged release: `zoetrope-0.0.1.fwsc`). The
host tests and the sound check pass.

## Build

ZOETROPE builds like [Dinghy](https://github.com/zvenson/dinghy), the platform it is written on: Python 3 with Pillow,
the JieLi toolchain (`tools/get_toolchain.sh`) and three files of the JieLi AC79 SDK, then `sh build.sh` (macOS:
through Docker). `sh tests/run_host.sh` runs ZOETROPE on your computer: the screens as PNG, the sound as WAV;
`python3 tests/sound_check.py` checks the tuning, TORQUE, BOUNCE, BRAKE, HOLD, POWER CUT, the rings, FOCUS, aliasing,
each effect, SWING, every sound and the worst case.
Every push to `main` builds the package on GitHub and leaves it on the `build` branch. A release is a pull request that
raises the version and adds to the changelog: merging it tags it and publishes the release.

## Credits

ZOETROPE is written on [Dinghy](https://github.com/zvenson/dinghy) by zvenson (its platform, MIDI clock sync, MIDI,
mirror and backup kit), which carries the [Felucca](https://github.com/hugelton/Felucca) and
[SLOOP](https://github.com/isod89/sloop-fm1) platform work, as [CEPHEID](https://github.com/jaak-stjaaques/Cepheid) has
it. HOLD, the scales, the ARP, the SEQ, the motion lanes, the limiter and the look of the pages come from CEPHEID,
[ROSIN](https://github.com/jaak-stjaaques/Rosin), [SKIRL](https://github.com/jaak-stjaaques/Skirl),
[LARSEN](https://github.com/jaak-stjaaques/Larsen), [SINEFX](https://github.com/jaak-stjaaques/SineFx),
[SWELL](https://github.com/jaak-stjaaques/Swell), [LOOPHEADS](https://github.com/jaak-stjaaques/LOOPHEADS-public) and
[BUOY](https://github.com/jaak-stjaaques/BUOY). The screen font is [IBM Plex Mono](https://github.com/IBM/plex).

The firmware is distributed under [GPL-3.0-only](LICENSE). The [full credits](LICENSING.md) keep the upstream notices
and list the separately licensed assets.
