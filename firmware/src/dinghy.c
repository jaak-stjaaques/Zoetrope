/* SPDX-License-Identifier: GPL-3.0-only */
/* ZOETROPE: an FM-1 firmware on Dinghy. Four motors spin printed discs in front of a light sensor: the sensor's reading
 * is the sound. A key drives a motor to its note; the motor has weight, so it spins up, may swing past and settle, slows
 * down when let go. RING moves the sensor across the disc's rings, FOCUS blurs what it reads. Then three effects in
 * series: a lamp-lit filter, a shutter, a rotor. The scale comes last.
 *
 *   HOME  DISC, RING, FOCUS, TORQUE
 *   EDIT  MOTORS: BRAKE, WOBBLE, CUT (how fast POWER CUT winds them down), BOUNCE
 *   ENV   ATTACK, DECAY, SUSTAIN, RELEASE
 *   FX    three pages (FX again), the effects in the order the sound goes through them: LAMP (BASE, SENSE, GLOW, PEAK),
 *         SHUTTER (RATE, SLOT, EDGE, MIX), ROTOR (SPEED, DEPTH, WEIGHT, MIX)
 *   LFO   TARGET, RATE, DEPTH, SHAPE. LFO again: on / off
 *   ARP   PATTERN, RATE, RANGE, GATE. ARP again: on / off, hold: LATCH
 *   SEQ   32 steps of notes, and MOTION (4 lanes of recorded knob moves). RATE, GATE, LENGTH, MOTION
 *   GLO   KEY, SCALE, SWING, PURE (GLO again: TEMPO, CONCERT, MIDI CH, SYNC)
 *   SEL   tap: HOLD (the motors stay driven; tap again to let them go). Hold it: POWER CUT (the motors wind down, and
 *         spin back up when you let go)
 *   SELECT the EDIT page (on FX: the effect).  ALGORITHM the DISC.  PRESETS the sounds.  SAVE into a USER slot
 *
 * The files: zoetrope.h (the motors, the discs, the lamp, the shutter, the rotor, the limiter; the audio interrupt),
 * scale.h (the scales), this file (the keys, the sounds, the motion lanes, the pages). platform.c and the kit_*.h are
 * Dinghy's. */
#include <stdint.h>
#define APP_NAME "ZOETROPE"
static void app_idle(void);
static void clock_rt(uint32_t st);
#define LCD_IDLE app_idle                       /* while the screen's DMA runs: MIDI in */
#define MIDI_RT_HOOK(st) clock_rt(st)           /* clock and transport as they arrive: kit_clock.h */
#define LCD_MIRROR 1                            /* FM-1 Mirror: kit_mirror.h */
#define CV_MAX (240u * 150u)
#define BACKUP_TAG0 'Z'
#define BACKUP_TAG1 'T'
#include "platform.c"
#if BOARD_SMK37
#include "smk_wheel.h"
#endif

#include "kit_clock.h"
#include "zoetrope.h"
#include "scale.h"

static void live_note(uint32_t on, uint32_t note, uint32_t vel);
static void live_panic(void);
static void midi_program(uint32_t p);
static void midi_cc(uint32_t n, uint32_t v);
#define MIDI_NOTE(on, note, vel) live_note(on, note, vel)
#define MIDI_PANIC() live_panic()
#define MIDI_PROGRAM(p) midi_program(p)
#define MIDI_CC(n, v) midi_cc(n, v)
#include "kit_midi.h"

static void app_audio(int32_t *out, uint32_t frames)
{
    clock_audio(frames);
    zoetrope_block(out, frames);
    int32_t vol = midi_vol_q15();
    for (uint32_t i = 0; i < 2u * frames; i++) out[i] = (out[i] * (vol >> 2)) >> 13;
}

#include "kit_mirror.h"
#define BACKUP_STOP() (live_panic(), clock_stop())
#include "kit_backup.h"

/* ---------------------------------------------------------------------------------------------- settings
 * How you play, not the sound: the key, the scale, the tempo... SAVE keeps them with the MIDI settings. */
#define LONG_MS 700u
#define PUSH_MS 250u                            /* SEL held this long: POWER CUT */
#define SET_VER 1u
static struct {
    uint8_t ver, ch, sync_int, tempo, key, scale, swing, pure;   /* SWING: 50 .. 75 % */
    int8_t octave, concert;                     /* OCT- / OCT+; CONCERT: the whole instrument, in cents */
    uint8_t pad[2];
} set = {SET_VER, 0, 0, 100, 0, 4, 50, 0, 0, 0, {0, 0}};

static char *put_num(char *p, int32_t v, int sign)
{
    char tmp[12];
    uint32_t n = 0, u = (uint32_t)(v < 0 ? -v : v);
    if (v < 0) *p++ = '-';
    else if (sign && v > 0) *p++ = '+';
    do { tmp[n++] = (char)('0' + u % 10u); u /= 10u; } while (u);
    while (n) *p++ = tmp[--n];
    *p = 0;
    return p;
}

static char *put_str(char *p, const char *s)
{
    while (*s) *p++ = *s++;
    *p = 0;
    return p;
}

static const char *const pc_names[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};

/* PURE: each degree of the key as a pure interval against the tonic (5-limit; the minor 7th 9:5), in cents */
static const int8_t pure_cents[12] = {0, 12, 4, 16, -14, -2, -10, 2, 14, -16, 18, -12};

static void scale_apply(void)
{
    scale_select(set.scale);
    scale_now.transpose = (int8_t)set.key;
}

/* a pitch -> PURE (on a chromatic keyboard: the interval against the tonic) and CONCERT */
static int32_t finish_pitch(int32_t p)
{
    int32_t pc = (((p + 128) >> 8) - (SCALE_BASE + set.key) + 1200) % 12;
    if (set.pure && !scales[scale_now.scale].cents[pc]) p += pure_cents[pc] * 256 / 100;
    return p + set.concert * 256 / 100;
}
/* a played note -> the pitch that sounds: the nearest note of the scale */
static int32_t snap_pitch(int32_t note) { return finish_pitch(scale_step_pitch(scale_note_step(note))); }
static int8_t xpose;                            /* GLO: the keys moved the key by this (the SEQ and the ARP follow) */
static int32_t seq_pitch_of(uint8_t note) { return snap_pitch(note + xpose); }
static int32_t lowest_note(void) { return 53 + 12 * set.octave; }   /* F3 (the lowest key), by OCT- / OCT+ */

/* ---------------------------------------------------------------------------------------------- the sound
 * Every setting of a sound is one byte in pat.v[]: the pages, SAVE, the motion lanes all work on it by number. */
enum {
    PR_DISC = 0, PR_RING, PR_FOCUS, PR_TORQUE,
    PR_BRAKE, PR_WOBBLE, PR_CUT, PR_BOUNCE,
    PR_ATK, PR_DEC, PR_SUS, PR_REL,
    PR_LAMP_BASE, PR_LAMP_SENSE, PR_LAMP_GLOW, PR_LAMP_PEAK,
    PR_SH_RATE, PR_SH_SLOT, PR_SH_EDGE, PR_SH_MIX,
    PR_RO_SPEED, PR_RO_DEPTH, PR_RO_WEIGHT, PR_RO_MIX,
    PR_LFO_TGT, PR_LFO_RATE, PR_LFO_DEPTH, PR_LFO_SHAPE, PR_LFO_ON,
    PR_ARP_PAT, PR_ARP_RATE, PR_ARP_OCT, PR_ARP_GATE, PR_ARP_ON, PR_ARP_LATCH,
    NPARAM
};
typedef struct { uint8_t lo, hi, step; } pdef_t;
static const pdef_t pdef[NPARAM] = {
    {0, DISCS - 1, 1}, {0, 100, 1}, {0, 100, 1}, {0, 100, 2},
    {0, 100, 2}, {0, 100, 2}, {0, 100, 2}, {0, 100, 2},
    {0, 100, 2}, {0, 100, 2}, {0, 100, 2}, {0, 100, 2},
    {0, 100, 2}, {0, 100, 2}, {0, 100, 2}, {0, 100, 2},
    {0, SH_RATES - 1, 1}, {10, 90, 2}, {0, 100, 2}, {0, 100, 2},
    {0, 100, 2}, {0, 100, 2}, {0, 100, 2}, {0, 100, 2},
    {0, LFO_TARGETS - 1, 1}, {0, 100, 2}, {0, 100, 2}, {0, LFO_SHAPES - 1, 1}, {0, 1, 1},
    {0, ARP_PATTERNS - 1, 1}, {0, ARP_RATES - 1, 1}, {1, 3, 1}, {5, 100, 5}, {0, 1, 1}, {0, 1, 1},
};
static uint8_t param_discrete(uint8_t id) { return pdef[id].hi - pdef[id].lo < 25u; }

typedef struct { uint8_t v[NPARAM]; uint8_t pad[48 - NPARAM]; } patch_t;
static patch_t pat;

static const uint8_t defaults[NPARAM] = {
    0, 20, 30, 70,
    30, 14, 40, 30,
    4, 40, 80, 46,
    100, 40, 40, 20,
    4, 50, 30, 0,
    30, 50, 50, 0,
    LT_PITCH, 40, 20, LS_SINE, 0,
    AP_UP, 4, 1, 60, 0, 0,
};

#define FACTORY 8u
#define USERS 8u
static const char *const factory_names[FACTORY] = {
    "FIRST TURN", "LANTERN", "FLICKER", "SPOKES", "GALLOP", "MOIRE CHOIR", "WIND DOWN", "SLOW REEL"
};
/* a factory sound: the defaults, then these settings changed (number, value; 0xFF ends it) */
static const uint8_t factory_diff[FACTORY][48] = {
    {0xFF},
    {PR_DISC, 5, PR_RING, 40, PR_FOCUS, 46, PR_TORQUE, 56, PR_LAMP_BASE, 48, PR_LAMP_SENSE, 64, PR_LAMP_GLOW, 62,
     PR_LAMP_PEAK, 30, PR_RO_MIX, 40, PR_RO_SPEED, 16, PR_ATK, 20, PR_REL, 62, 0xFF},
    {PR_DISC, 3, PR_RING, 30, PR_FOCUS, 20, PR_SH_MIX, 90, PR_SH_RATE, 4, PR_SH_SLOT, 40, PR_SH_EDGE, 12,
     PR_LAMP_BASE, 72, PR_LAMP_SENSE, 30, PR_RO_MIX, 20, 0xFF},
    {PR_DISC, 1, PR_RING, 0, PR_FOCUS, 16, PR_TORQUE, 86, PR_BOUNCE, 60, PR_LAMP_BASE, 58, PR_LAMP_SENSE, 70,
     PR_LAMP_GLOW, 30, PR_LAMP_PEAK, 40, PR_SUS, 50, PR_REL, 30, 0xFF},
    {PR_DISC, 2, PR_RING, 24, PR_TORQUE, 42, PR_BOUNCE, 50, PR_ARP_ON, 1, PR_ARP_PAT, AP_UPDOWN, PR_ARP_OCT, 2,
     PR_SH_MIX, 50, PR_SH_RATE, 2, PR_SH_SLOT, 60, PR_RO_MIX, 30, PR_LAMP_BASE, 80, 0xFF},
    {PR_DISC, 6, PR_RING, 100, PR_FOCUS, 40, PR_TORQUE, 30, PR_LFO_ON, 1, PR_LFO_TGT, LT_RING, PR_LFO_RATE, 16,
     PR_LFO_DEPTH, 60, PR_RO_MIX, 50, PR_RO_SPEED, 20, PR_RO_DEPTH, 60, PR_ATK, 40, PR_REL, 70, 0xFF},
    {PR_DISC, 4, PR_RING, 50, PR_TORQUE, 20, PR_BRAKE, 10, PR_CUT, 10, PR_WOBBLE, 40, PR_RO_MIX, 60,
     PR_RO_SPEED, 70, PR_RO_WEIGHT, 80, PR_REL, 76, 0xFF},
    {PR_DISC, 7, PR_RING, 36, PR_FOCUS, 60, PR_TORQUE, 10, PR_WOBBLE, 30, PR_BOUNCE, 70, PR_LAMP_BASE, 56,
     PR_LAMP_SENSE, 50, PR_LAMP_GLOW, 80, PR_SH_RATE, 8, PR_SH_MIX, 40, PR_SH_EDGE, 60, PR_REL, 80, 0xFF},
};

