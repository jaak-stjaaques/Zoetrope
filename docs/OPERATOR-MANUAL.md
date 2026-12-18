# ZOETROPE operator manual

## The idea in one minute

<p align="center"><img src="screenshots/boot.png" width="320" alt="The boot screen: a slotted drum on a stand; through its slits, the frames of a bouncing ball lit in amber; ZOETROPE"></p>

ZOETROPE is a **motor synth** for the **M‑VAVE FM‑1**. Inside it, **four motors** each spin a **printed disc** in front
of a **light sensor**. The print is light and dark (soft gradients, sharp spokes, narrow slits...), and as the disc turns
the sensor reads it as a wave. **What the sensor reads is the sound**: the faster the disc turns, the higher the note.

So a key doesn't just switch a note on. It **drives a motor** to that note's speed, and a motor is a heavy thing:

- It **spins up** from standstill, so a note can rise into place: quickly with strong **TORQUE**, slowly with weak.
- It can **swing past** the note and settle back (**BOUNCE**).
- When you let go, the **BRAKE** slows it down, and the pitch falls as the note fades.
- It never runs quite even (**WOBBLE**).

Each disc has **three rings** of print, and the outer rings repeat their pattern more times in a turn, so they sound
higher. **RING** moves the sensor across them, and **FOCUS** is how far the sensor is from the disc: close up, the
sound is sharp and bright; further away, the print blurs into a soft wave.

A *zoetrope* is the old toy with slits in a spinning drum: look through the slits and the pictures inside move. Here
the light shines through spinning print and becomes sound.

```
 keys / MIDI / ARP / SEQ ─► SCALE ─► 4 MOTORS: each driven to its note (TORQUE, BOUNCE, WOBBLE; BRAKE once let go)
                                     spinning a DISC (3 rings) under the sensor (RING: which ring, FOCUS: how sharp)
                                        │
                                        ▼
                         LAMP (filter) ─► SHUTTER ─► ROTOR ─► LIMITER ─► out
                       (in series: each effect hears the one before it)
```

**SEL** is yours to perform with. **Tap it for HOLD**: the motors stay driven after you let go of the keys, and you
can play over them (each new key retunes one of the four, and it slides there). **Hold it for POWER CUT**: the motors
lose their power and wind down together, each at its own rate, and spin back up when you let go.

## The first minute

1. Play **C4**: a soft tone that rises into place (FIRST TURN). On HOME, a disc turns.
2. Turn knob 4 (**TORQUE**) down and play again: the note now climbs slowly, like a motor starting. Turn it up again.
3. Turn knob 2 (**RING**): the sensor moves out across the disc, and the tone climbs through its harmonics.
4. Turn knob 3 (**FOCUS**): sharper, brighter, or softer.
5. Turn **ALGORITHM**: the next **DISC**. SPOKES is hollow, TEETH buzzy, MOIRE a chord across its rings.
6. Play a chord and **hold SEL**: POWER CUT. The four notes wind down together. Let go: they spin back up.
7. **PRESETS** browses the 8 sounds. **SAVE** keeps yours in a USER slot.

## The buttons

| Button | What it does |
| --- | --- |
| **HOME** | DISC, RING, FOCUS, TORQUE. The picture: the four discs turning, the light where the sensor reads, each motor's note. |
| **EDIT** | The motors: BRAKE, WOBBLE, CUT, BOUNCE. |
| **ENV** | ATTACK, DECAY, SUSTAIN, RELEASE: every motor's level. |
| **FX** | Three pages, the effects in the order the sound goes through them (FX again for the next): **LAMP**, **SHUTTER**, **ROTOR**. |
| **LFO** | TARGET, RATE, DEPTH, SHAPE. LFO again: on / off. |
| **ARP** | PATTERN, RATE, RANGE, GATE. ARP again: on / off. **Hold ARP: LATCH**. |
| **SEQ** | The sequencer and the motion lanes. Hold SEQ: clear the notes. |
| **GLO** | KEY, SCALE, SWING, PURE. GLO again: TEMPO, CONCERT, MIDI CH, SYNC. On GLO, the keys choose the KEY. |
| **SEL** | **Tap: HOLD**. The motors stay driven after you let go of the keys (up to four notes; a fifth key retunes the oldest, which slides there). Tap again: they end. **Hold it: POWER CUT**: the motors wind down while you hold, and spin back up when you let go. While recording notes with the transport stopped: a rest. |
| **OCT− / OCT+** | The keyboard's octave (−2 .. +2). |
| **PLAY** | Starts and stops the SEQ and the motion lanes. |
| **REC** | Records notes into the SEQ, and with PLAY running, knob moves into the motion lanes. Hold REC: clear the motion. |

