#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""ZOETROPE's sound check: the firmware on the computer (the host build), driven through the FM-1's panel.

  python3 tests/sound_check.py

  PITCH     every key, the GRADIENT disc's inner ring (a sine), FOCUS sharp, WOBBLE off, the scale CHROMATIC: the pitch
            against the key, in cents
  TORQUE    TORQUE up: the motor is on its note within 40 ms; TORQUE down: still far under it after 300 ms
  BOUNCE    a motor driven from C4 to C5: BOUNCE up swings past C5 and comes back; BOUNCE off never goes past it
  BRAKE     BRAKE up: the pitch falls once the key is let go; BRAKE off: it stays
  HOLD      SEL tapped: the notes go on after the keys are let go; tapped again: they end. Five notes held in every
            sound: about as loud as one (within 6 dB), under the ceiling
  CUT       SEL held: the motors wind down (C4 falls under 60 Hz); let go: they spin back to C4 (within 4 cents)
  RING      the sensor on the GRADIENT's outer ring: three times the note; on MOIRE's outer ring: 1.5 times
  FOCUS     the SPOKES disc: FOCUS blurred is far duller than sharp
  ALIASING  the highest key on the SPOKES' outer ring, sharp: almost nothing between its harmonics
  EFFECTS   LAMP closed: duller; SHUTTER: gaps in the sound; ROTOR: left and right differ; each under the ceiling
  SWING     the ARP at 1/16, SWING 75 %: its notes come long, short, long, short (3 : 1); 50 %: even
  SOUNDS    every factory sound: a chord, then a phrase. LEVEL (RMS while it plays), PEAK, DC
  WORST     everything up: four motors on the SPOKES' outer ring, sharp, every effect full, the LFO, a fast arp
  LATCH     hold ARP: the arpeggio goes on once the keys are let go
  TRANSPOSE a key pressed on the GLO page moves the KEY, and the SEQ with it
  KEY       a note held with HOLD moves with the KEY too: a key pressed on GLO, the KEY knob