static struct { uint32_t magic; patch_t user[USERS]; } store;
#define PRESET_MAGIC 0x3154455Au                /* "ZET1" */
#define PRESET_BLOB 0u
static uint8_t preset, last_user = FACTORY;

static void preset_name(uint8_t p, char *b)
{
    if (p < FACTORY) { put_str(b, factory_names[p]); return; }
    put_str(b, "USER ");
    b[5] = (char)('1' + p - FACTORY);
    b[6] = 0;
}

static int patch_ok(const patch_t *s)           /* a sound read from flash, checked value by value */
{
    for (uint32_t i = 0; i < NPARAM; i++) if (s->v[i] < pdef[i].lo || s->v[i] > pdef[i].hi) return 0;
    return 1;
}

static void factory_patch(uint8_t i, patch_t *p)
{
    for (uint32_t k = 0; k < sizeof p->pad; k++) p->pad[k] = 0;
    for (uint32_t k = 0; k < NPARAM; k++) p->v[k] = defaults[k];
    const uint8_t *d = factory_diff[i % FACTORY];
    for (uint32_t k = 0; k + 1u < sizeof factory_diff[0] && d[k] != 0xFF; k += 2)
        if (d[k] < NPARAM) p->v[d[k]] = d[k + 1];
}

static void preset_load(uint8_t p)
{
    if (p >= FACTORY + USERS) p = 0;
    preset = p;
    patch_t next;
    if (p < FACTORY) factory_patch(p, &next);
    else { next = store.user[p - FACTORY]; if (!patch_ok(&next)) factory_patch(p % FACTORY, &next); }
    pat = next;
    if (p >= FACTORY) last_user = p;
}

static void presets_init(void)
{
    if (blob_load(PRESET_BLOB, &store, sizeof store) < 0 || store.magic != PRESET_MAGIC) {
        store.magic = PRESET_MAGIC;
        for (uint32_t i = 0; i < USERS; i++) factory_patch((uint8_t)i, &store.user[i]);
    }
    for (uint32_t i = 0; i < USERS; i++) if (!patch_ok(&store.user[i])) factory_patch((uint8_t)i, &store.user[i]);
}

static void held_publish(void);
static void midi_program(uint32_t p) { preset_load((uint8_t)(p % (FACTORY + USERS))); }

static const char *say_glo_key(char *msg);
/* a new KEY: the notes sounding (held with HOLD too) move with it, by the nearest way; their motors slide there */
static void key_shift(int32_t d) { if (d) note_send(3, 0, d * 256, 0); }
static void glo_key(uint8_t note)               /* a key on the GLO page: the new KEY; the SEQ, the ARP, the held notes move */
{
    int32_t pc = note % 12, d = (pc - (int32_t)set.key + 18) % 12 - 6;
    set.key = (uint8_t)pc;
    key_shift(d);
    xpose = (int8_t)(xpose + d);
    if (xpose > 12) xpose -= 12;
    if (xpose < -12) xpose += 12;
    scale_apply();
    held_publish();
}
static const char *say_glo_key(char *unused)    /* "KEY E  SEQ ARP +4" */
{
    static char m[32];
    (void)unused;
    char *p = put_str(put_str(m, "KEY "), pc_names[set.key % 12u]);
    if (xpose) put_num(put_str(p, "  SEQ ARP "), xpose, 1);
    return m;
}

/* ------------------------------------------------------------------------------------- the derived settings */
static uint32_t blocks_of(uint32_t ms) { uint32_t b = ms * 2756u / 1000u; return b ? b : 1u; }
static uint32_t lfo_mhz(void)                   /* 0.02 .. 10 Hz, in thousandths */
{
    uint32_t e = pat.v[PR_LFO_RATE] * 9u * 768u / 100u, oct = e / 768u;
    return ((20u * (exp2_q30[e % 768u] >> 14)) >> 16) << oct;
}
static uint32_t rotor_mhz(void)                 /* ROTOR SPEED: 0.3 .. 9 Hz, in thousandths */
{
    uint32_t e = pat.v[PR_RO_SPEED] * 3763u / 100u, oct = e / 768u;   /* (log2 30 = 4.9 octaves) */
    return ((300u * (exp2_q30[e % 768u] >> 14)) >> 16) << oct;
}
static uint32_t bpm_now(void) { uint32_t b = (clock_bpm10() + 5u) / 10u; return b < 30u ? 30u : b > 300u ? 300u : b; }
static const uint8_t seq_div_ix[] = {2, 4, 6};  /* SEQ RATE: 1/8, 1/16, 1/32 (arp_div's) */
static const char *const seq_rate_names[] = {"1/8", "1/16", "1/32"};
enum { MO_OFF, MO_HALF, MO_ONE, MO_DOUBLE, MO_BACK, MOTION_SPEEDS };
static const char *const motion_names[MOTION_SPEEDS] = {"OFF", "HALF", "AS RECORDED", "DOUBLE", "BACKWARDS"};
static struct { uint8_t rate, gate, motion, pad; } seqset = {1, 60, MO_ONE, 0};
/* the times the knobs set, as time_ms[] indexes */
static uint32_t torque_ix(uint8_t v) { return 6u + (100u - v) * 75u / 100u; }   /* TORQUE: spins up in 4 s .. 8 ms */
static uint32_t brake_ix(uint8_t v) { return 85u - (v - 1u) * 60u / 99u; }      /* BRAKE: stops in 6 s .. 40 ms */
static uint32_t cut_ix(uint8_t v) { return 89u - v * 48u / 100u; }              /* CUT: winds down in 8 s .. 150 ms */
static uint32_t glow_ix(uint8_t v) { return 26u + v * 47u / 100u; }             /* GLOW: 40 ms .. 3 s */
static uint32_t weight_ix(uint8_t v) { return 40u + v * 45u / 100u; }           /* WEIGHT: 130 ms .. 6 s */
static int32_t lamp_base_of(uint8_t v) { return (36 + v * 80 / 100) * 256; }    /* BASE: C2 .. about 10 kHz */

static void sound_publish(void)
{
    disc_ix = pat.v[PR_DISC];
    ring_q8 = pat.v[PR_RING] * 512 / 100;
    focus_q8 = pat.v[PR_FOCUS] * (int32_t)(NBLUR - 1u) * 256 / 100;
    /* TORQUE: the servo's natural speed, so that it gets to its note in the time shown (w = 3 / time) */
    torque_w_q24 = (int32_t)(18261200u / time_ms[torque_ix(pat.v[PR_TORQUE])]);
    bounce_z_q16 = 72090 - pat.v[PR_BOUNCE] * 52430 / 100;   /* (damping 1.1: none .. 0.3: swings well past) */
    brake_fall_q16 = pat.v[PR_BRAKE] ? (int32_t)(fall_q24[brake_ix(pat.v[PR_BRAKE])] >> 8) : 0;
    cut_fall_q16 = (int32_t)(fall_q24[cut_ix(pat.v[PR_CUT])] >> 8);
    wobble_q8 = pat.v[PR_WOBBLE] * 128 / 100;   /* (up to half a semitone either way) */
    voice_lvl = 11000;
    atk_step = (int32_t)(32767u / blocks_of(time_ms[pat.v[PR_ATK] * 70u / 100u]));
    if (!atk_step) atk_step = 1;
    dec_fall = (int32_t)(fall_q24[pat.v[PR_DEC] * 85u / 100u] >> 9);
    sus_q15 = pat.v[PR_SUS] * 327;
    rel_fall = (int32_t)(fall_q24[pat.v[PR_REL] * 85u / 100u] >> 9);
    /* LAMP */
    lamp_open = pat.v[PR_LAMP_BASE] >= 100u;
    lamp_base_q8 = lamp_base_of(pat.v[PR_LAMP_BASE]);
    lamp_span_q8 = pat.v[PR_LAMP_SENSE] * 72 * 256 / 100;
    lamp_glow_k = (int32_t)(16777216u / (time_ms[glow_ix(pat.v[PR_LAMP_GLOW])] * 44u));
    lamp_damp_q15 = 45875 - pat.v[PR_LAMP_PEAK] * 40960 / 100;
    /* SHUTTER */
    sh_rate = pat.v[PR_SH_RATE];
    sh_slot_q16 = pat.v[PR_SH_SLOT] * 655;
    sh_edge_q16 = 300 + pat.v[PR_SH_EDGE] * 160;
    sh_mix_q15 = pat.v[PR_SH_MIX] * 327;
    sh_on = pat.v[PR_SH_MIX] != 0;
    /* ROTOR */
    rot_speed_mhz = (int32_t)rotor_mhz();
    rot_depth_q15 = pat.v[PR_RO_DEPTH] * 327;
    rot_weight_q16 = 65536 - (int32_t)(65536u / blocks_of(time_ms[weight_ix(pat.v[PR_RO_WEIGHT])]));
    rot_mix_q15 = pat.v[PR_RO_MIX] * 327;
    lfo_inc = lfo_mhz() * 97392u / 1000u;
    lfo_on_now = pat.v[PR_LFO_ON];
    lfo_depth_q15 = pat.v[PR_LFO_DEPTH] * 327;
    lfo_target = pat.v[PR_LFO_TGT];
    lfo_shape = pat.v[PR_LFO_SHAPE];
    level_q15 = 22000;
    arp_on = pat.v[PR_ARP_ON];
    arp_pattern = pat.v[PR_ARP_PAT];
    arp_rate = pat.v[PR_ARP_RATE];
    arp_octaves = pat.v[PR_ARP_OCT];
    arp_gate_q8 = pat.v[PR_ARP_GATE] * 256u / 100u;
    seq_rate = seq_div_ix[seqset.rate % 3u];
    seq_gate_q8 = seqset.gate * 256u / 100u;
    fx_bpm = bpm_now();
    swing_pct = set.swing;
}

/* ---------------------------------------------------------------------------------------------- playing
 * The keys and MIDI go to the voices (ARP off) or into the held list the ARP plays from (ARP on). */
static uint8_t held_note[HELD_MAX], held_n;
static uint8_t rec_on;
enum { FX_LAMP, FX_SHUT, FX_ROT, FX_PAGES };
static uint8_t fxsel = 0;                       /* the FX page (FX again) */
static const char *const fx_names[FX_PAGES] = {"LAMP", "SHUTTER", "ROTOR"};

static void held_publish(void)
{
    held_pub.n = 0;
    for (uint8_t i = 0; i < held_n; i++) { held_pub.note[i] = held_note[i]; held_pub.pitch[i] = (int16_t)snap_pitch(held_note[i] + xpose); }
    held_pub.n = held_n;
    held_seq++;
}
static void held_add(uint8_t note)
{
    for (uint8_t i = 0; i < held_n; i++) if (held_note[i] == note) return;
    if (held_n < HELD_MAX) held_note[held_n++] = note;
    held_publish();
}
static void held_remove(uint8_t note)
{
    for (uint8_t i = 0; i < held_n; i++)
        if (held_note[i] == note) { for (uint8_t j = i; j + 1u < held_n; j++) held_note[j] = held_note[j + 1u]; held_n--; break; }
    held_publish();
}

static uint8_t down_map[128 / 8];
static uint32_t down_count(void)
{
    uint32_t n = 0;
    for (uint32_t i = 0; i < sizeof down_map; i++) for (uint8_t b = down_map[i]; b; b &= (uint8_t)(b - 1u)) n++;
    return n;
}
static void arp_take(uint8_t on, uint8_t note)
{
    uint8_t was_down = (down_map[note / 8u] >> (note % 8u)) & 1u;
    if (on && pat.v[PR_ARP_LATCH] && !down_count()) { held_n = 0; held_publish(); }
    if (on) down_map[note / 8u] |= (uint8_t)(1u << (note % 8u));
    else down_map[note / 8u] &= (uint8_t)~(1u << (note % 8u));
    if (on) held_add(note);
    else if (was_down && !pat.v[PR_ARP_LATCH]) held_remove(note);
}
static void arp_unlatch(void)
{
    uint8_t keep[HELD_MAX], n = 0;
    for (uint8_t i = 0; i < held_n; i++) if ((down_map[held_note[i] / 8u] >> (held_note[i] % 8u)) & 1u) keep[n++] = held_note[i];
    for (uint8_t i = 0; i < n; i++) held_note[i] = keep[i];
    held_n = n;
    held_publish();
}