| Encoder | |
| --- | --- |
| **SELECT** | The EDIT page; on FX, the effect |
| **ALGORITHM** | The DISC, from any page |
| **PRESETS** | The sounds: 8 factory, 8 USER |

The SEL light glows while HOLD is on, blinks with the newest motor's disc, and lights up fully during a POWER CUT.

## HOME: the discs

<p align="center"><img src="screenshots/home.png" width="320" alt="HOME: four discs turning, rings of print in each motor's colour, an amber dot of light at the sensor, the notes C4 F4 G4 C5 under them; DISC CRESCENT, RING INNER+MID, FOCUS 46%, TORQUE 127 MS"></p>

The four discs, one per motor, drawn 256 times slower than they really turn (so you can see them spin up, slow down
and stop). The amber dot is the light sensor: it moves in and out with RING and grows a halo with FOCUS.

- **DISC**: which disc the motors spin (ALGORITHM chooses it too). Each has three rings; the **inner ring is the
  note**, and each outer ring is the number of times its pattern goes round in one turn:

  | Disc | Rings (pattern × times a turn) | The sound |
  | --- | --- | --- |
  | **GRADIENT** | sine ×1, ×2, ×3 | Soft. The rings are the note, its octave and the twelfth, like organ drawbars. |
  | **SPOKES** | square ×1, ×3, ×5 | Hollow, clarinet-like. Only odd harmonics. |
  | **TEETH** | saw ×1, ×2, ×4 | Buzzy and bright, one octave above another. |
  | **SLITS** | a narrow slit ×1, ×2, ×3 | Thin and nasal. |
  | **STAIRS** | four greys ×1, ×2; triangle ×4 | Stepped, a little like a chip sound. |
  | **CRESCENT** | half a sine ×1, triangle ×2, sine ×5 | Soft and round, with a bell-like partial on the outer ring. |
  | **MOIRE** | sine ×4, ×5, ×6 | The rings form a major chord: the note, a major third and a fifth above. Between two rings: an interval. |
  | **COMB** | two slits ×2, square ×3, slit ×7 | Strange: 1, 1.5 and 3.5 times the note. |

- **RING**: where the sensor sits, from the INNER ring to the OUTER. Between two rings it reads both (INNER+MID,
  MID+OUT), so turning RING slowly crossfades the harmonics.
- **FOCUS**: the sensor's distance. **SHARP**: every edge of the print (bright, buzzy). Further away the print blurs,
  so the sound gets duller and softer, ending in a soft wave at **BLURRED**. The blur stays the same width on the
  disc, so the outer rings, with their print packed closer, blur sooner. High notes are always read a little blurred,
  so nothing goes past the top of hearing and folds back as noise.
