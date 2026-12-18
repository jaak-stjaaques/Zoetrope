# Changelog

## 0.0.3

- The boot screen: the logo and the name only (the line FOUR MOTORS, ONE LIGHT under the name is gone), in the
  screenshots, the README, the manual and the Firmware Hub card too.
- FX LAMP: the bulb drawn as a light bulb, its glass narrowing into a screw base (a collar, four turns of thread,
  the insulator and the contact at the tip).

## 0.0.2

- **A new KEY moves the notes that are sounding**, held with HOLD too: on GLO, a key pressed (by the nearest way, as
  the SEQ and the ARP move) or the KEY knob. Their motors slide to the new notes with their TORQUE and BOUNCE.
- HOME: the words POWER CUT no longer cover the right motor's note (the sound line says CUT, the footer
  POWER CUT: WINDING DOWN).
- Footer messages that were too long for the screen shortened (POWER CUT, ARP LATCH, the motion lanes full).

## 0.0.1

The first ZOETROPE, on Dinghy (taken from CEPHEID 0.0.2's platform): a motor synth. See
[the operator manual](docs/OPERATOR-MANUAL.md).

- **Four motors**, one a voice, each driven to its note with weight: **TORQUE** (8 ms to 4 s to get there), **BOUNCE**
  (a swing past the note), **WOBBLE** (its speed drifts), **BRAKE** (OFF, or it stops in 6 s to 40 ms once let go:
  the pitch falls as the note fades). A stopped motor spins up from nothing.
- **Eight discs**, three rings of print each (GRADIENT, SPOKES, TEETH, SLITS, STAIRS, CRESCENT, MOIRE, COMB): **RING**
  moves the light sensor across them, **FOCUS** blurs what it reads. Every print as loud as the others; fast rings read
  blurred so they never alias.
- **SEL**: tap for HOLD (as CEPHEID's: the motors stay driven; a new key retunes one, which slides there), hold for
  **POWER CUT** (the motors wind down, each at its own rate, **CUT** 9 s to 150 ms, and spin back up).
- **The effects, in series**: **LAMP** (a low-pass a lamp opens: BASE, SENSE, GLOW, PEAK), **SHUTTER** (a slotted
  disc: 1/2 to 1/32 on the tempo with SWING, or 12 to 380 Hz free; SLOT, EDGE, MIX), **ROTOR** (a spinning horn: SPEED,
  DEPTH, WEIGHT, MIX; POWER CUT stops it too).
- **SWING** on GLO, in place of SCALE ON / OFF: the ARP, the SEQ and the SHUTTER.
- ENV (ADSR), an LFO (PITCH, RING, FOCUS, ROTOR), the ARP with LATCH, a 32-step SEQ with 4 motion lanes, 48 scales,
  PURE, 8 factory sounds and 8 USER slots, MIDI (CC 20-23, the sustain pedal for HOLD, CC 80 for POWER CUT).
- The levels: the more motors sound at once, the quieter each (a chord on HOLD is as loud as one note); the LAMP's
  PEAK turns its input down; a smooth limiter at the end, nothing bent below it.
- The sound check: the pitch of every key, TORQUE, BOUNCE, BRAKE, HOLD, POWER CUT, the rings, FOCUS, aliasing, each
  effect, SWING, every sound, the worst case under the limiter.