static void seq_record(uint8_t note);
static void play(uint8_t on, uint8_t note)      /* a key or MIDI, through the ARP when it is on */
{
    uint32_t ch_out = midi_out_ch();
    if (on) midi_send(0x90u | ch_out, note, 100u);
    else midi_send(0x80u | ch_out, note, 0);
    if (pat.v[PR_ARP_ON]) arp_take(on, note);
    else note_send(on, note, snap_pitch(note), 0);
    if (on && rec_on) seq_record(note);
}

static void all_off(void)
{
    held_n = 0;
    for (uint32_t i = 0; i < sizeof down_map; i++) down_map[i] = 0;
    held_publish();
    note_send(2, 0, 0, 0);
}

static const char *message;
static uint32_t message_at;
static void say(const char *text) { message = text; message_at = fm1_ms; }

static void hold_set(uint8_t on)
{
    hold_on = on;
    say(on ? "HOLD: THE MOTORS STAY ON" : "HOLD OFF: THE NOTES END");
}

/* ---------------------------------------------------------------------------------------------------- SEQ */
static uint8_t rec_fresh;
static void seq_record(uint8_t note)
{
    if (clk_run && seq.n && seq_step_pub >= 0) { seq.note[seq_step_pub % seq.n] = note; return; }
    if (rec_fresh) { seq.n = 0; rec_fresh = 0; }
    if (seq.n < SEQ_MAX) { seq.note[seq.n] = note; seq.n++; }
}

/* ---------------------------------------------------------------------------------------------- MOTION
 * Four lanes, each one setting's moves over the loop (the SEQ's length, or two bars with no SEQ): 64 points, played
 * back in straight lines between them (a setting of a few choices: from choice to choice). A knob turned with REC on
 * and PLAY running is written into a lane (its own, or a free one); turned without REC, the lane lets go of it until
 * the loop comes round again. */
#define LANES 4u
#define PTS 64u
static struct { uint8_t id, suspended, pad[2]; uint8_t pt[PTS]; } lane[LANES] = {{0xFF}, {0xFF}, {0xFF}, {0xFF}};
static uint8_t writing = 0xFF;
static uint32_t writing_at, write_last;
static int32_t motion_pos_prev = -1;

static uint32_t motion_loop_ticks(void) { return seq.n ? seq.n * (uint32_t)arp_div[seq_rate % ARP_RATES] : 192u; }
static int32_t motion_pos(void)
{
    if (!clk_run || seqset.motion == MO_OFF) return -1;
    uint32_t L = motion_loop_ticks(), t = clk_tick;
    if (seqset.motion == MO_HALF) L *= 2u;
    if (seqset.motion == MO_DOUBLE) t *= 2u;
    int32_t p = (int32_t)((t % L) * PTS * 256u / L);
    return seqset.motion == MO_BACK ? (int32_t)(PTS * 256u) - 1 - p : p;
}
static uint32_t lanes_used(void) { uint32_t n = 0; for (uint32_t i = 0; i < LANES; i++) n += lane[i].id != 0xFF; return n; }

static void motion_touch(uint8_t id, uint8_t before)
{
    int32_t pos = motion_pos();
    uint32_t i;
    for (i = 0; i < LANES; i++) if (lane[i].id == id) break;
    if (!(rec_on && pos >= 0)) {
        if (i < LANES && pos >= 0) lane[i].suspended = 1;
        return;
    }
    if (i == LANES) {
        for (i = 0; i < LANES; i++) if (lane[i].id == 0xFF) break;
        if (i == LANES) { say("4 LANES FULL: HOLD REC"); return; }
        lane[i].id = id;
        for (uint32_t k = 0; k < PTS; k++) lane[i].pt[k] = before;
    }
    if (writing != i) write_last = (uint32_t)pos >> 8;
    writing = (uint8_t)i;
    writing_at = fm1_ms;
    lane[i].suspended = 0;
}

static void motion_clear(void)
{
    for (uint32_t i = 0; i < LANES; i++) { lane[i].id = 0xFF; lane[i].suspended = 0; }
    writing = 0xFF;
}

static void motion_poll(uint32_t now)
{
    int32_t pos = motion_pos();
    if (pos < 0) { writing = 0xFF; motion_pos_prev = -1; return; }
    uint8_t wrapped = motion_pos_prev >= 0 && (seqset.motion == MO_BACK ? pos > motion_pos_prev : pos < motion_pos_prev);
    motion_pos_prev = pos;
    if (wrapped) for (uint32_t i = 0; i < LANES; i++) lane[i].suspended = 0;
    if (writing != 0xFF && (!rec_on || now - writing_at > 500u)) writing = 0xFF;
    uint32_t at = (uint32_t)pos >> 8;
    if (writing != 0xFF) {
        uint8_t v = pat.v[lane[writing].id];
        uint32_t k = write_last;
        for (uint32_t n = 0; n < PTS && k != at; n++) { k = seqset.motion == MO_BACK ? (k + PTS - 1u) % PTS : (k + 1u) % PTS; lane[writing].pt[k] = v; }
        lane[writing].pt[at] = v;
        write_last = at;
    }
    for (uint32_t i = 0; i < LANES; i++) {
        if (lane[i].id == 0xFF || lane[i].suspended || i == writing) continue;
        int32_t a = lane[i].pt[at], b = lane[i].pt[(at + 1u) % PTS], f = pos & 255;
        if (seqset.motion == MO_BACK) b = lane[i].pt[(at + PTS - 1u) % PTS], f = 255 - f;
        int32_t v = a + (((b - a) * f + 128) >> 8);
        if (param_discrete(lane[i].id)) v = f < 128 ? a : b;
        uint8_t id = lane[i].id;
        pat.v[id] = (uint8_t)clampi(v, pdef[id].lo, pdef[id].hi);
    }
}

/* ---------------------------------------------------------------------------------------------- MIDI in */
static uint8_t midi_held[128 / 8];
static void live_note(uint32_t on, uint32_t note, uint32_t vel)
{
    (void)vel;
    note &= 127u;
    if (on) midi_held[note / 8u] |= (uint8_t)(1u << (note % 8u));
    else midi_held[note / 8u] &= (uint8_t)~(1u << (note % 8u));
    if (pat.v[PR_ARP_ON]) arp_take((uint8_t)on, (uint8_t)note);
    else note_send((uint8_t)on, (uint8_t)note, snap_pitch((int32_t)note), 0);
    if (on && rec_on) seq_record((uint8_t)note);
}
static void live_panic(void)
{
    for (uint32_t i = 0; i < sizeof midi_held; i++) midi_held[i] = 0;
    all_off();
}
static void midi_cc(uint32_t n, uint32_t v)
{
    if (n == 1u) { pat.v[PR_LFO_DEPTH] = (uint8_t)(v * 100u / 127u); if (v) pat.v[PR_LFO_ON] = 1; }   /* the mod wheel */
    if (n == 20u) pat.v[PR_RING] = (uint8_t)(v * 100u / 127u);
    if (n == 21u) pat.v[PR_FOCUS] = (uint8_t)(v * 100u / 127u);
    if (n == 22u) pat.v[PR_TORQUE] = (uint8_t)(v * 100u / 127u);
    if (n == 23u) pat.v[PR_DISC] = (uint8_t)(v * DISCS / 128u);
    if (n == 64u && (v >= 64u) != hold_on) hold_set(v >= 64u);                    /* the sustain pedal: HOLD */
    if (n == 80u) cut_on = v >= 64u;                                              /* CC 80: POWER CUT */
}

/* -------------------------------------------------------------------------------------------- the screen
 * As LOOPHEADS, BUOY, SWELL, SINEFX, LARSEN, SKIRL, ROSIN, CEPHEID: IBM Plex Mono, the title and the battery on top, the
 * SOUND LINE under it on every page, a picture, the four knobs numbered underneath, a hint at the bottom. ZOETROPE's
 * colours: lamp amber for the light and the sensor, a colour a motor, slate for the slots, mint for the shutter, rose
 * for the rotor. */
#include "ui_font.h"
#include "zoetrope_boot_logo.h"

#define C_BG RGB(16, 18, 22)
#define C_INK RGB(234, 228, 216)
#define C_INK_DIM RGB(116, 114, 108)
#define C_LAMP RGB(255, 174, 64)
#define C_LAMP_DIM RGB(104, 72, 32)
#define C_SLATE RGB(120, 136, 160)
#define C_SKY RGB(126, 196, 240)
#define C_MINT RGB(120, 226, 184)
#define C_ROSE RGB(255, 128, 150)
#define C_RED RGB(255, 92, 72)
#define C_OFF RGB(136, 142, 158)
#define C_RULE RGB(42, 46, 56)
#define C_GRAPH RGB(28, 31, 38)
#define UI_LEFT 15u
#define UI_WIDTH 210u
#define UI_FOOTER_Y 218u
#define UI_BATTERY_WIDTH 27u
#define LINE_Y 46u
#define PIC_Y 66u
#define PIC_H 64u
#define ROW_Y 136u
#define ROW_H 19u
#define BOOT_LOGO_MS 1800u

static const uint16_t voice_colour[NVOI] = {C_SKY, RGB(150, 226, 140), RGB(255, 196, 110), RGB(232, 140, 210)};
static const uint16_t fx_colour[FX_PAGES] = {C_LAMP, C_MINT, C_ROSE};
enum { P_HOME, P_FX, P_EDIT, P_ENV, P_LFO, P_ARP, P_SEQ, P_GLO };
static uint8_t glo_page2;

static void ui_text(uint32_t x, uint32_t y, uint32_t width, const felucca_font_t *font, const char *text, uint16_t color, int align)
{
    draw_text_box_bg(x, y, width, font, text, color, align, C_BG);
}
static void ui_divider(uint32_t y, uint16_t color) { lcd_fill(UI_LEFT, y, UI_WIDTH, 1, color); }
static void ui_footer(const char *hint, uint16_t color) { ui_text(UI_LEFT, UI_FOOTER_Y, UI_WIDTH, &UI_SMALL, hint, color, 1); }

static void ui_row(uint32_t knob, const char *label, const char *value, uint16_t value_colour)
{
    char n[3] = {(char)('1' + knob), ' ', 0};
    cv_begin(UI_WIDTH, UI_BODY.h, C_BG);
    if (*label || *value) {
        int32_t x = cv_text(0, 0, &UI_BODY, n, C_OFF, C_BG);
        if (*label) x = cv_text(x, 0, &UI_BODY, label, C_INK, C_BG);
        int32_t w = text_w(&UI_BODY, value);
        if (w <= (int32_t)UI_WIDTH - x) cv_text((int32_t)UI_WIDTH - w, 0, &UI_BODY, value, value_colour, C_BG);
        else cv_text((int32_t)UI_WIDTH - text_w(&UI_SMALL, value), ((int32_t)UI_BODY.h - (int32_t)UI_SMALL.h) / 2, &UI_SMALL, value, value_colour, C_BG);
    }
    cv_blit(UI_LEFT, ROW_Y + knob * ROW_H);
}

#if !BOARD_SMK37
static uint8_t read_battery_level(uint32_t now)
{
    static uint32_t last_read;
    static int32_t average;
    static uint8_t level = UINT8_MAX;
    if (now - last_read >= 250u) {
        last_read = now;
        int32_t raw = fm1_adc_read(FM1_ADC_BATT);
        if (raw > 0) {
            average = average ? average + (raw * 16 - average) / 4 : raw * 16;
            level = average >= 591 * 16 ? 3 : average >= 561 * 16 ? 2 : average >= 531 * 16 ? 1 : 0;
        }
    }
    return level;
}