A scenario FAILS when PEAK > 17500 (the soft ceiling sits at 16000), the DC > 300, a pitch is off by more than 4 cents,
a sound is silent, or something above does not happen. The WAVs: build/host/check/."""
import array
import cmath
import math
import subprocess
import sys
import wave
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "build/host/check"
BIN = OUT / "dinghy"
FS = 44100

OCT_DN, OCT_UP, FX, SEL, ENV, LFO, EDIT, GLO, HOME, SAVE, ARP, SEQ, PLAY, REC = range(14)
E_SEL, E_ALG, K1, K2, K3, K4, E_PRE = range(7)
FACTORY = ["FIRST TURN", "LANTERN", "FLICKER", "SPOKES", "GALLOP", "MOIRE CHOIR", "WIND DOWN", "SLOW REEL"]
GRADIENT, SPOKES, MOIRE = 0, 1, 6
C4, E4, G4 = 1 << 7, 1 << 11, 1 << 14
fails = []


def build():
    OUT.mkdir(parents=True, exist_ok=True)
    subprocess.run(["cc", "-O2", "-Wall", "-Wno-unused-function", "-DDINGHY_HOST", '-DAPP_VER="check"',
                    "-Ifirmware/hal", "-Ifirmware/src", "-Ifirmware/gen", "-o", str(BIN), "firmware/src/dinghy.c"],
                   cwd=ROOT, check=True)


def run2(name, lines, end):
    script = OUT / f"{name}.txt"
    script.write_text("\n".join(lines + [f"{end} end"]) + "\n")
    subprocess.run([str(BIN), str(OUT / name), str(script)], cwd=ROOT, check=True, capture_output=True, text=True)
    with wave.open(str(OUT / f"{name}.wav")) as w:
        a = array.array("h", w.readframes(w.getnframes()))
    return a[0::2], a[1::2]


def run(name, lines, end):
    return run2(name, lines, end)[0]


def rms(x):
    return math.sqrt(sum(v * v for v in x) / len(x)) if x else 0.0


def seg(a, t0, t1):
    return a[int(t0 * FS):int(t1 * FS)]


def freq(x):
    """The frequency of a clean tone: upward zero crossings, interpolated."""
    c = []
    for i in range(1, len(x)):
        if x[i - 1] < 0 <= x[i]:
            c.append(i - 1 + (-x[i - 1]) / (x[i] - x[i - 1]))
    return (len(c) - 1) * FS / (c[-1] - c[0]) if len(c) > 2 else 0.0


def hz(midi):
    return 440 * 2 ** ((midi - 69) / 12)


def cents(f, ref):
    return 1200 * math.log2(f / ref) if f > 0 else -9999.0


def bright(x):
    """How bright: the RMS of the change from sample to sample against the RMS (a duller sound changes less)."""
    d = [x[i] - x[i - 1] for i in range(1, len(x))]
    return rms(d) / max(rms(x), 1.0)


def fft(x):
    n = len(x)
    if n == 1:
        return [complex(x[0])]
    e, o = fft(x[0::2]), fft(x[1::2])
    t = [cmath.exp(-2j * math.pi * k / n) * o[k] for k in range(n // 2)]
    return [e[k] + t[k] for k in range(n // 2)] + [e[k] - t[k] for k in range(n // 2)]


def check(ok, what):
    print(("  ok    " if ok else "  FAIL  ") + what)
    if not ok:
        fails.append(what)


def loud(x):
    """How loud it sounds: the 90th percentile of the RMS over 50 ms windows."""
    w = int(0.05 * FS)
    r = sorted(rms(x[i:i + w]) for i in range(0, len(x) - w, w))
    return r[int(len(r) * 0.9)] if r else 0.0


# PLAIN: the inner ring of GRADIENT (a sine), FOCUS sharp, WOBBLE off, the scale CHROMATIC, PURE off (the effects are
# off in the first sound already: the LAMP open, SHUTTER and ROTOR at MIX 0)
PLAIN = [f"100 enc {K2} -100", f"110 enc {K3} -100", "200 btn 6", f"210 enc {K2} -50", "300 btn 7", f"310 enc {K2} -4",
         f"320 enc {K4} -1", "400 btn 8"]
# ENV0: no attack, full sustain, no release (a note starts and ends at once: onsets are clear)
ENV0 = ["500 btn 4", f"510 enc {K1} -50", f"520 enc {K3} 50", f"530 enc {K4} -50", "540 btn 8"]


def pitch():
    print("PITCH")
    lines, t = list(PLAIN), 1000
    for k in range(27):
        lines += [f"{t} keys {1 << k}", f"{t + 500} keys 0"]
        t += 600
    a = run("pitch", lines, t + 200)
    worst = 0.0
    for k in range(27):
        t0 = 1.0 + k * 0.6
        c = cents(freq(seg(a, t0 + 0.25, t0 + 0.48)), hz(53 + k))
        worst = max(worst, abs(c))
        if abs(c) > 4:
            print(f"    key {k}: {c:+.1f} cents")
    check(worst <= 4, f"27 keys: the worst {worst:.1f} cents off")


def torque():
    print("TORQUE")
    fast = run("torque_fast", PLAIN + ENV0 + [f"600 enc {K4} 50", "1000 keys 0x80", "2000 keys 0"], 2200)
    slow = run("torque_slow", PLAIN + ENV0 + [f"600 enc {K4} -50", "1000 keys 0x80", "2000 keys 0"], 2200)
    cf = cents(freq(seg(fast, 1.04, 1.12)), hz(60))
    cs = cents(freq(seg(slow, 1.30, 1.36)), hz(60))
    check(abs(cf) < 10, f"TORQUE up (8 ms): on C4 40 ms after the key ({cf:+.1f} cents)")
    check(cs < -200, f"TORQUE down (4 s): 300 ms after the key still far under C4 ({cs:+.0f} cents)")


def glide_track(a, t0, t1, ref):
    """The pitch every 12 ms between t0 and t1, in cents against ref."""
    out, w = [], 0.024
    t = t0
    while t + w <= t1:
        f = freq(seg(a, t, t + w))
        out.append(cents(f, ref) if f else -9999.0)
        t += 0.012
    return out


def bounce():
    print("BOUNCE")
    # BRAKE off (a released motor keeps its speed); C4, let go, then C5 on the same motor: it is driven up an octave
    base = PLAIN + ENV0 + ["600 btn 6", f"610 enc {K1} -50", f"620 btn 8", f"630 enc {K4} -10",
                           "1000 keys 0x80", "1600 keys 0", f"1700 keys {1 << 19}", "3200 keys 0"]
    up = run("bounce_up", base + ["640 btn 6", f"650 enc {K4} 50", "660 btn 8"], 3400)
    off = run("bounce_off", base + ["640 btn 6", f"650 enc {K4} -50", "660 btn 8"], 3400)
    tu, to = glide_track(up, 1.72, 3.1, hz(72)), glide_track(off, 1.72, 3.1, hz(72))
    over_u, over_o = max(tu), max(to)
    end_u, end_o = cents(freq(seg(up, 2.9, 3.15)), hz(72)), cents(freq(seg(off, 2.9, 3.15)), hz(72))
    check(over_u > 60 and abs(end_u) < 5, f"BOUNCE 100 %: swings {over_u:.0f} cents past C5, settles ({end_u:+.1f})")
    check(over_o < 8 and abs(end_o) < 5, f"BOUNCE off: never past C5 ({over_o:+.1f} cents at most), settles ({end_o:+.1f})")


def brake():
    print("BRAKE")
    lng = ["500 btn 4", f"510 enc {K4} 50", "520 btn 8"]   # (a long RELEASE: the note goes on sounding as it falls)
    on = run("brake_on", PLAIN + lng + ["600 btn 6", f"610 enc {K1} 50", "620 btn 8", "1000 keys 0x80", "1500 keys 0"], 2000)
    off = run("brake_off", PLAIN + lng + ["600 btn 6", f"610 enc {K1} -50", "620 btn 8", "1000 keys 0x80", "1500 keys 0"], 2000)
    c_on = cents(freq(seg(on, 1.56, 1.66)), hz(60))
    c_off = cents(freq(seg(off, 1.56, 1.66)), hz(60))
    check(c_on < -1200, f"BRAKE up (40 ms): 60 ms after the key is let go, more than an octave down ({c_on:+.0f} cents)")
    check(abs(c_off) < 5, f"BRAKE off: the pitch stays as the note fades ({c_off:+.1f} cents)")


def hold():
    print("HOLD")
    a = run("hold", PLAIN + ["500 btn 3", "1000 keys 0x80", "1500 keys 0", "3000 btn 3"], 5000)
    held, gone = rms(seg(a, 2.0, 2.9)), rms(seg(a, 4.2, 4.9))
    check(held > 500 and gone < 30, f"SEL: the note goes on with the key let go (RMS {held:.0f}); SEL again: it ends ({gone:.0f})")
    for i, name in enumerate(FACTORY):
        pre = [f"100 enc {E_PRE} {i}"] if i else []
        one = run(f"hold1_{i}", pre + ["1000 keys 0x80", "5000 keys 0"], 5500)
        keys = [1, 1 << 3, 1 << 26, 1 << 12, 1 << 4]
        lines = pre + ["800 btn 3"]
        for k, bit in enumerate(keys):
            lines += [f"{1000 + k * 200} keys {bit}", f"{1100 + k * 200} keys 0"]
        five = run(f"hold5_{i}", lines, 5500)
        a1, b1 = loud(seg(one, 2.5, 5.0)), loud(seg(five, 2.5, 5.0))
        pk = max(abs(v) for v in five)
        db = 20 * math.log10(max(b1, 1) / max(a1, 1))
        check(db < 6 and pk <= 17500, f"{name:14s} five notes held: {db:+.1f} dB against one note, PEAK {pk}")


def cut():
    print("POWER CUT")
    a = run("cut", PLAIN + ["1000 keys 0x80", "1600 btndown 3", "3600 btnup 3", "5000 keys 0"], 5200)
    before = cents(freq(seg(a, 1.3, 1.55)), hz(60))
    down = freq(seg(a, 3.0, 3.55))
    back = cents(freq(seg(a, 4.6, 4.95)), hz(60))
    check(abs(before) < 4 and 0 <= down < 60 and abs(back) < 4,
          f"C4 ({before:+.1f} cents); SEL held 2 s: down to {down:.1f} Hz; let go: back on C4 ({back:+.1f} cents)")
    pk = max(abs(v) for v in a)
    check(pk <= 17500, f"POWER CUT: PEAK {pk}")


def ring():
    print("RING")
    g = run("ring_outer", PLAIN + [f"600 enc {K2} 100", "1000 keys 0x80", "2000 keys 0"], 2200)
    c = cents(freq(seg(g, 1.3, 1.9)), hz(60) * 3)
    check(abs(c) < 4, f"GRADIENT, the outer ring: three times C4 ({c:+.1f} cents)")
    m = run("ring_moire", PLAIN + [f"600 enc {K1} {MOIRE}", f"610 enc {K2} 100", "1000 keys 0x80", "2000 keys 0"], 2200)
    c = cents(freq(seg(m, 1.3, 1.9)), hz(60) * 1.5)
    check(abs(c) < 4, f"MOIRE, the outer ring: 1.5 times C4 ({c:+.1f} cents)")
    mid = run("ring_mid", PLAIN + [f"600 enc {K2} 25", "1000 keys 0x80", "2000 keys 0"], 2200)
    pk = max(abs(v) for v in mid)
    check(rms(seg(mid, 1.3, 1.9)) > 1000 and pk <= 17500, f"between two rings: both read, PEAK {pk}")


def focus():
    print("FOCUS")
    s = run("focus_sharp", PLAIN + [f"600 enc {K1} {SPOKES}", "1000 keys 0x80", "2000 keys 0"], 2200)
    b = run("focus_blur", PLAIN + [f"600 enc {K1} {SPOKES}", f"610 enc {K3} 100", "1000 keys 0x80", "2000 keys 0"], 2200)
    bs, bb = bright(seg(s, 1.3, 1.9)), bright(seg(b, 1.3, 1.9))
    check(bs > bb * 3, f"SPOKES: FOCUS sharp {bs:.3f}, blurred {bb:.3f} (brightness)")
    check(rms(seg(b, 1.3, 1.9)) > rms(seg(s, 1.3, 1.9)) * 0.5, "FOCUS blurred: about as loud as sharp")


def aliasing():
    print("ALIASING")
    a = run("alias", PLAIN + [f"600 enc {K1} {SPOKES}", f"610 enc {K2} 100", "700 btn 1", "750 btn 1",
                              f"1000 keys {1 << 26}", "2500 keys 0"], 2700)
    x = list(seg(a, 1.4, 1.4 + 8192 / FS))
    n = len(x)
    w = [0.5 - 0.5 * math.cos(2 * math.pi * i / (n - 1)) for i in range(n)]
    X = fft([v * wi for v, wi in zip(x, w)])
    p = [abs(c) ** 2 for c in X[:n // 2]]
    f0 = hz(53 + 26 + 24)                       # (the highest key, two octaves up)
    on = set()
    k = 1
    while k * f0 < FS / 2:
        b = round(k * f0 * n / FS)
        on.update(range(b - 4, b + 5))
        k += 1
    harm = sum(p[i] for i in range(len(p)) if i in on)
    rest = sum(p[i] for i in range(4, len(p)) if i not in on)
    db = 10 * math.log10(max(rest, 1e-9) / max(harm, 1e-9))
    check(db < -30, f"{f0:.0f} Hz, the SPOKES' outer ring (x5), sharp: between the harmonics {db:.1f} dB")


def effects():
    print("EFFECTS")
    note = [f"600 enc {K1} {SPOKES}", "1000 keys 0x80", "2500 keys 0"]
    dry = run("fx_dry", PLAIN + note, 2800)
    lamp = run("fx_lamp", PLAIN + note + ["700 btn 2", f"710 enc {K1} -30", f"720 enc {K2} -50", "730 btn 8"], 2800)
    check(bright(seg(lamp, 1.3, 2.3)) < bright(seg(dry, 1.3, 2.3)) * 0.6,
          f"LAMP closed: duller ({bright(seg(lamp, 1.3, 2.3)):.3f} against {bright(seg(dry, 1.3, 2.3)):.3f})")
    sh = run("fx_shut", PLAIN + note + ["700 btn 2", "710 btn 2", f"720 enc {K4} 50", "730 btn 8"], 2800)
    w = int(0.004 * FS)
    env = [rms(sh[i:i + w]) for i in range(int(1.3 * FS), int(2.3 * FS), w)]
    check(min(env) < max(env) * 0.1, f"SHUTTER: gaps in the sound (the quietest 4 ms {min(env):.0f}, the loudest {max(env):.0f})")
    L, R = run2("fx_rot", PLAIN + note + ["700 btn 2", "710 btn 2", "720 btn 2", f"730 enc {K4} 50", f"740 enc {K1} 30", "750 btn 8"], 2800)
    l, r = seg(L, 1.3, 2.3), seg(R, 1.3, 2.3)
    diff = rms([a - b for a, b in zip(l, r)]) / max(rms(l), 1)
    check(diff > 0.2, f"ROTOR: left and right differ ({diff:.2f} of the level)")
    for name, x in (("LAMP", lamp), ("SHUTTER", sh), ("ROTOR", L)):
        pk = max(abs(v) for v in x)
        check(pk <= 17500, f"{name} alone: PEAK {pk}")


def onsets(x, t0, t1, thr=1500):
    """The moments (s) the sound rises out of silence."""
    a, out, n = seg(x, t0, t1), [], int(0.001 * FS)
    quiet = True
    for i in range(0, len(a) - n, n):
        m = max(abs(v) for v in a[i:i + n])
        if quiet and m > thr:
            out.append(t0 + i / FS)
            quiet = False
        elif m < 100:
            quiet = True
    return out


def swing():
    print("SWING")
    arp = ENV0 + ["600 btn 10", "610 btn 10", f"620 enc {K4} -10", "700 btn 8"]   # (ARP on, 1/16, its GATE 50 %)
    res = []
    for sw in (50, 75):
        lines = PLAIN + arp + ["800 btn 7", f"810 enc {K3} {sw - 50}", "820 btn 8", f"1000 keys 0x80", "4000 keys 0"]
        a = run(f"swing{sw}", lines, 4200)
        on = onsets(a, 1.2, 3.9)
        d = [on[i + 1] - on[i] for i in range(len(on) - 1)]
        ev, od = d[0::2], d[1::2]
        if len(ev) < 4 or len(od) < 4:
            check(False, f"SWING {sw} %: the ARP's notes heard ({len(on)})")
            continue
        r = (sum(ev) / len(ev)) / (sum(od) / len(od))
        r = max(r, 1 / r)
        res.append(r)
        want = sw / (100 - sw)
        check(abs(r - want) < want * 0.15, f"SWING {sw} %: long : short = {r:.2f} (want {want:.2f}), {len(on)} notes")


def measure(name, a, t0, t1):
    s = seg(a, t0, t1)
    lev, peak, dc, ld = rms(s), max(abs(v) for v in a), sum(s) / max(1, len(s)), loud(s)
    ok = peak <= 17500 and abs(dc) <= 300 and ld > 600
    check(ok, f"{name:15s} LOUD {ld:6.0f}  LEVEL {lev:6.0f}  PEAK {peak:6d}  DC {dc:+5.0f}")
    return ld


def sounds():
    print("SOUNDS")
    phrase = [C4, E4, G4, 1 << 19, G4, 1 << 9, C4]
    levels = []
    for i, name in enumerate(FACTORY):
        lines = [f"100 enc {E_PRE} {i}"] if i else []
        lines += [f"1000 keys {C4 | E4 | G4}", "3500 keys 0"]
        t = 4000
        for k in phrase:
            lines += [f"{t} keys {k}"]
            t += 450
        lines += [f"{t} keys 0"]
        a = run(f"sound{i}", lines, t + 3000)
        levels.append(measure(name, a, 1.0, t / 1000))
    lo, hi = min(levels), max(levels)
    check(hi / lo < 4, f"the sounds as loud as each other within 12 dB ({20 * math.log10(hi / lo):.1f} dB apart)")


def worst():
    print("WORST")
    lines = [f"100 enc {K1} {SPOKES}", f"120 enc {K2} 100", f"140 enc {K3} -100", f"150 enc {K4} 50",
             "200 btn 6", f"210 enc {K2} 50", f"220 enc {K4} 50",
             "300 btn 2", f"310 enc {K1} -30", f"320 enc {K2} 50", f"330 enc {K4} 50",
             "400 btn 2", f"410 enc {K2} 40", f"420 enc {K4} 50",
             "500 btn 2", f"510 enc {K1} 50", f"520 enc {K2} 50", f"530 enc {K4} 50",
             "600 btn 5", "620 btn 5", f"640 enc {K3} 50", f"650 enc {K1} 1",
             "700 btn 10", "750 btn 10", f"760 enc {K2} 6", f"770 enc {K3} 2",
             "800 btn 8", "900 btn 3", "1500 keys 0x84881"]
    a = run("worst", lines + ["9000 keys 0", "9100 btn 3"], 12000)
    measure("EVERYTHING", a, 2.0, 9.0)
    b = run("worst_cut", lines + ["4000 btndown 3", "6000 btnup 3", "9000 keys 0", "9100 btn 3"], 12000)
    measure("EVERYTHING CUT", b, 2.0, 9.0)


def latch():
    print("LATCH")
    base = PLAIN + ["1000 btn 10", "1050 btn 10"]
    on = run("latch", base + ["1100 btndown 10", "1900 btnup 10", f"2000 keys {1 << 12}", "2300 keys 0"], 4500)
    off = run("nolatch", base + [f"2000 keys {1 << 12}", "2300 keys 0"], 4500)
    a, b = rms(seg(on, 3.0, 4.2)), rms(seg(off, 3.0, 4.2))
    check(a > 300 and b < a / 50, f"hold ARP: the ARP plays on after the keys are let go (RMS {a:.0f}; unlatched: {b:.0f})")


def onset_freqs(x, t0, t1):
    """The pitch of each note between t0 and t1 that starts out of silence (from 30 to 80 ms into it)."""
    a, out, i, n = seg(x, t0, t1), [], 0, int(0.005 * FS)
    while i < len(a) - int(0.12 * FS):
        if max(abs(v) for v in a[i:i + n]) > 1000 and (i < n or max(abs(v) for v in a[i - n:i]) < 50):
            f = freq(a[i + int(0.03 * FS):i + int(0.08 * FS)])
            if f:                               # (a note already ending where the window begins: not heard)
                out.append(f)
            i += int(0.12 * FS)
        else:
            i += n
    return out


def transpose():
    print("TRANSPOSE")
    lines = PLAIN + ["600 btn 4", f"620 enc {K4} -50", f"640 enc {K3} 50",   # (ENV: no release, full sustain)
                     "650 btn 8", f"660 enc {K4} 50",                         # (TORQUE up: on the note at once)
                     "900 btn 11", f"920 enc {K1} -1", f"950 enc {K2} -2", "1000 btn 13", f"1100 keys {1 << 12}",
                     "1200 keys 0", "1300 btn 13", "1400 btn 12", "4000 btn 7", f"4100 keys {1 << 21}", "4200 keys 0"]
    a = run("transpose", lines, 7500)
    f0, f1 = onset_freqs(a, 1.5, 3.9), onset_freqs(a, 4.6, 7.4)
    if not f0 or not f1:
        check(False, f"the SEQ plays, before and after the key on GLO ({len(f0)} and {len(f1)} notes heard)")
        return
    c = 1200 * math.log2(sum(f1) / len(f1) / (sum(f0) / len(f0)))
    check(abs(c - 200) < 5, f"a key on GLO (D, the key was C): the SEQ from {f0[0]:.1f} Hz to {f1[0]:.1f} Hz, {c:+.0f} cents (want +200)")


def keyshift():
    print("KEY: THE HELD NOTES")
    # C4 held with HOLD; on GLO, the key D pressed (the held note moves +2), then the KEY knob one up (+1 more)
    lines = PLAIN + [f"600 enc {K4} 50", "700 btn 3", "1000 keys 0x80", "1300 keys 0", "2000 btn 7",
                     f"2500 keys {1 << 9}", "2600 keys 0", f"3500 enc {K1} 1", "4600 btn 3"]
    a = run("keyshift", lines, 5000)
    c0 = cents(freq(seg(a, 1.5, 1.9)), hz(60))
    c1 = cents(freq(seg(a, 3.0, 3.4)), hz(60))
    c2 = cents(freq(seg(a, 4.0, 4.4)), hz(60))
    check(abs(c0) < 4 and abs(c1 - 200) < 4 and abs(c2 - 300) < 4,
          f"C4 held ({c0:+.1f} cents); the key D on GLO: it moves to D4 ({c1:+.0f}, want +200); KEY one up: {c2:+.0f} (want +300)")


build()
only = sys.argv[1:]
for f in (pitch, torque, bounce, brake, hold, cut, ring, focus, aliasing, effects, swing, sounds, worst, latch, transpose,
          keyshift):
    if not only or f.__name__ in only:
        f()
print("\n" + ("ALL PASSED" if not fails else f"{len(fails)} FAILED"))
sys.exit(1 if fails else 0)