- **TORQUE**: how long a motor takes to reach its note, from **8 ms** (it's just there) to **4 s** (a long climb). A
  motor that has stopped spins up from nothing, so with weak TORQUE every note rises out of a low rumble.

## EDIT: the motors

<p align="center"><img src="screenshots/edit.png" width="320" alt="EDIT MOTORS: four lanes on a line of pitches, each motor's note as a tick and its speed as a dot; BRAKE 1.4 S, WOBBLE 7 CENTS, CUT 1.6 S, BOUNCE 30%"></p>

Each motor is a lane on a line of pitches. The **tick** is the note it's driven to and the **dot** is its speed now, so
you can watch them climb, overshoot, brake and wind down.

- **BRAKE**: what happens when you let go of a key. **OFF**: the motor keeps its speed while the note fades. Otherwise
  it stops in **6 s** down to **40 ms**, and the pitch falls as the note fades out. A braked motor starts its next note
  from standstill; an unbraked one slides from wherever it was.
- **WOBBLE**: the motor's speed drifts slowly, now a little fast, now a little slow, up to **50 cents** either way.
  STEADY: none.
- **CUT**: how fast a POWER CUT winds the motors down, from **9 s** to **150 ms**. The four motors don't wind down
  together: the first slows fastest, the last slowest.
- **BOUNCE**: how much a motor swings past its note before it settles. **NONE**: it arrives smoothly. At 100 % an
  octave jump overshoots by about three semitones and bounces back. Big jumps bounce more than small ones.

## ENV

<p align="center"><img src="screenshots/env.png" width="320" alt="ENV: the envelope's shape; ATTACK 16 MS, DECAY 84 MS, SUSTAIN 80%, RELEASE 373 MS"></p>

**ATTACK**, **DECAY**, **SUSTAIN**, **RELEASE**: every motor's level, every note. The envelope shapes the level; the
motor shapes the pitch. With a long RELEASE and a BRAKE you hear the note fall as it fades.

## FX: LAMP

<p align="center"><img src="screenshots/lamp.png" width="320" alt="FX LAMP: a glowing light bulb with its screw base, and the filter's curve, NOW 8.4 KHZ; BASE 587 HZ, SENSE 3.8 OCT, GLOW 479 MS, PEAK 30%"></p>

A low-pass filter opened by a lamp. The louder the sound, the brighter the lamp and the more the filter opens; when
the sound drops, the glow fades **slowly**. Notes bloom open and then darken.

- **BASE**: where the filter sits when the lamp is dark, from C2 (65 Hz) to about 6 kHz. All the way up: **OPEN**
  (no filter).
- **SENSE**: how far a bright lamp opens it, up to 6 octaves above BASE.
- **GLOW**: how slowly the light fades, from **40 ms** to about **2 s**.
- **PEAK**: a resonance at the cutoff. Turning it up also turns down what goes in, so it rings but doesn't get louder.

The picture shows a light bulb (glass and screw base) lit as brightly as the lamp is, and the filter's curve where the light puts it right now.

## FX: SHUTTER

<p align="center"><img src="screenshots/shutter.png" width="320" alt="FX SHUTTER: a slotted strip going past the light; RATE 1/16, SLOT 50% OPEN, EDGE 30%, MIX 60%"></p>

A slotted disc spinning between the light and the sensor: it chops the sound on and off.

- **RATE**: on the tempo, **1/2** to **1/32** (with triplets), following **SWING** (GLO), so the first of every two
  slots stays open longer. Past 1/32 it runs free at **12, 30, 70, 160 and 380 Hz**: from flutter into ring-mod tones.
- **SLOT**: how much of each step is open, 10 % to 90 %.
- **EDGE**: how soft the slots' edges are. **HARD**: a clean chop. Soft: a pulse that swells, like a tremolo.
- **MIX**: how deep the chop goes. OFF: no shutter.

## FX: ROTOR

<p align="center"><img src="screenshots/rotor.png" width="320" alt="FX ROTOR: a horn seen from above, going round, L and R either side, NOW 0.51 HZ TO 0.51 HZ; SPEED 0.51 HZ, DEPTH 50%, WEIGHT 856 MS, MIX 100%"></p>

A horn spinning in a cabinet, heard by two microphones (left and right, a quarter turn apart). As it turns it comes
towards one ear and goes away from the other: the pitch sways (Doppler) and the level and stereo place move with it.

- **SPEED**: 0.3 Hz (a slow sway) to 9 Hz (a fast warble).
- **DEPTH**: how far the pitch and level swing.
- **WEIGHT**: how long the horn takes to change speed, from **130 ms** to **6 s**. Turn SPEED up and down with a
  heavy horn to get the classic slow-to-fast ramp. POWER CUT stops the horn too, and it spins back up with its weight.
- **MIX**: how much of the horn you hear. OFF: no rotor.

## LFO

<p align="center"><img src="screenshots/lfo.png" width="320" alt="LFO ON: a sine wave and a dot where the LFO is; TARGET PITCH, RATE 0.24 HZ, DEPTH 40%, SHAPE SINE"></p>

**TARGET**:

- **PITCH**: up to a semitone either way, pushing the motors' target, so the motors' weight smooths the vibrato
  (with weak TORQUE a fast LFO barely gets through).
- **RING**: the sensor moves in and out, up to a ring either way.
- **FOCUS**: the sensor's distance, three blur steps either way.
- **ROTOR**: the horn's speed, ±50 %.

**RATE** 0.02–10 Hz, **DEPTH**, **SHAPE** (SINE, TRIANGLE, SQUARE, RANDOM). LFO again: on / off.

## ARP

<p align="center"><img src="screenshots/arp.png" width="320" alt="ARP ON: the held notes as steps, the one sounding lit; PATTERN UP, RATE 1/16, RANGE 1 OCTAVE, GATE 60%"></p>

**PATTERN** (UP, DOWN, UP DOWN, RANDOM, AS PLAYED), **RATE**, **RANGE** (1 to 3 octaves), **GATE**. ARP again: on / off.
The ARP follows **SWING** (GLO). With weak TORQUE and BRAKE OFF the arpeggio's notes slide into each other, because a
motor that hasn't stopped glides from its last note.

**Hold ARP: LATCH** (the title says ARP  LATCH, and it also turns the ARP on). Let go of the keys and the arpeggio
goes on, so both your hands are free for the knobs. The next notes you play, once every key is up, start a new
arpeggio. Hold ARP again: LATCH off. LATCH is saved with the sound.

## SEQ and the motion lanes

<p align="center"><img src="screenshots/seq.png" width="320" alt="SEQ running: five notes and a motion lane; RATE 1/16, GATE 60%, LENGTH 5 STEPS, MOTION AS RECORDED"></p>

**REC** with the transport stopped, then keys: notes, one step each (**SEL**: a rest). Then **PLAY**. With PLAY running
and REC on, every knob you turn is recorded into one of **4 motion lanes** and played back on every pass: record RING,
FOCUS, TORQUE, the SHUTTER's MIX... RATE (1/8, 1/16, 1/32), GATE, LENGTH (1–32), MOTION (OFF, HALF, AS RECORDED,
DOUBLE, BACKWARDS). The SEQ follows **SWING**. The SEQ and the motion are not saved with the sound.