static void draw_battery(uint8_t level)
{
    uint16_t outline = level == UINT8_MAX ? C_RULE : C_OFF;
    cv_begin(UI_BATTERY_WIDTH, 12, C_BG);
    cv_rect(0, 0, 24, 12, outline);
    cv_rect(1, 1, 22, 10, C_BG);
    cv_rect(24, 4, 3, 4, outline);
    if (level != UINT8_MAX)
        for (uint32_t i = 0; i < level; i++) cv_rect(3 + i * 6, 3, 5, 6, C_LAMP);
    cv_blit(UI_LEFT + UI_WIDTH - UI_BATTERY_WIDTH, 17);
}
#endif

static void draw_boot_logo(void)
{
    lcd_fill(0, 0, 240, 240, C_BG);
    uint32_t run = 0, remaining = 0;
    uint16_t color = 0;
    for (uint32_t y = 0; y < BOOT_LOGO_HEIGHT; y += cv_h) {
        cv_begin(BOOT_LOGO_WIDTH, BOOT_LOGO_HEIGHT - y, C_BG);
        uint16_t *pixel = cv_px;
        uint32_t pixels = cv_w * cv_h;
        while (pixels) {
            if (!remaining) {
                remaining = boot_logo_runs[run++];
                color = swap16(boot_logo_runs[run++]);
            }
            uint32_t count = remaining < pixels ? remaining : pixels;
            remaining -= count;
            pixels -= count;
            while (count--) *pixel++ = color;
        }
        cv_blit(BOOT_LOGO_X, BOOT_LOGO_Y + y);
    }
    ui_text(UI_LEFT, 214, UI_WIDTH, &UI_SMALL, "v" APP_VER, C_OFF, 1);
}

static void fmt(char *b, int32_t v, const char *unit) { put_str(put_num(b, v, 0), unit); }
static void fmt_ms(char *b, uint32_t ms)
{
    if (ms < 1000u) { fmt(b, (int32_t)ms, " MS"); return; }
    char *p = put_num(b, (int32_t)(ms / 1000u), 0);
    if (ms < 10000u && ms % 1000u) { *p++ = '.'; *p++ = (char)('0' + ms % 1000u / 100u); }
    put_str(p, " S");
}
static void fmt_hz(char *b, uint32_t mhz)
{
    char *p;
    if (mhz < 1000u) { p = put_str(b, "0."); *p++ = (char)('0' + mhz / 100u); *p++ = (char)('0' + mhz / 10u % 10u); put_str(p, " HZ"); return; }
    if (mhz >= 1000000u) { p = put_num(b, (int32_t)(mhz / 1000000u), 0); *p++ = '.'; *p++ = (char)('0' + mhz % 1000000u / 100000u); put_str(p, " KHZ"); return; }
    p = put_num(b, (int32_t)(mhz / 1000u), 0);
    if (mhz < 100000u) { *p++ = '.'; *p++ = (char)('0' + mhz % 1000u / 100u); }
    put_str(p, " HZ");
}
static uint32_t inc_mhz(uint32_t inc) { return (uint32_t)(((uint64_t)inc * 44100000u) >> 32); }   /* a phase step -> mHz */
static char *put_note(char *b, int32_t pitch)   /* "A3" (the nearest note, CONCERT taken out) */
{
    int32_t n = (pitch - set.concert * 256 / 100 + 128) >> 8;
    if (n < 0) n = 0;
    char *p = put_str(b, pc_names[n % 12]);
    return put_num(p, n / 12 - 1, 0);
}
static char *put_x10(char *b, uint32_t x10)     /* "x2.4" */
{
    char *p = put_str(b, "X");
    p = put_num(p, (int32_t)(x10 / 10u), 0);
    *p++ = '.';
    *p++ = (char)('0' + x10 % 10u);
    *p = 0;
    return p;
}
static uint32_t ratio_x10(int32_t semis_q8)     /* 10 x 2^(semis / 12) */
{
    uint32_t e = (uint32_t)clampi(semis_q8, 0, 96 * 256) / 4u, oct = e / 768u;
    return (uint32_t)((10u * (exp2_q30[e % 768u] >> 14) + 32768u) >> 16) << oct;
}

static void cv_disc(int32_t cx, int32_t cy, int32_t r, uint16_t c)
{
    for (int32_t dy = -r; dy <= r; dy++)
        for (int32_t dx = -r; dx <= r; dx++)
            if (dx * dx + dy * dy <= r * r + r / 2) cv_pset(cx + dx, cy + dy, c);
}
static void cv_ring(int32_t cx, int32_t cy, int32_t r, uint16_t c)
{
    for (int32_t dy = -r; dy <= r; dy++)
        for (int32_t dx = -r; dx <= r; dx++) {
            int32_t d = dx * dx + dy * dy;
            if (d <= r * r + r && d >= (r - 1) * (r - 1)) cv_pset(cx + dx, cy + dy, c);
        }
}
static uint16_t blend(uint16_t a, uint16_t b, int32_t t)   /* RGB565: a .. b, t 0 .. 256 */
{
    t = clampi(t, 0, 256);
    int32_t ra = a >> 11, ga = (a >> 5) & 63, ba = a & 31, rb = b >> 11, gb = (b >> 5) & 63, bb = b & 31;
    return (uint16_t)(((ra + (rb - ra) * t / 256) << 11) | ((ga + (gb - ga) * t / 256) << 5) | (ba + (bb - ba) * t / 256));
}

/* --- values as words */
static void fmt_param(char *b, uint8_t id)
{
    uint8_t v = pat.v[id];
    switch (id) {
    case PR_DISC: put_str(b, discs[v % DISCS].name); return;
    case PR_RING: {                             /* the ring(s) the sensor reads, and what they sound as */
        static const char *const rn[3] = {"INNER", "MIDDLE", "OUTER"};
        uint32_t r = v * 512u / 100u;
        if (r % 256u < 26u || r % 256u > 230u) { put_str(b, rn[(r + 128u) / 256u > 2u ? 2u : (r + 128u) / 256u]); return; }
        char *p = put_str(b, rn[r / 256u]);
        p = put_str(p, "+");
        put_str(p, r / 256u ? "OUT" : "MID");
        return;
    }
    case PR_FOCUS: if (!v) put_str(b, "SHARP"); else if (v >= 100u) put_str(b, "BLURRED"); else fmt(b, v, "%"); return;
    case PR_TORQUE: fmt_ms(b, time_ms[torque_ix(v)]); return;
    case PR_BRAKE: if (!v) put_str(b, "OFF"); else fmt_ms(b, time_ms[brake_ix(v)]); return;
    case PR_CUT: fmt_ms(b, time_ms[cut_ix(v)]); return;
    case PR_WOBBLE: if (!v) put_str(b, "STEADY"); else fmt(b, v * 50 / 100, " CENTS"); return;
    case PR_BOUNCE: if (!v) put_str(b, "NONE"); else fmt(b, v, "%"); return;
    case PR_ATK: fmt_ms(b, time_ms[v * 70u / 100u]); return;
    case PR_DEC: case PR_REL: fmt_ms(b, time_ms[v * 85u / 100u]); return;
    case PR_LAMP_BASE: if (v >= 100u) put_str(b, "OPEN"); else fmt_hz(b, pitch_hz_q8(lamp_base_of(v)) * 1000u >> 8); return;
    case PR_LAMP_SENSE: {                       /* "3.8 OCT" */
        if (!v) { put_str(b, "NONE"); return; }
        char *q = put_num(b, v * 6 / 100, 0);
        *q++ = '.'; *q++ = (char)('0' + v * 60 / 100 % 10);
        put_str(q, " OCT");
        return;
    }
    case PR_LAMP_GLOW: fmt_ms(b, time_ms[glow_ix(v)]); return;
    case PR_SH_RATE: put_str(b, sh_rate_names[v % SH_RATES]); return;
    case PR_SH_SLOT: fmt(b, v, "% OPEN"); return;
    case PR_SH_EDGE: if (!v) put_str(b, "HARD"); else fmt(b, v, "%"); return;
    case PR_RO_SPEED: fmt_hz(b, rotor_mhz()); return;
    case PR_RO_WEIGHT: fmt_ms(b, time_ms[weight_ix(v)]); return;
    case PR_SH_MIX: case PR_RO_MIX: if (!v) put_str(b, "OFF"); else fmt(b, v, "%"); return;
    case PR_LFO_TGT: put_str(b, lfo_target_names[v % LFO_TARGETS]); return;
    case PR_LFO_RATE: fmt_hz(b, lfo_mhz()); return;
    case PR_LFO_SHAPE: put_str(b, lfo_shape_names[v % LFO_SHAPES]); return;
    case PR_ARP_PAT: put_str(b, arp_pattern_names[v % ARP_PATTERNS]); return;
    case PR_ARP_RATE: put_str(b, arp_rate_names[v % ARP_RATES]); return;
    case PR_ARP_OCT: fmt(b, v, v == 1u ? " OCTAVE" : " OCTAVES"); return;
    default: fmt(b, v, "%"); return;
    }
}
static const char *param_label(uint8_t id)
{
    static const char *const labels[NPARAM] = {
        "DISC", "RING", "FOCUS", "TORQUE",
        "BRAKE", "WOBBLE", "CUT", "BOUNCE",
        "ATTACK", "DECAY", "SUSTAIN", "RELEASE",
        "BASE", "SENSE", "GLOW", "PEAK",
        "RATE", "SLOT", "EDGE", "MIX",
        "SPEED", "DEPTH", "WEIGHT", "MIX",
        "TARGET", "RATE", "DEPTH", "SHAPE", "LFO",
        "PATTERN", "RATE", "RANGE", "GATE", "ARP", "LATCH",
    };
    return id < NPARAM ? labels[id] : "";
}

/* --- the SOUND LINE, on every page: the sound's name, HOLD or CUT, the motors sounding, the output level */
static void draw_sound_line(void)
{
    char b[32];
    cv_begin(UI_WIDTH, 16, C_BG);
    preset_name(preset, b);
    int32_t x = cv_text(0, 1, &UI_SMALL, b, C_INK, C_BG);
    if (cut_on) x = cv_text(x + 8, 1, &UI_SMALL, "CUT", C_RED, C_BG);
    else if (hold_on) x = cv_text(x + 8, 1, &UI_SMALL, "HOLD", C_LAMP, C_BG);
    for (uint32_t i = 0; i < NVOI; i++)         /* (a dot a motor, lit while it sounds) */
        cv_disc((int32_t)UI_WIDTH - 82 + (int32_t)i * 7, 8, 2, voice_pub[i] >= 0 ? voice_colour[i] : C_RULE);
    int32_t w = 44, x0 = (int32_t)UI_WIDTH - w, lv = clampi(out_lev_pub * w / 20000, 0, w);
    cv_rect(x0, 6, w, 5, C_GRAPH);
    cv_rect(x0, 6, lv, 5, lim_pub < 30000 ? C_RED : C_LAMP_DIM);
    cv_rect(x0 + 12000 * w / 20000, 3, 1, 11, C_OFF);
    cv_blit(UI_LEFT, LINE_Y);
}

/* --- a disc, as the screen shows it: its rings of print going round (each repeat an arc as long as the print's
 * bright part), the light sensor on the right at the ring it reads, its halo as wide as FOCUS blurs */
static const uint8_t pat_duty[8] = {50, 50, 70, 50, 12, 75, 50, 10};   /* (of a repeat: how much is bright, %) */
static void draw_disc(int32_t cx, int32_t cy, int32_t R, uint32_t turn, uint16_t col, uint16_t dim, uint8_t sensor)
{
    const disc_t *d = &discs[pat.v[PR_DISC] % DISCS];
    cv_ring(cx, cy, R, dim);
    cv_disc(cx, cy, 2, dim);
    for (uint32_t k = 0; k < NRING; k++) {
        int32_t r = R * (9 + (int32_t)k * 6) / 24;
        uint32_t c = d->count[k], duty = pat_duty[d->pat[k] % 8u], m = 1u + (uint32_t)r * duty * 3u / (100u * c);   /* (a dot a ~2 px) */
        for (uint32_t j = 0; j < c; j++)
            for (uint32_t t = 0; t <= m; t++) {
                uint32_t a = turn + (j * 100u + t * duty / m) * (0xFFFFFFFFu / (100u * c));   /* (32-bit: no 64-bit divide) */
                cv_pset(cx + sinq(a + 0x40000000u) * r / 32767, cy - sinq(a) * r / 32767, col);
            }
    }
    if (!sensor) return;
    int32_t rr = R * (9 * 256 + ring_now_pub * 6) / (24 * 256);   /* (between the rings: RING) */
    int32_t halo = 1 + focus_now_pub * 4 / ((int32_t)(NBLUR - 1u) * 256);
    cv_disc(cx + rr, cy, halo + 1, C_LAMP_DIM);
    cv_rect(cx + rr - 1, cy - 1, 3, 3, C_LAMP);
}

/* --- HOME: the four motors' discs going round (256 times slower than they really turn), a dot of light where the
 * sensor reads, each motor's note under it */
static void draw_home_pic(void)
{
    cv_begin(224, PIC_H, C_BG);
    char b[12];
    for (uint32_t i = 0; i < NVOI; i++) {
        int32_t cx = 28 + (int32_t)i * 56, cy = 25;
        uint8_t on = voice_pub[i] >= 0;
        int32_t lv = voice_lev_pub[i];
        uint16_t col = on ? blend(C_GRAPH, voice_colour[i], 90 + clampi(lv * 166 / 32768, 0, 166)) : C_RULE;
        draw_disc(cx, cy, 23, disp_pub[i], col, on ? C_INK_DIM : C_RULE, 1);
        if (on) put_note(b, voice_pub[i]); else put_str(b, "-");
        cv_text(cx - text_w(&UI_SMALL, b) / 2, 51, &UI_SMALL, b, on ? voice_colour[i] : C_INK_DIM, C_BG);
    }
    cv_blit(8, PIC_Y);
}

static void param_row(uint32_t knob, uint8_t id, uint16_t colour)
{
    char v[24];
    fmt_param(v, id);
    ui_row(knob, param_label(id), v, colour);
}

/* --- EDIT MOTORS: each motor a lane on a line of pitches: where it is driven (a tick), where its speed is (a dot) */
static int32_t speed_pitch_of(uint32_t inc)     /* a phase step -> a pitch (Q8), by halving; -1 under MIDI note 0 */
{
    if (inc < pitch_inc(0)) return -1;
    int32_t lo = 0, hi = 127 * 256;
    while (hi - lo > 16) { int32_t m = (lo + hi) / 2; if (pitch_inc(m) <= inc) lo = m; else hi = m; }
    return lo;
}
static void draw_edit_pic(void)
{
    cv_begin(UI_WIDTH, PIC_H, C_BG);
    char b[16];
    int32_t W = (int32_t)UI_WIDTH, x0 = 30, lw = W - x0 - 2, lo = 24 * 256, span = 84 * 256;
    for (uint32_t i = 0; i < NVOI; i++) {
        int32_t y = 6 + (int32_t)i * 12;
        uint8_t on = voice_pub[i] >= 0;
        uint16_t c = voice_colour[i];
        if (on) put_note(b, target_pub[i]); else put_str(b, "-");
        cv_text(0, y - 5, &UI_SMALL, b, on ? c : C_INK_DIM, C_BG);
        cv_rect(x0, y, lw, 1, C_GRAPH);
        int32_t tx = x0 + clampi((target_pub[i] - lo) * lw / span, 0, lw - 1);
        cv_rect(tx, y - 4, 1, 9, on ? C_INK_DIM : C_RULE);
        int32_t sp = speed_pitch_of((uint32_t)speed_pub[i]);
        if (sp < 0) { cv_rect(x0, y - 1, 2, 3, on ? c : C_RULE); continue; }
        int32_t sx = x0 + clampi((sp - lo) * lw / span, 0, lw - 1);
        if (on) cv_rect(sx < tx ? sx : tx, y, (sx < tx ? tx - sx : sx - tx) + 1, 1, blend(C_GRAPH, c, 110));
        cv_disc(sx, y, on ? 3 : 2, on ? c : C_RULE);
    }
    cv_text(x0, 50, &UI_SMALL, cut_on ? "POWER CUT: WINDING DOWN" : "TICK: NOTE   DOT: SPEED", cut_on ? C_RED : C_INK_DIM, C_BG);
    cv_blit(UI_LEFT, PIC_Y);
}

/* --- ENV: the envelope's shape */
static void draw_env_pic(void)
{
    cv_begin(UI_WIDTH, PIC_H, C_BG);
    int32_t W = (int32_t)UI_WIDTH, base = PIC_H - 4, top = 10, H = base - top;
    int32_t xa = 2 + pat.v[PR_ATK] * 50 / 100, xd = xa + 4 + pat.v[PR_DEC] * 50 / 100, xr = W - 6 - pat.v[PR_REL] * 60 / 100;
    if (xr < xd + 12) xr = xd + 12;
    int32_t sy = base - pat.v[PR_SUS] * H / 100;
    cv_rect(0, base, W, 1, C_RULE);
    cv_line(0, base, xa, top, C_SKY);
    cv_line(xa, top, xd, sy, C_SKY);
    cv_line(xd, sy, xr, sy, C_SKY);
    cv_line(xr, sy, W - 1, base, C_SKY);
    cv_rect(xr, top, 1, base - top, C_RULE);
    cv_text(0, 0, &UI_SMALL, "EVERY MOTOR", C_OFF, C_BG);
    const char *t = "LET GO";
    cv_text(xr - text_w(&UI_SMALL, t) - 3, 0, &UI_SMALL, t, C_OFF, C_BG);
    cv_blit(UI_LEFT, PIC_Y);
}

/* --- FX: LAMP, the bulb lit as bright as the light is, and the filter's curve where the light puts it; SHUTTER, its
 * slotted disc unrolled, going past the light; ROTOR, the horn seen from above, going round */
static void draw_lamp_pic(void)
{
    int32_t W = (int32_t)UI_WIDTH, lt = lamp_pub;
    uint8_t open = pat.v[PR_LAMP_BASE] >= 100u;
    int32_t bx = 17, by = 20;
    /* the bulb: its glass (a glow as bright as the light), the hot middle, the glass narrowing into the neck */
    uint16_t glass = blend(C_BG, C_LAMP, open ? 20 : 30 + lt * 90 / 32768);
    cv_disc(bx, by, 14, glass);
    for (int32_t y = 0; y < 8; y++) cv_rect(bx - 9 + y / 2, by + 10 + y, 19 - y, 1, glass);
    cv_disc(bx, by, 9, blend(C_LAMP_DIM, C_LAMP, open ? 0 : 40 + lt * 216 / 32768));
    /* the screw base: a collar, four turns of thread (each turn a ridge leaning to the right), the black insulator
     * and the contact at the tip */
    int32_t y0 = by + 18;
    cv_rect(bx - 6, y0, 13, 2, C_INK_DIM);
    for (int32_t t = 0; t < 4; t++) {
        int32_t y = y0 + 2 + t * 4;
        cv_rect(bx - 6, y, 13, 2, C_OFF);       /* the ridge */
        cv_rect(bx - 5, y + 2, 11, 2, C_SLATE);  /* the groove */
        cv_pset(bx - 7, y, C_OFF);              /* (the ridge pokes out at the edges, a step lower on the right) */
        cv_pset(bx + 7, y + 1, C_OFF);
    }
    cv_rect(bx - 4, y0 + 18, 9, 2, C_GRAPH);    /* the insulator */
    cv_rect(bx - 2, y0 + 20, 5, 2, C_OFF);      /* the contact */
    /* the curve: flat, a bump of PEAK at the cutoff, then falling 12 dB an octave (on a line from C2 to C9) */
    int32_t x0 = 42, w = W - x0, base = PIC_H - 6, top = 14, lo = 36 * 256, span = 84 * 256;
    int32_t cut = lamp_base_of(pat.v[PR_LAMP_BASE]) + (int32_t)(((int64_t)(pat.v[PR_LAMP_SENSE] * 72 * 256 / 100) * lt) >> 15);
    int32_t cx = x0 + clampi((cut - lo) * w / span, 0, w), pk = pat.v[PR_LAMP_PEAK];
    cv_rect(x0, base, w, 1, C_RULE);
    int32_t prev = top + 10;
    for (int32_t x = 0; x < w; x++) {
        int32_t d = x0 + x - cx, y;
        if (open) y = top + 10;
        else if (d < 0) y = top + 10 - (d > -14 ? pk * (14 + d) / 14 * 10 / 100 : 0);
        else y = top + 10 - pk * 10 / 100 + d;
        y = clampi(y, top - 2, base);
        if (y < base) cv_rect(x0 + x, y + 1, 1, base - y - 1, open ? C_GRAPH : blend(C_BG, C_LAMP, 40));
        if (x) cv_line(x0 + x - 1, prev, x0 + x, y, open ? C_INK_DIM : C_LAMP);
        prev = y;
    }
    char b[24];
    if (open) put_str(b, "OPEN: NO FILTER"); else { put_str(b, "NOW "); fmt_hz(b + 4, pitch_hz_q8(cut) * 1000u >> 8); }
    cv_text(x0, 0, &UI_SMALL, b, open ? C_OFF : C_LAMP, C_BG);
}
static void draw_shut_pic(void)
{
    int32_t W = (int32_t)UI_WIDTH, y0 = 14, h = 30;
    uint32_t r = pat.v[PR_SH_RATE] % SH_RATES;
    uint8_t synced = r < SH_SYNCED, on = pat.v[PR_SH_MIX] != 0;
    int32_t pair = 104, sw = synced ? pair * (int32_t)set.swing / 100 : pair / 2;   /* (two steps on the screen) */
    int32_t shift = (int32_t)((uint64_t)shut_ph_pub * (uint32_t)(synced ? pair : pair / 2) >> 32);
    uint16_t lit = on ? C_MINT : C_INK_DIM;
    cv_rect(0, y0, W, h, C_GRAPH);
    for (int32_t x = 0; x < W; x++) {           /* the strip, going left past the light (at the left edge) */
        int32_t q = ((x + shift) % pair + pair) % pair, st, len;
        if (!synced) { st = q % (pair / 2); len = pair / 2; } else if (q < sw) { st = q; len = sw; } else { st = q - sw; len = pair - sw; }
        int32_t open = len * pat.v[PR_SH_SLOT] / 100, e = len * (300 + pat.v[PR_SH_EDGE] * 160) / 65536;
        int32_t g = st < open ? 256 : 0;
        if (g && e > 0) { int32_t a = st * 256 / e, z = (open - st) * 256 / e; g = clampi(a < z ? a : z, 0, 256); }
        if (g) cv_rect(x, y0 + 2, 1, h - 4, blend(C_GRAPH, lit, g));
    }
    cv_rect(0, y0 - 3, 3, h + 6, C_LAMP);       /* the light */
    cv_text(0, 0, &UI_SMALL, sh_rate_names[r], lit, C_BG);
    if (synced && set.swing != 50u) {
        char b[16];
        fmt(put_str(b, "SWING "), set.swing, "%");
        cv_text(W - text_w(&UI_SMALL, b), 0, &UI_SMALL, b, C_OFF, C_BG);
    }
    int32_t g = shut_pub;
    cv_rect(6, PIC_H - 12, 60, 3, C_GRAPH);
    cv_rect(6, PIC_H - 12, g * 60 / 32768, 3, on ? C_MINT : C_RULE);
}
static void draw_rot_pic(void)
{
    int32_t W = (int32_t)UI_WIDTH, cx = 34, cy = 32, R = 26;
    uint8_t on = pat.v[PR_RO_MIX] != 0;
    uint16_t c = on ? C_ROSE : C_INK_DIM;
    cv_ring(cx, cy, R, C_RULE);
    cv_disc(cx, cy, 3, c);
    uint32_t a = rot_ph_pub;
    for (int32_t k = 0; k < 2; k++, a += 0x80000000u) {   /* the horn: two mouths, opposite */
        int32_t ex = cx + sinq(a + 0x40000000u) * (R - 3) / 32767, ey = cy - sinq(a) * (R - 3) / 32767;
        cv_line(cx, cy, ex, ey, k ? blend(C_BG, c, 120) : c);
        if (!k) cv_disc(ex, ey, 3, c);
    }
    cv_text(cx - R - 6, cy - 5, &UI_SMALL, "L", C_INK_DIM, C_BG);
    cv_text(cx + R + 3, cy - 5, &UI_SMALL, "R", C_INK_DIM, C_BG);
    char b[24];
    put_str(b, "NOW ");
    fmt_hz(b + 4, (uint32_t)(rot_hz_pub > 0 ? rot_hz_pub : 0));
    cv_text(80, 14, &UI_SMALL, b, c, C_BG);
    fmt_hz(put_str(b, "TO  "), cut_on ? 0u : rotor_mhz());
    cv_text(80, 30, &UI_SMALL, b, C_OFF, C_BG);
    if (cut_on) cv_text(80, 46, &UI_SMALL, "POWER CUT: IT STOPS", C_RED, C_BG);
    (void)W;
}
static void draw_fx_pic(void)
{
    cv_begin(UI_WIDTH, PIC_H, C_BG);
    if (fxsel == FX_SHUT) draw_shut_pic();
    else if (fxsel == FX_ROT) draw_rot_pic();
    else draw_lamp_pic();
    cv_blit(UI_LEFT, PIC_Y);
}