## GLO: the key, the scale, SWING, PURE and CONCERT

<p align="center"><img src="screenshots/glo.png" width="320" alt="GLO: the key C and the scale MINOR PENT on a keyboard, the swing marks top right; KEY C, SCALE MINOR PENT, SWING EVEN, PURE OFF"> <img src="screenshots/glo2.png" width="320" alt="GLO 2: TEMPO 100 BPM, CONCERT A = 440, MIDI CH OMNI, SYNC AUTO"></p>

- **KEY**: the tonic. Turning it moves the notes sounding with it.
- **The keyboard on GLO chooses the KEY** (on the GLO pages only: the keys play no notes there). The **SEQ and the ARP
  move with it**, by the nearest way. The footer says how far they moved.
- **The notes sounding move with the KEY too**, held with HOLD or not, whether you press a key on GLO or turn the KEY
  knob: their motors slide to the new notes (with their TORQUE and BOUNCE). Hold a chord with SEL, go to GLO and
  play the keys: the chord follows.
- **SCALE**: 48 scales (the classics, the modes, pentatonics, ragas, maqam-like, Japanese, just intonation...), the very
  last step after the keys, MIDI, the ARP and the SEQ: every key plays the nearest note of the scale. **CHROMATIC**
  plays every key as it is. ZOETROPE starts in **MINOR PENT**.
- **SWING**: of every two steps, the first is longer: **EVEN** (50 %) up to 75 % (a dotted feel). It moves the ARP, the
  SEQ and the SHUTTER (when it runs on the tempo). The two marks top right show the pair.
- **PURE**: each note tuned as a pure interval against the tonic, so chords ring without beating. OFF: the piano's
  tuning.
- **GLO 2**: **TEMPO** (the ARP, the SEQ, the SHUTTER), **CONCERT** (the whole instrument ±50 cents), **MIDI CH**,
  **SYNC** (AUTO: a MIDI clock leads; INTERNAL: ZOETROPE's own tempo).

## The sounds

| | |
| --- | --- |
| **FIRST TURN** | The GRADIENT disc between its inner and middle rings, a quick spin-up, a little wobble and brake. Where to start. |
| **LANTERN** | CRESCENT, soft focus, lit by the LAMP (it blooms with each chord), a slow ROTOR. |
| **FLICKER** | SLITS through the SHUTTER at 1/16: a pulsing, flickering tone. Try SWING. |
| **SPOKES** | The SPOKES disc sharp, strong TORQUE with a lot of BOUNCE, the LAMP resonant: a bouncy, hollow bass and lead. |
| **GALLOP** | TEETH on the ARP (UP DOWN, two octaves), weak TORQUE so the notes slide, the SHUTTER at 1/8. |
| **MOIRE CHOIR** | MOIRE on its outer ring, the LFO moving the sensor across the chord of rings, a wide ROTOR. |
| **WIND DOWN** | STAIRS, slow spin-up, a long BRAKE and a very slow POWER CUT, a lot of WOBBLE and a heavy ROTOR. Made for SEL. |
| **SLOW REEL** | COMB, blurred, slow and springy motors, a slow-glowing LAMP, the SHUTTER at 30 Hz: a growling reel. |

## Safe for your ears

The output goes through a DC blocker and a smooth peak limiter, with a hard stop at about −6 dB behind it. Below the
limiter nothing bends the sound: no soft clipping anywhere, so a chord stays clean. Every disc's print is as loud as
the others. The more motors sound at once, the quieter each one is, so a chord held with HOLD is about as loud as a
single note. The LAMP's PEAK turns down what goes into the filter, so its resonance doesn't get louder.

The sound check (`tests/sound_check.py`) plays everything turned up at once (four motors on the SPOKES' outer ring,
sharp, every effect at full, the LFO, a fast arp), with and without a POWER CUT, and five notes held in every sound:
the peak stays under the ceiling. The HOME light comes on while the limiter is pulling hard.

## MIDI

Notes in (on MIDI CH) play the motors; the keys go out.

- **CC 1** (mod wheel): LFO depth.
- **CC 20**: RING. **CC 21**: FOCUS. **CC 22**: TORQUE. **CC 23**: DISC.
- **CC 64** (sustain pedal): HOLD.
- **CC 80**: POWER CUT (64 and up: the power is off).
- **CC 7**: the volume.
- Program change: the sound. Clock in: the tempo and the transport (SYNC AUTO).