/* --- LFO: its shape, a dot where it is */
static int32_t lfo_shape_at(uint32_t ph, uint8_t shp)
{
    switch (shp) {
    case LS_TRIANGLE: { int32_t t = (int32_t)(ph >> 16); return t < 32768 ? t * 2 - 32767 : (65535 - t) * 2 - 32767; }
    case LS_SQUARE: return ph < 0x80000000u ? 32767 : -32767;
    case LS_RANDOM: { uint32_t s = (ph >> 29) * 2654435761u; return (int32_t)(s >> 16) - 32768; }
    default: return sinq(ph);
    }
}
static void draw_lfo_pic(void)
{
    cv_begin(UI_WIDTH, PIC_H, C_BG);
    uint8_t shp = pat.v[PR_LFO_SHAPE];
    int32_t mid = PIC_H / 2, depth = pat.v[PR_LFO_ON] ? pat.v[PR_LFO_DEPTH] : 0, prev = mid, amp = depth ? 4 + depth * 24 / 100 : 14;
    uint16_t c = depth ? C_INK : C_INK_DIM;
    for (uint32_t x = 0; x < UI_WIDTH; x++) {
        int32_t y = mid - lfo_shape_at(x * (0xFFFFFFFFu / UI_WIDTH), shp) * amp / 32768;
        if (x) cv_line((int32_t)x - 1, prev, (int32_t)x, y, c);
        prev = y;
    }
    uint32_t ph = lfo_ph_pub;
    int32_t x = (int32_t)((ph >> 16) * UI_WIDTH >> 16);
    cv_disc(x, mid - lfo_shape_at(ph, shp) * amp / 32768, 3, C_LAMP);
    cv_blit(UI_LEFT, PIC_Y);
}

/* --- ARP: the held notes as a row of steps, the one sounding lit */
static void draw_arp_pic(void)
{
    cv_begin(UI_WIDTH, PIC_H, C_BG);
    uint32_t n = held_n, oct = pat.v[PR_ARP_OCT], len = n * oct;
    if (!pat.v[PR_ARP_ON]) cv_text(0, 20, &UI_SMALL, "ARP: START (THEN HOLD KEYS)", C_LAMP, C_BG);
    else if (!n) cv_text(0, 20, &UI_SMALL, "HOLD SOME KEYS", C_OFF, C_BG);
    else {
        if (len > 24u) len = 24u;
        int32_t cw = (int32_t)UI_WIDTH / (int32_t)(len ? len : 1u);
        if (cw > 24) cw = 24;
        int32_t lo = 999, hi = -999;
        for (uint32_t i = 0; i < n; i++) { if (held_note[i] < lo) lo = held_note[i]; if (held_note[i] > hi) hi = held_note[i]; }
        hi += 12 * ((int32_t)oct - 1);
        uint8_t srt[HELD_MAX];
        for (uint32_t i = 0; i < n; i++) srt[i] = held_note[i];
        if (pat.v[PR_ARP_PAT] != AP_ORDER)
            for (uint32_t i = 1; i < n; i++) { uint8_t t = srt[i]; int32_t j = (int32_t)i - 1; while (j >= 0 && srt[j] > t) { srt[j + 1] = srt[j]; j--; } srt[j + 1] = t; }
        for (uint32_t i = 0; i < len; i++) {
            int32_t note = srt[i % n] + 12 * (int32_t)(i / n);
            int32_t y = PIC_H - 8 - (note - lo) * (PIC_H - 16) / (hi - lo ? hi - lo : 1);
            uint8_t cur = arp_step_pub == (int32_t)i;
            cv_rect((int32_t)i * cw + 1, y, cw - 2, 5, cur ? C_INK : C_LAMP_DIM);
        }
    }
    cv_blit(UI_LEFT, PIC_Y);
}

/* --- SEQ: the steps on top, the motion lanes under them */
static uint16_t lane_colour(uint8_t id)
{
    if (id >= PR_LAMP_BASE && id <= PR_LAMP_PEAK) return C_LAMP;
    if (id >= PR_SH_RATE && id <= PR_SH_MIX) return C_MINT;
    if (id >= PR_RO_SPEED && id <= PR_RO_MIX) return C_ROSE;
    if (id >= PR_ATK && id <= PR_REL) return C_SKY;
    if (id >= PR_BRAKE && id <= PR_BOUNCE) return C_SLATE;
    return C_LAMP;
}
static void draw_seq_pic(void)
{
    cv_begin(UI_WIDTH, PIC_H, C_BG);
    int32_t ntop = 0, nh = 30;
    if (!seq.n) {
        cv_text(0, 2, &UI_SMALL, rec_on ? "PLAY NOTES, ONE BY ONE" : "NOTES: REC, THEN KEYS", rec_on ? C_LAMP : C_OFF, C_BG);
        if (!lanes_used()) cv_text(0, 16, &UI_SMALL, "MOTION: PLAY, REC, TURN KNOBS", C_OFF, C_BG);
    } else {
        int32_t lo = 127, hi = 0;
        for (uint32_t i = 0; i < seq.n; i++) if (seq.note[i]) { if (seq.note[i] < lo) lo = seq.note[i]; if (seq.note[i] > hi) hi = seq.note[i]; }
        uint32_t shown = (seq.n + 7u) & ~7u;
        int32_t cw = (int32_t)UI_WIDTH / (int32_t)shown;
        for (uint32_t i = 0; i < shown; i++) {
            int32_t x = (int32_t)i * cw;
            uint8_t cur = seq_step_pub == (int32_t)i;
            if (i >= seq.n) { cv_rect(x + 1, ntop + nh - 2, cw - 2, 1, C_RULE); continue; }
            if (!seq.note[i]) { cv_rect(x + 1, ntop + nh - 2, cw - 2, 2, cur ? C_INK : C_OFF); continue; }
            int32_t y = ntop + nh - 7 - (seq.note[i] - lo) * (nh - 10) / (hi - lo ? hi - lo : 1);
            cv_rect(x + 1, y, cw - 2, 4, cur ? C_INK : C_SKY);
        }
    }
    int32_t ly = 34, lh = 28, W = (int32_t)UI_WIDTH;
    cv_rect(0, ly - 2, W, 1, C_RULE);
    for (uint32_t i = 0; i < LANES; i++) {
        if (lane[i].id == 0xFF) continue;
        const pdef_t *d = &pdef[lane[i].id];
        int32_t span = d->hi - d->lo ? d->hi - d->lo : 1, prev = 0;
        uint16_t c = lane[i].suspended ? C_INK_DIM : lane_colour(lane[i].id);
        for (int32_t x = 0; x < W; x++) {
            uint32_t k = (uint32_t)x * PTS / (uint32_t)W;
            int32_t y = ly + lh - 1 - (lane[i].pt[k] - d->lo) * (lh - 2) / span;
            if (x) cv_line(x - 1, prev, x, y, c);
            prev = y;
        }
    }
    int32_t pos = motion_pos();
    if (pos >= 0 && lanes_used()) cv_rect(pos * W / (int32_t)(PTS * 256u), ly, 1, lh, C_INK);
    cv_blit(UI_LEFT, PIC_Y);
}

static void draw_seq_rows(void)
{
    char v[16];
    ui_row(0, "RATE", seq_rate_names[seqset.rate % 3u], C_LAMP);
    fmt(v, seqset.gate, "%");
    ui_row(1, "GATE", v, C_LAMP);
    fmt(v, seq.n, seq.n == 1u ? " STEP" : " STEPS");
    ui_row(2, "LENGTH", seq.n ? v : "2 BARS", C_LAMP);
    ui_row(3, "MOTION", motion_names[seqset.motion % MOTION_SPEEDS], lanes_used() ? C_LAMP : C_OFF);
}

/* --- GLO: the key, its scale on a keyboard, the swing */
static void draw_glo_pic(void)
{
    cv_begin(UI_WIDTH, PIC_H, C_BG);
    int32_t x = cv_text(0, 0, &UI_LARGE, pc_names[set.key % 12u], C_LAMP, C_BG);
    cv_text(x + 8, 4, &UI_SMALL, scales[scale_now.scale].name, C_INK, C_BG);
    static const uint8_t white[7] = {0, 2, 4, 5, 7, 9, 11}, black[5] = {1, 3, 6, 8, 10};
    static const uint8_t black_at[5] = {1, 2, 4, 5, 6};
    int32_t ww = 14, y = 26, kh = 34;
    for (uint32_t o = 0; o < 2u; o++)
        for (uint32_t i = 0; i < 7u; i++) {
            int32_t kx = (int32_t)(o * 7u + i) * (ww + 1);
            uint8_t in = scale_contains(white[i]), root = white[i] == set.key % 12u;
            cv_rect(kx, y, ww, kh, root ? C_LAMP : in ? C_INK : C_INK_DIM);
        }
    for (uint32_t o = 0; o < 2u; o++)
        for (uint32_t i = 0; i < 5u; i++) {
            int32_t kx = (int32_t)(o * 7u + black_at[i]) * (ww + 1) - 5;
            uint8_t in = scale_contains(black[i]), root = black[i] == set.key % 12u;
            cv_rect(kx, y, 9, 20, C_BG);
            cv_rect(kx + 1, y, 7, 19, root ? C_LAMP : in ? C_SKY : C_GRAPH);
        }
    /* SWING, top right: two steps, the first as long as SWING makes it (two marks, and a third at the pair's end) */
    int32_t sx = (int32_t)UI_WIDTH - 42, sw = 40 * (int32_t)set.swing / 100;
    cv_rect(sx, 12, 40, 1, C_RULE);
    cv_rect(sx, 6, 2, 12, C_INK_DIM);
    cv_rect(sx + sw, 6, 2, 12, set.swing != 50u ? C_LAMP : C_INK_DIM);
    cv_rect(sx + 38, 6, 2, 12, C_INK_DIM);
    if (set.pure) cv_text(sx - 6 - text_w(&UI_SMALL, "PURE"), 4, &UI_SMALL, "PURE", C_LAMP, C_BG);
    cv_blit(UI_LEFT, PIC_Y);
}

static void draw_glo_rows(void)
{
    char v[24];
    if (glo_page2) {
        fmt(v, (int32_t)bpm_now(), clk_ext() ? " MIDI" : " BPM");
        ui_row(0, "TEMPO", v, C_INK);
        put_str(put_num(v, set.concert, 1), " CENTS");
        ui_row(1, "CONCERT", set.concert ? v : "A = 440", set.concert ? C_LAMP : C_INK);
        if (set.ch) fmt(v, set.ch, "");
        ui_row(2, "MIDI CH", set.ch ? v : "OMNI", C_INK);
        ui_row(3, "SYNC", set.sync_int ? "INTERNAL" : "AUTO", C_INK);
        return;
    }
    ui_row(0, "KEY", pc_names[set.key % 12u], C_LAMP);
    const char *sn = scales[scale_now.scale].name;
    uint32_t len = 0;
    while (sn[len]) len++;
    ui_row(1, len > 12u ? "" : "SCALE", sn, C_INK);
    if (set.swing == 50u) put_str(v, "EVEN"); else fmt(v, set.swing, "%");
    ui_row(2, "SWING", v, set.swing != 50u ? C_LAMP : C_OFF);
    ui_row(3, "PURE", set.pure ? "ON" : "OFF", set.pure ? C_LAMP : C_OFF);
}

/* ------------------------------------------------------------------------------------- knobs and keys */
static int32_t step_clamp(int32_t v, int32_t d, int32_t lo, int32_t hi)
{
    v += d;
    return v < lo ? lo : v > hi ? hi : v;
}

static void param_turn(uint8_t id, int32_t d)   /* a knob on a setting of the sound: the motion lanes hear it */
{
    if (!d || id >= NPARAM) return;
    uint8_t before = pat.v[id];
    pat.v[id] = (uint8_t)step_clamp(before, d * pdef[id].step, pdef[id].lo, pdef[id].hi);
    if (id == PR_LFO_DEPTH && d > 0) pat.v[PR_LFO_ON] = 1;
    motion_touch(id, before);
}

static int8_t knob_param(uint8_t page, uint32_t k)   /* the setting a knob turns on a page (-1: not a sound's) */
{
    switch (page) {
    case P_HOME: return (int8_t)(PR_DISC + k);
    case P_FX: return (int8_t)(PR_LAMP_BASE + fxsel * 4u + k);
    case P_EDIT: return (int8_t)(PR_BRAKE + k);
    case P_ENV: return (int8_t)(PR_ATK + k);
    case P_LFO: return (int8_t)(PR_LFO_TGT + k);
    case P_ARP: return (int8_t)(PR_ARP_PAT + k);
    default: return -1;
    }
}

static void edit_page(uint8_t page, const int32_t s[4])
{
    for (uint32_t k = 0; k < 4u; k++) {
        if (!s[k]) continue;
        int8_t id = knob_param(page, k);
        if (id >= 0) { param_turn((uint8_t)id, s[k]); continue; }
        if (page == P_SEQ) {
            if (k == 0) seqset.rate = (uint8_t)step_clamp(seqset.rate, s[k], 0, 2);
            if (k == 1) seqset.gate = (uint8_t)step_clamp(seqset.gate, s[k] * 5, 5, 100);
            if (k == 2 && seq.n) seq.n = (uint8_t)step_clamp(seq.n, s[k], 1, SEQ_MAX);
            if (k == 3) seqset.motion = (uint8_t)step_clamp(seqset.motion, s[k], 0, MOTION_SPEEDS - 1);
        } else if (glo_page2) {
            if (k == 0) { set.tempo = (uint8_t)step_clamp(set.tempo, s[k], 40, 240); clk_tempo = set.tempo; }
            if (k == 1) { set.concert = (int8_t)step_clamp(set.concert, s[k], -50, 50); held_publish(); }
            if (k == 2) { set.ch = (uint8_t)step_clamp(set.ch, s[k], 0, 16); midi_ch = set.ch; }
            if (k == 3) { set.sync_int = s[k] > 0; clock_set_sync(set.sync_int); }
        } else {
            if (k == 0) {
                uint8_t was = set.key;
                set.key = (uint8_t)((set.key + 120 + s[k]) % 12);
                key_shift(((int32_t)set.key - was + 18) % 12 - 6);
            }
            if (k == 1) set.scale = (uint8_t)(((int32_t)set.scale + (int32_t)SCALE_COUNT * 4 + s[k]) % (int32_t)SCALE_COUNT);
            if (k == 2) set.swing = (uint8_t)step_clamp(set.swing, s[k], 50, 75);
            if (k == 3) set.pure = s[k] > 0;
            scale_apply();
            held_publish();
        }
    }
}

static uint8_t button_page(uint32_t button)
{
    switch (button) {
    case BTN_HOME: return P_HOME;
    case BTN_FX: return P_FX;
    case BTN_EDIT: return P_EDIT;
    case BTN_ENV: return P_ENV;
    case BTN_LFO: return P_LFO;
    case BTN_ARP: return P_ARP;
    case BTN_SEQ: return P_SEQ;
    case BTN_GLO: return P_GLO;
    default: return 0xFF;
    }
}

static const char *page_title(uint8_t page, char *b)
{
    switch (page) {
    case P_HOME: return "ZOETROPE";
    case P_FX: put_str(put_str(b, "FX  "), fx_names[fxsel % FX_PAGES]); return b;
    case P_EDIT: return "EDIT  MOTORS";
    case P_ENV: return "ENV";
    case P_LFO: return pat.v[PR_LFO_ON] ? "LFO  ON" : "LFO  OFF";
    case P_ARP: return !pat.v[PR_ARP_ON] ? "ARP  OFF" : pat.v[PR_ARP_LATCH] ? "ARP  LATCH" : "ARP  ON";
    case P_SEQ: return rec_on ? "SEQ  REC" : clk_run ? "SEQ  >" : "SEQ";
    default: return glo_page2 ? "GLO  2" : "GLO";
    }
}

static uint16_t title_colour(uint8_t page)
{
    switch (page) {
    case P_HOME: return C_LAMP;
    case P_EDIT: return C_SLATE;
    case P_FX: return fx_colour[fxsel % FX_PAGES];
    case P_SEQ: return rec_on ? C_RED : C_INK;
    default: return C_INK;
    }
}

static void draw_footer(uint8_t page)
{
    switch (page) {
    case P_HOME: ui_footer(hold_on ? "SEL: LET GO   HOLD SEL: CUT" : "SEL: HOLD   HOLD SEL: CUT", hold_on ? C_LAMP : C_OFF); break;
    case P_FX: ui_footer(fxsel == FX_ROT ? "FX: BACK TO THE LAMP" : "FX: THE NEXT EFFECT", C_OFF); break;
    case P_EDIT: ui_footer("HOLD SEL: POWER CUT", C_OFF); break;
    case P_ENV: ui_footer("EVERY MOTOR, EVERY NOTE", C_OFF); break;
    case P_LFO: ui_footer("LFO: ON / OFF", C_OFF); break;
    case P_ARP: ui_footer(pat.v[PR_ARP_LATCH] ? "HOLD ARP: LATCH OFF" : "ARP: ON/OFF  HOLD: LATCH", C_OFF); break;
    case P_SEQ:
        ui_footer(rec_on ? (clk_run ? "TURN KNOBS: MOTION" : "REC: DONE   SEL: A REST") :
                  seq.n || lanes_used() ? "PLAY, THEN REC: KNOBS" : "REC: RECORD NOTES", rec_on ? C_RED : C_OFF);
        break;
    default: ui_footer(glo_page2 ? "GLO: KEY AND SCALE" : "KEYS: THE KEY  GLO: PAGE 2", C_OFF); break;
    }
}

#define MIX(v) (h = (h ^ (uint32_t)(v)) * 16777619u)
static uint32_t page_state(uint8_t page)
{
    uint32_t h = 2166136261u;
    MIX(fxsel); MIX(set.key); MIX(set.scale); MIX(set.swing); MIX(set.pure); MIX(set.concert); MIX(set.octave); MIX(hold_on); MIX(cut_on);
    for (uint32_t i = 0; i < NPARAM; i++) MIX(pat.v[i]);
    switch (page) {
    case P_HOME:
        for (uint32_t i = 0; i < NVOI; i++) { MIX(disp_pub[i] >> 26); MIX(voice_pub[i] >> 4); MIX(voice_lev_pub[i] >> 12); }
        MIX(ring_now_pub >> 3); MIX(focus_now_pub >> 6);
        break;
    case P_EDIT:
        for (uint32_t i = 0; i < NVOI; i++) { MIX(voice_pub[i] >> 4); MIX(speed_pub[i] >> 19); MIX(target_pub[i] >> 6); }
        break;
    case P_FX:
        if (fxsel == FX_LAMP) MIX(lamp_pub >> 10);
        if (fxsel == FX_SHUT) { MIX(shut_ph_pub >> 25); MIX(shut_pub >> 12); }
        if (fxsel == FX_ROT) { MIX(rot_ph_pub >> 26); MIX(rot_hz_pub >> 5); }
        break;
    case P_LFO: MIX(lfo_ph_pub >> 25); break;
    case P_ARP: MIX(held_seq); MIX(arp_step_pub); break;
    case P_SEQ:
        MIX(seq.n); MIX(seq_step_pub); MIX(rec_on); for (uint32_t i = 0; i < seq.n; i++) MIX(seq.note[i]);
        MIX(motion_pos() >> 8);
        for (uint32_t i = 0; i < LANES; i++) { MIX(lane[i].id); MIX(lane[i].suspended); if (lane[i].id != 0xFF) for (uint32_t k = 0; k < PTS; k++) MIX(lane[i].pt[k]); }
        break;
    default: break;
    }
    return h;
}

static uint32_t row_state(uint8_t page)
{
    uint32_t h = 2166136261u;
    MIX(glo_page2); MIX(fxsel); MIX(set.key); MIX(set.concert); MIX(set.pure); MIX(set.swing);
    for (uint32_t i = 0; i < NPARAM; i++) MIX(pat.v[i]);
    if (page == P_SEQ) { MIX(seqset.rate); MIX(seqset.gate); MIX(seq.n); MIX(seqset.motion); MIX(lanes_used()); }
    if (page == P_GLO) { MIX(set.scale); MIX(set.tempo); MIX(set.ch); MIX(set.sync_int); MIX(bpm_now()); MIX(clk_ext()); }
    return h;
}
#undef MIX

static void draw_page(uint8_t page, uint8_t whole)
{
    switch (page) {
    case P_HOME: draw_home_pic(); if (whole) for (uint32_t k = 0; k < 4u; k++) param_row(k, (uint8_t)(PR_DISC + k), C_LAMP); break;
    case P_FX: draw_fx_pic(); if (whole) for (uint32_t k = 0; k < 4u; k++) param_row(k, (uint8_t)(PR_LAMP_BASE + fxsel * 4u + k), fx_colour[fxsel % FX_PAGES]); break;
    case P_EDIT: draw_edit_pic(); if (whole) for (uint32_t k = 0; k < 4u; k++) param_row(k, (uint8_t)(PR_BRAKE + k), C_SLATE); break;
    case P_ENV: draw_env_pic(); if (whole) for (uint32_t k = 0; k < 4u; k++) param_row(k, (uint8_t)(PR_ATK + k), C_SKY); break;
    case P_LFO: draw_lfo_pic(); if (whole) for (uint32_t k = 0; k < 4u; k++) param_row(k, (uint8_t)(PR_LFO_TGT + k), C_INK); break;
    case P_ARP: draw_arp_pic(); if (whole) for (uint32_t k = 0; k < 4u; k++) param_row(k, (uint8_t)(PR_ARP_PAT + k), C_LAMP); break;
    case P_SEQ: draw_seq_pic(); if (whole) draw_seq_rows(); break;
    default: draw_glo_pic(); if (whole) draw_glo_rows(); break;
    }
}

static uint32_t idle_ok;
static void app_idle(void) { if (idle_ok) midi_poll(1); }

/* ----------------------------------------------------------------------------------------------- the loop */
#define NBTN 18u
static void app_main(void)
{
    uint32_t held_since[NBTN] = {0};
    uint32_t long_done = 0, was_on_page = 0;
    uint8_t page = P_HOME, drawn_page = 0xFF, sel_cut = 0;
    uint32_t prev_keys = 0, drawn_state = 0, drawn_rows = 0, drawn_footer = ~0u, title_state = ~0u, drawn_line = ~0u;
    static char msg[48];
#if !BOARD_SMK37
    uint8_t battery_drawn = UINT8_MAX;
#endif

    if (settings_load(&set, sizeof set) || set.ver != SET_VER) {
        set.ver = SET_VER; set.ch = 0; set.sync_int = 0; set.tempo = 100; set.key = 0; set.scale = 4;
        set.swing = 50; set.pure = 0; set.octave = 0; set.concert = 0;
    }
    if (set.ch > 16u) set.ch = 0;
    if (set.tempo < 40u || set.tempo > 240u) set.tempo = 100;
    if (set.key > 11u) set.key = 0;
    if (set.scale >= SCALE_COUNT) set.scale = 4;
    if (set.octave < -2 || set.octave > 2) set.octave = 0;
    if (set.concert < -50 || set.concert > 50) set.concert = 0;
    set.sync_int &= 1u;
    if (set.swing < 50u || set.swing > 75u) set.swing = 50;
    set.pure &= 1u;
    midi_ch = set.ch;
    clk_tempo = set.tempo;
    clock_set_sync(set.sync_int);
    scale_apply();
    presets_init();
    preset_load(0);
    sound_publish();

    draw_boot_logo();
    uint32_t boot_started = fm1_ms;
    for (;;) {
        if (mirror_poll()) drawn_page = 0xFF;
        if (backup_poll()) { platform_poll(); continue; }
        platform_poll();
        clock_poll();
        uint32_t now = fm1_ms, rel;
        uint32_t b = fm1_input_edges(&rel);
        uint32_t held_b = fm1_in.buttons;

        /* ---- buttons: pages on press; holds; taps on release */
        for (uint32_t i = 0; i < NBTN; i++) {
            uint32_t bit = 1u << i;
            if (b & bit) {
                held_since[i] = now;
                long_done &= ~bit;
                uint8_t to = button_page(i);
                if (to != 0xFF) {
                    if (page == to) was_on_page |= bit; else was_on_page &= ~bit;
                    page = to;
                }
                if (i == BTN_OCT_DOWN || i == BTN_OCT_UP) {
                    set.octave = (int8_t)step_clamp(set.octave, i == BTN_OCT_UP ? 1 : -1, -2, 2);
                    char *p = put_str(msg, "OCTAVE ");
                    if (set.octave) put_num(p, set.octave, 1); else put_str(p, "0");
                    say(msg);
                }
                if (i == BTN_SEL) sel_cut = 0;
            }
            /* SEL held: POWER CUT, for as long as it is held */
            if (i == BTN_SEL && (held_b & bit) && !(rec_on && !clk_run) && now - held_since[i] >= PUSH_MS) {
                if (!sel_cut) say("POWER CUT: WINDING DOWN");
                sel_cut = 1;
                cut_on = 1;
            }
            if ((held_b & bit) && !(long_done & bit) && now - held_since[i] >= LONG_MS && !(b & bit)) {
                if (i == BTN_SEQ && page == P_SEQ) { long_done |= bit; seq.n = 0; say("SEQ NOTES CLEARED"); }
                if (i == BTN_REC) { long_done |= bit; motion_clear(); say("MOTION CLEARED"); }
                if (i == BTN_ARP) {
                    long_done |= bit;
                    pat.v[PR_ARP_LATCH] = !pat.v[PR_ARP_LATCH];
                    if (pat.v[PR_ARP_LATCH]) { pat.v[PR_ARP_ON] = 1; say("LATCH: IT PLAYS ON"); }
                    else { arp_unlatch(); say("ARP LATCH OFF"); }
                }
            }
            if ((rel & bit) && !(long_done & bit)) {
                if (i == BTN_FX && (was_on_page & bit)) fxsel = (uint8_t)((fxsel + 1u) % FX_PAGES);
                if (i == BTN_GLO && (was_on_page & bit)) glo_page2 = !glo_page2;
                if (i == BTN_LFO && (was_on_page & bit)) { pat.v[PR_LFO_ON] = !pat.v[PR_LFO_ON]; say(pat.v[PR_LFO_ON] ? "LFO ON" : "LFO OFF"); }
                if (i == BTN_ARP && (was_on_page & bit)) {
                    all_off();
                    pat.v[PR_ARP_ON] = !pat.v[PR_ARP_ON];
                    say(pat.v[PR_ARP_ON] ? "ARP ON" : "ARP OFF");
                }
                if (i == BTN_PLAY) clock_toggle();
                if (i == BTN_REC) {
                    rec_on = !rec_on;
                    rec_fresh = rec_on && !clk_run;
                    if (rec_on) page = P_SEQ;
                    say(rec_on ? (clk_run ? "REC: TURN KNOBS, PLAY KEYS" : "REC: PLAY THE NOTES") : "RECORDED");
                }
                if (i == BTN_SEL) {
                    if (sel_cut) { cut_on = 0; sel_cut = 0; say("POWER BACK: THEY SPIN UP"); }
                    else if (rec_on && !clk_run) { seq_record(0); say("A REST"); }
                    else hold_set(!hold_on);
                }
            }
        }
        if (b & (1u << BTN_SAVE)) {             /* SAVE: the sound into a USER slot, and the settings */
            uint8_t slot = preset >= FACTORY ? preset : last_user;
            store.user[slot - FACTORY] = pat;
            store.magic = PRESET_MAGIC;
            note_send(2, 0, 0, 0);
            int ok = blob_save(PRESET_BLOB, &store, sizeof store) >= 0;
            settings_save(&set, sizeof set);
            preset = last_user = slot;
            char *p = put_str(msg, ok ? "SAVED TO " : "COULD NOT SAVE ");
            preset_name(slot, p);
            say(msg);
        }

        /* ---- encoders: SELECT the EDIT page (on FX: the effect); ALGORITHM the DISC; PRESETS a sound */
        int32_t e = fm1_enc_take(ENC_SELECT);
        if (e) {
            if (page == P_FX) { fxsel = (uint8_t)step_clamp(fxsel, e, 0, FX_PAGES - 1); say(fx_names[fxsel]); }
            else page = P_EDIT;
        }
        e = fm1_enc_take(ENC_ALGORITHM);
        if (e) {
            param_turn(PR_DISC, e);
            put_str(put_str(msg, "DISC: "), discs[pat.v[PR_DISC] % DISCS].name);
            say(msg);
        }
        e = fm1_enc_take(ENC_PRESETS);
        if (e) {
            all_off();
            preset_load((uint8_t)step_clamp(preset, e, 0, FACTORY + USERS - 1));
            preset_name(preset, msg);
            say(msg);
        }
        int32_t steps[4];
        for (uint32_t k = 0; k < 4; k++) steps[k] = fm1_enc_take(ENC_KNOB1 + k);
        if (steps[0] || steps[1] || steps[2] || steps[3]) edit_page(page, steps);

        /* ---- the keys: a note each, the scale in it */
        uint32_t keys = fm1_in.notes, down = keys & ~prev_keys, up = prev_keys & ~keys;
        prev_keys = keys;
        for (uint32_t k = 0; k < 27u; k++) {
            int32_t note = lowest_note() + (int32_t)k;
            if (up >> k & 1u) play(0, (uint8_t)note);
            if (down >> k & 1u) {
                if (page == P_GLO) { glo_key((uint8_t)note); say(say_glo_key(msg)); }
                else play(1, (uint8_t)note);
            }
        }

        midi_poll(0);
        motion_poll(now);
        sound_publish();
        if (message && now - message_at > 1500u && !sel_cut) message = 0;

        /* ---- LEDs: the keys held lit; the scale's notes glow. SEL: lit in a POWER CUT, glowing with HOLD (and blinking with the newest disc) */
        for (uint32_t k = 0; k < 27u; k++) {
            int32_t n = lowest_note() + (int32_t)k, pc = (n + 1200) % 12;
            fm1_led_key(KEY_LED(k), keys >> k & 1u);
            fm1_led_key_glow(KEY_LED(k), scale_contains((uint8_t)pc));
        }
        static uint32_t beat_seen, beat_t;
        if (clk_ui_beat != beat_seen) { beat_seen = clk_ui_beat; beat_t = now; }
        fm1_led_key(BTN_FX, page == P_FX);
        fm1_led_key_glow(BTN_FX, pat.v[PR_LAMP_BASE] < 100u || pat.v[PR_SH_MIX] || pat.v[PR_RO_MIX]);
        fm1_led_key(BTN_SEL, cut_on || (hold_on && (disp_pub[newest_pub >= 0 ? newest_pub : 0] >> 30) == 0u));
        fm1_led_key_glow(BTN_SEL, hold_on);
        fm1_led_key(BTN_OCT_UP, set.octave > 0);
        fm1_led_key(BTN_OCT_DOWN, set.octave < 0);
        fm1_led_key(BTN_PLAY, clk_run && now - beat_t > 90u);
        fm1_led_key(BTN_REC, rec_on && (now / 300u) % 2u == 0);
        fm1_led_key_glow(BTN_REC, lanes_used() != 0);
        fm1_led_key(BTN_HOME, page == P_HOME || lim_pub < 26000);
        fm1_led_key(BTN_SEQ, page == P_SEQ);
        fm1_led_key_glow(BTN_SEQ, seq.n != 0);
        fm1_led_key(BTN_EDIT, page == P_EDIT);
        fm1_led_key(BTN_ENV, page == P_ENV);
        fm1_led_key(BTN_LFO, page == P_LFO);
        fm1_led_key_glow(BTN_LFO, pat.v[PR_LFO_ON] && pat.v[PR_LFO_DEPTH]);
        fm1_led_key(BTN_ARP, page == P_ARP);
        fm1_led_key_glow(BTN_ARP, pat.v[PR_ARP_ON]);
        fm1_led_key(BTN_GLO, page == P_GLO);
        fm1_led_key(BTN_SAVE, message && message == msg && now - message_at < 1500u && preset >= FACTORY);

        /* ---- the screen */
        if (drawn_page == 0xFF && now - boot_started < BOOT_LOGO_MS && !b && !keys) continue;
        idle_ok = 1;
        uint8_t whole = page != drawn_page;
        if (whole) {
            lcd_fill(0, 0, 240, 240, C_BG);
            ui_divider(40, C_RULE);
            ui_divider(211, C_RULE);
            drawn_page = page;
            drawn_footer = drawn_line = title_state = ~0u;
#if !BOARD_SMK37
            battery_drawn = UINT8_MAX - 1u;
#endif
        }
        char tb[32];
        const char *title = page_title(page, tb);
        uint32_t ts = 2166136261u;
        for (const char *c = title; *c; c++) ts = (ts ^ (uint8_t)*c) * 16777619u;
        ts ^= (uint32_t)page << 24 ^ (uint32_t)title_colour(page) * 31u;
        if (ts != title_state) {
            lcd_fill(UI_LEFT, 10, UI_WIDTH - UI_BATTERY_WIDTH - 4u, 26, C_BG);
            ui_text(UI_LEFT, 13, UI_WIDTH - UI_BATTERY_WIDTH - 8u, &UI_LARGE, title, title_colour(page), 0);
            title_state = ts;
        }
        uint32_t vs = 0;
        for (uint32_t i = 0; i < NVOI; i++) vs = vs << 1 | (voice_pub[i] >= 0);
        uint32_t ls = (uint32_t)(out_lev_pub >> 9) ^ (uint32_t)preset << 12 ^ (uint32_t)hold_on << 17 ^ (uint32_t)cut_on << 18 ^
                      vs << 19 ^ (uint32_t)(lim_pub < 30000) << 24 ^ (uint32_t)page << 26;
        if (ls != drawn_line) { draw_sound_line(); drawn_line = ls; }
        uint32_t ps = page_state(page), rs = row_state(page);
        if (whole || ps != drawn_state || rs != drawn_rows) {
            draw_page(page, whole || rs != drawn_rows);
            drawn_state = ps;
            drawn_rows = rs;
        }
        uint32_t fs = (uint32_t)(uintptr_t)message ^ message_at * 31u ^ (uint32_t)page << 3 ^ (uint32_t)pat.v[PR_ARP_ON] << 9 ^
                      (uint32_t)rec_on << 10 ^ (uint32_t)glo_page2 << 13 ^ (uint32_t)hold_on << 14 ^
                      (uint32_t)clk_run << 15 ^ (uint32_t)(seq.n != 0) << 16 ^ lanes_used() << 17 ^ (uint32_t)fxsel << 20;
        if (fs != drawn_footer) {
            if (message) ui_footer(message, C_INK); else draw_footer(page);
            drawn_footer = fs;
        }
#if !BOARD_SMK37
        uint8_t battery_level = read_battery_level(now);
        if (battery_drawn != battery_level) { draw_battery(battery_level); battery_drawn = battery_level; }
#endif
        idle_ok = 0;
    }
}
