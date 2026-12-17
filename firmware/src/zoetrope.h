/* SPDX-License-Identifier: GPL-3.0-only */
/* ZOETROPE's sound: four motors spin printed discs in front of a light sensor. Everything here runs in the audio
 * interrupt (or is set up for it by the main loop).
 *
 *   A MOTOR        one a voice. A key sets the speed it is driven to; the motor has weight, so it takes its time to get
 *                  there (TORQUE), may swing past the note and settle back (BOUNCE), and never runs quite even (WOBBLE).
 *                  Let go of the key: the brake slows it down (BRAKE), the pitch falls as the note fades. A motor that has
 *                  stopped spins up from nothing for its next note.
 *   A DISC         three rings of a printed pattern (DISC chooses which): the inner ring sets the note; the outer ones
 *                  repeat their pattern more often in a turn, so they sound higher. RING moves the sensor across them
 *                  (between two rings it reads both). FOCUS is the sensor's distance: close, it reads every sharp edge
 *                  (bright); far, the print blurs to a soft wave. A fast ring is always read a little blurred: nothing
 *                  over the top of hearing gets through (no aliasing).
 *   HOLD / POWER CUT (SEL) HOLD keeps the motors driven after the keys are let go. POWER CUT (SEL held) takes their
 *                  power away: they wind down together, each at its own rate (CUT), and spin back up when you let go.
 *   THE EFFECTS    in series, after the motors: LAMP (a filter that a lamp opens: the louder, the brighter, and the
 *                  glow fades slowly), SHUTTER (a slotted disc chopping the light, on the tempo and its SWING, or at
 *                  audio rates), ROTOR (a spinning horn: its speed changes with weight; POWER CUT stops it too).
 *   THE LIMITER    last: a DC blocker and a smooth peak limiter; below it the sound is never bent.
 *
 * Every number is an integer (no FPU): pitches in 1/256 semitone (Q8), levels Q15 (32768 = 1.0). The control rate is a
 * block of 16 frames (2756 Hz); the motors' speed is worked out there, the sound at the full 44.1 kHz. */
#include "zoetrope_tables.h"

#define SUB 16u
#define Q15 32767
#define NVOI 4u                                 /* the motors */
#define NRING 3u                                /* the rings on a disc */
#define ROT_N 1024u                             /* the rotor's line: 23 ms */
#define LIM_T 14000                             /* the limiter turns down what goes over this */
#define LIM_CEIL 16000                          /* and nothing goes over this */

static inline int32_t sinq(uint32_t ph)         /* 2^32 a cycle -> -32767..32767 */
{
    uint32_t i = ph >> 22, f = (ph >> 6) & 0xFFFFu;
    int32_t a = sine1k[i], b = sine1k[i + 1u];
    return a + (((b - a) * (int32_t)f) >> 16);
}
static inline int32_t clampi(int32_t v, int32_t lo, int32_t hi) { return v < lo ? lo : v > hi ? hi : v; }
static inline int32_t mul15(int32_t a, int32_t b) { return (int32_t)(((int64_t)a * b) >> 15); }
static uint32_t rnd_next(uint32_t *s) { *s = *s * 1664525u + 1013904223u; return *s >> 16; }   /* 0..65535 */

static uint32_t pitch_inc(int32_t p)            /* a pitch (Q8 semitones) -> the phase step a 44.1 kHz frame */
{
    p = clampi(p, 0, 135 * 256);
    uint32_t oct = (uint32_t)p / 3072u, r = (uint32_t)p - oct * 3072u, i = r >> 2, f = r & 3u;
    uint32_t a = exp2_q30[i], ratio = a + (((exp2_q30[i + 1u] - a) * f) >> 2);
    return (uint32_t)(((uint64_t)INC_NOTE0 * ratio) >> 30) << oct;
}
static uint32_t pitch_hz_q8(int32_t p)          /* a pitch -> Hz (Q8) */
{
    p = clampi(p, 0, 127 * 256 + 255);
    uint32_t n = (uint32_t)p >> 8, f = (uint32_t)p & 255u;
    return (uint32_t)(((uint64_t)hz_q8[n] * exp2_q30[f >> 2]) >> 30);
}
static int32_t lpk_at(int32_t p)                /* a cutoff (Q8 pitch) -> a one-pole low-pass's coefficient (Q16) */
{
    p = clampi(p, 0, 136 * 256 - 1);
    uint32_t i = (uint32_t)p >> 6, f = (uint32_t)p & 63u;
    int32_t a = (int32_t)lp_k[i], b = (int32_t)lp_k[i + 1u];
    return a + (((b - a) * (int32_t)f) >> 6);
}
static int32_t log2_q8(uint32_t v)              /* log2(v) in Q8 (v > 0), near enough for a choice of blur */
{
    int32_t e = 31;
    while (e > 0 && !(v >> e)) e--;
    uint32_t m = e >= 8 ? v >> (e - 8) : v << (8 - e);   /* 256 .. 511 */
    int32_t f = (int32_t)m - 256;
    return e * 256 + f + ((f * (256 - f)) >> 9);  /* (log2(1 + x) ~ x + x (1 - x) / 2.9) */
}

/* ============================================================================ the discs */
enum { PT_SINE, PT_TRIANGLE, PT_SAW, PT_SQUARE, PT_SLIT, PT_STEPS, PT_CRESCENT, PT_COMB };
typedef struct { const char *name; uint8_t count[NRING], pat[NRING]; } disc_t;
/* count: how many times a ring's pattern goes round in one turn of the disc. The inner ring is the note. */
static const disc_t discs[] = {
    {"GRADIENT", {1, 2, 3}, {PT_SINE, PT_SINE, PT_SINE}},          /* the note, its octave, the twelfth */
    {"SPOKES", {1, 3, 5}, {PT_SQUARE, PT_SQUARE, PT_SQUARE}},       /* odd harmonics, hollow */
    {"TEETH", {1, 2, 4}, {PT_SAW, PT_SAW, PT_SAW}},                 /* saws, octave over octave */
    {"SLITS", {1, 2, 3}, {PT_SLIT, PT_SLIT, PT_SLIT}},             /* narrow slits: thin, nasal */
    {"STAIRS", {1, 2, 4}, {PT_STEPS, PT_STEPS, PT_TRIANGLE}},       /* four greys, a stepped tone */
    {"CRESCENT", {1, 2, 5}, {PT_CRESCENT, PT_TRIANGLE, PT_SINE}},   /* soft, then a bell-ish fifth partial */
    {"MOIRE", {4, 5, 6}, {PT_SINE, PT_SINE, PT_SINE}},             /* 4 : 5 : 6, a major chord across the rings */
    {"COMB", {2, 3, 7}, {PT_COMB, PT_SQUARE, PT_SLIT}},             /* 1, 1.5, 3.5 x the note: strange */
};
#define DISCS (sizeof discs / sizeof discs[0])

enum { LT_PITCH, LT_RING, LT_FOCUS, LT_ROTOR, LFO_TARGETS };
static const char *const lfo_target_names[LFO_TARGETS] = {"PITCH", "RING", "FOCUS", "ROTOR"};
enum { LS_SINE, LS_TRIANGLE, LS_SQUARE, LS_RANDOM, LFO_SHAPES };
static const char *const lfo_shape_names[LFO_SHAPES] = {"SINE", "TRIANGLE", "SQUARE", "RANDOM"};

/* the SHUTTER's rates: on the tempo (ticks of 24 a quarter), then free, in Hz */
#define SH_SYNCED 7u
#define SH_RATES 12u
static const uint8_t sh_ticks[SH_SYNCED] = {48, 24, 12, 8, 6, 4, 3};
static const uint16_t sh_hz[SH_RATES - SH_SYNCED] = {12, 30, 70, 160, 380};
static const char *const sh_rate_names[SH_RATES] = {"1/2", "1/4", "1/8", "1/8 T", "1/16", "1/16 T", "1/32",
                                                    "12 HZ", "30 HZ", "70 HZ", "160 HZ", "380 HZ"};

/* ============================================================================ the main loop's settings (published) */
static volatile uint32_t disc_ix;
static volatile int32_t ring_q8;                /* RING: 0 (inner) .. 2 x 256 (outer) */
static volatile int32_t focus_q8;               /* FOCUS: the blur, in blur steps (Q8): 0 sharp .. (NBLUR - 1) x 256 */
static volatile int32_t torque_w_q24 = 1000000; /* TORQUE: the motor's natural speed, a block (Q24 of a radian) */
static volatile int32_t bounce_z_q16 = 45875;   /* BOUNCE: the servo's damping (Q16: 1.0 settles without swinging) */
static volatile int32_t brake_fall_q16;         /* BRAKE: the speed's fall a block once let go (Q16; 0: no brake) */
static volatile int32_t cut_fall_q16 = 65500;   /* POWER CUT: the speed's fall a block (Q16), the fastest motor's */
static volatile int32_t wobble_q8;              /* WOBBLE: its depth, in 1/256 semitone */
static volatile int32_t atk_step = 4000, dec_fall = 32000, sus_q15 = Q15, rel_fall = 32000;
static volatile int32_t voice_lvl = 12000;
static volatile int32_t lamp_base_q8 = 100 * 256, lamp_span_q8, lamp_glow_k = 2000, lamp_damp_q15 = 40000;
static volatile uint32_t lamp_open = 1;         /* (BASE at the top: the lamp's filter is out of the way) */
static volatile uint32_t sh_rate = 4, sh_on;
static volatile int32_t sh_slot_q16 = 32768, sh_edge_q16 = 6000, sh_mix_q15;
static volatile int32_t rot_speed_mhz = 800, rot_weight_q16 = 65000, rot_depth_q15, rot_mix_q15;
static volatile uint32_t lfo_inc, lfo_on_now;
static volatile int32_t lfo_depth_q15, lfo_target, lfo_shape;
static volatile int32_t level_q15 = 24000;
static volatile uint32_t fx_bpm = 120, swing_pct = 50;
static volatile uint32_t hold_on, cut_on;

/* for the screen */
static volatile int32_t note_pub = -1;          /* the newest motor's note (-1: silent) */
static volatile int32_t voice_pub[NVOI] = {-1, -1, -1, -1};   /* each motor's note while it sounds */
static volatile int32_t voice_lev_pub[NVOI];
static volatile uint32_t disp_pub[NVOI];        /* each disc as the screen shows it: turning 256 x slower (2^32 a turn) */
static volatile int32_t speed_pub[NVOI], target_pub[NVOI];   /* each motor's speed and where it is driven, as pitches */
static volatile int32_t newest_pub = -1;
static volatile int32_t lamp_pub, shut_pub = Q15;   /* the lamp's light, the shutter's opening (Q15) */
static volatile uint32_t shut_ph_pub;           /* the shutter's disc: where it is */
static volatile uint32_t rot_ph_pub;
static volatile int32_t rot_hz_pub;             /* the rotor's speed now, mHz */
static volatile int32_t cut_pub;                /* POWER CUT: how far down the motors are (Q15) */
static volatile int32_t ring_now_pub, focus_now_pub;   /* RING and FOCUS with the LFO in them (Q8) */
static volatile int32_t out_lev_pub, lim_pub = Q15;
static volatile uint32_t lfo_ph_pub;

/* ======================================================================================= the notes (queue) */
enum { EV_OFF, EV_ON, EV_ALL_OFF, EV_SHIFT };   /* (EV_SHIFT: every note sounding moves by pitch) */
typedef struct { uint8_t type, note; int16_t pitch; } nev_t;   /* pitch Q8 (the scale already in it) */
#define NQ 64u
static nev_t nq[NQ];
static volatile uint32_t nq_w, nq_r;
static void ev_send(uint8_t type, uint8_t note, int32_t pitch)   /* (the main loop) */
{
    if (nq_w - nq_r >= NQ) return;
    nev_t e = {type, note, (int16_t)pitch};
    nq[nq_w % NQ] = e;
    nq_w++;
}
static void note_send(uint8_t on, uint8_t note, int32_t pitch, int32_t vel)   /* (on 2 = all off, 3 = move by pitch) */
{
    (void)vel;
    ev_send(on == 3u ? EV_SHIFT : on == 2u ? EV_ALL_OFF : on ? EV_ON : EV_OFF, note, pitch);
}

/* ============================================================================================== the motors */
typedef struct {
    uint32_t rev, disp;                         /* the disc's turn (2^32 a turn); the screen's, 256 x slower */
    int64_t speed, vel;                         /* the turn's step a frame (Q8), and how fast that changes */
    int32_t target;                             /* the note (Q8 pitch) */
    int32_t env, amp;                           /* Q15 */
    int32_t wob, wob_to;                        /* WOBBLE now and where it drifts (Q8 semitones, before its depth) */
    uint32_t wob_n, rnd, age;
    uint8_t gate, held, note, stage;
} voice_t;
static voice_t vo[NVOI];
static uint32_t age_ctr;
static int32_t newest = -1;
static int32_t vshare = Q15;                    /* each motor's share of the level (Q15) */
static const int32_t cut_spread[NVOI] = {16, 13, 11, 9};   /* (each winds down its own way: a share of the fall, /16) */

static void voice_start(uint32_t i, uint8_t note, int32_t pitch)
{
    voice_t *v = &vo[i];
    v->note = note;
    v->target = clampi(pitch, 12 * 256, 120 * 256);
    if (!v->gate && !v->held) v->stage = 0;     /* (a new note: the envelope from where it is) */
    if (!v->rnd) v->rnd = 0x9E3779B9u * (i + 1u);
    v->gate = 1;
    v->held = 0;
    v->age = ++age_ctr;
    newest = (int32_t)i;
}

static void key_on(uint8_t note, int32_t pitch)
{
    note &= 127u;
    uint32_t pick = NVOI, oldest = ~0u;
    for (uint32_t i = 0; i < NVOI; i++)         /* the same note again: that motor */
        if ((vo[i].gate || vo[i].held || vo[i].env) && vo[i].note == note) { pick = i; break; }
    if (pick == NVOI)
        for (uint32_t i = 0; i < NVOI; i++) if (!vo[i].gate && !vo[i].held && !vo[i].env) { pick = i; break; }
    if (pick == NVOI)                           /* none free: the oldest let go (a held one too), else the oldest */
        for (uint32_t pass = 0; pass < 2u && pick == NVOI; pass++)
            for (uint32_t i = 0; i < NVOI; i++)
                if ((pass || !vo[i].gate) && vo[i].age < oldest) { oldest = vo[i].age; pick = i; }
    voice_start(pick, note, pitch);
}

static void key_off(uint8_t note)
{
    note &= 127u;
    for (uint32_t i = 0; i < NVOI; i++)
        if (vo[i].gate && vo[i].note == note) { if (hold_on) vo[i].held = 1; vo[i].gate = 0; }
}

static void keys_all_off(void)
{
    for (uint32_t i = 0; i < NVOI; i++) { vo[i].gate = 0; vo[i].held = 0; }
}

/* (the ARP and the SEQ call these) */
static void voice_on(uint8_t note, int32_t pitch, int32_t vel) { (void)vel; key_on(note, pitch); }
static void voice_off(uint8_t note) { key_off(note); }

/* ---- SWING: of every two steps the first is longer (50 %: even .. 75 %: a dotted feel) */
static uint32_t swing_step(uint32_t tick, uint32_t per)   /* the step a tick falls in, swung */
{
    uint32_t pair = 2u * per, b = (pair * swing_pct + 50u) / 100u;
    if (b < 1u) b = 1u;
    if (b >= pair) b = pair - 1u;
    return tick / pair * 2u + (tick % pair >= b);
}

/* ---- the ARP (in the ISR: on the clock's ticks while it runs, else on its own grid at the tempo) */
enum { AP_UP, AP_DOWN, AP_UPDOWN, AP_RANDOM, AP_ORDER, ARP_PATTERNS };
static const char *const arp_pattern_names[ARP_PATTERNS] = {"UP", "DOWN", "UP DOWN", "RANDOM", "AS PLAYED"};
static const uint8_t arp_div[] = {24, 16, 12, 8, 6, 4, 3};      /* ticks of 24 a quarter */
static const char *const arp_rate_names[] = {"1/4", "1/4 T", "1/8", "1/8 T", "1/16", "1/16 T", "1/32"};
#define ARP_RATES (sizeof arp_div)
#define HELD_MAX 16u
static struct { uint8_t note[HELD_MAX]; int16_t pitch[HELD_MAX]; uint8_t n; } held_pub;   /* as played (main loop) */
static volatile uint32_t held_seq;
static volatile uint32_t arp_on, arp_pattern, arp_rate = 4, arp_octaves = 1, arp_gate_q8 = 128;
static uint32_t arp_pos, arp_rnd = 0x2545F491u, arp_grid, arp_last_clk = ~0u, arp_gate_left, arp_odd;
static uint8_t arp_note_on, arp_sounding;
static volatile int32_t arp_step_pub = -1;

static void arp_fire(void)
{
    uint8_t n = held_pub.n;
    if (arp_note_on) { voice_off(arp_sounding); arp_note_on = 0; }
    if (!n) return;
    uint8_t idx[HELD_MAX];                      /* the held notes, low to high (or as played) */
    for (uint8_t i = 0; i < n; i++) idx[i] = i;
    if (arp_pattern != AP_ORDER)
        for (uint8_t i = 1; i < n; i++) { uint8_t t = idx[i]; int8_t j = (int8_t)i - 1;
            while (j >= 0 && held_pub.pitch[idx[j]] > held_pub.pitch[t]) { idx[j + 1] = idx[j]; j--; } idx[j + 1] = t; }
    uint32_t oct = arp_octaves ? arp_octaves : 1u, len = n * oct, i;
    switch (arp_pattern) {
    case AP_DOWN: i = len - 1u - arp_pos % len; break;
    case AP_UPDOWN: { uint32_t per = len > 1u ? 2u * len - 2u : 1u, p = arp_pos % per; i = p < len ? p : per - p; break; }
    case AP_RANDOM: i = rnd_next(&arp_rnd) % len; break;
    default: i = arp_pos % len; break;
    }
    arp_pos++;
    uint8_t k = idx[i % n];
    int32_t pitch = held_pub.pitch[k] + (int32_t)(i / n) * 3072;
    arp_sounding = (uint8_t)clampi(held_pub.note[k] + (int32_t)(i / n) * 12, 0, 127);
    voice_on(arp_sounding, pitch, 0);
    arp_note_on = 1;
    arp_step_pub = (int32_t)i;
}

/* ---- the SEQ: 32 steps, a note each (0 = a rest), played while the transport runs */
#define SEQ_MAX 32u
static struct { uint8_t note[SEQ_MAX]; uint8_t n; } seq;   /* (the main loop writes; the ISR reads) */
static volatile uint32_t seq_rate = 4, seq_gate_q8 = 160;
static volatile int32_t seq_step_pub = -1;
static uint8_t seq_note_on, seq_sounding;
static uint32_t seq_gate_left, seq_last_step = ~0u;
static int32_t seq_pitch_of(uint8_t note);      /* (the scale: dinghy.c) */

static void seq_arp_block(uint32_t n)
{
    uint32_t bpm = fx_bpm ? fx_bpm : 120u;
    uint32_t per = arp_div[arp_rate % ARP_RATES];
    uint32_t step_frames = 110250u * per / bpm;   /* 44100 x 60 / 24 / bpm x ticks */
    /* (swung: the first of two steps longer, the second shorter) */
    uint32_t this_step = step_frames * 2u * (arp_odd ? 100u - swing_pct : swing_pct) / 100u;
    uint8_t tick = 0;
    if (clk_run) {
        uint32_t t = swing_step(clk_tick, per);
        if (t != arp_last_clk) { arp_last_clk = t; tick = 1; arp_grid = 0; } else arp_grid += n;
    } else {
        arp_last_clk = ~0u;
        arp_grid += n;
        if (arp_grid >= this_step) { arp_grid -= this_step; if (arp_grid >= step_frames) arp_grid = 0; tick = 1; arp_odd ^= 1u; }
    }
    static uint8_t had_notes;
    uint8_t notes = held_pub.n != 0 && arp_on;
    if (notes && !had_notes) { arp_pos = 0; arp_odd = 0; arp_grid = 0; arp_fire(); arp_gate_left = step_frames * arp_gate_q8 >> 8; tick = 0; }
    if (!notes && had_notes && arp_note_on) { voice_off(arp_sounding); arp_note_on = 0; arp_step_pub = -1; }
    had_notes = notes;
    if (notes && tick) { arp_fire(); arp_gate_left = step_frames * arp_gate_q8 >> 8; }
    if (arp_note_on) { if (arp_gate_left > n) arp_gate_left -= n; else { voice_off(arp_sounding); arp_note_on = 0; } }

    /* the SEQ */
    if (clk_run && seq.n) {
        uint32_t sp = arp_div[seq_rate % ARP_RATES], abs = swing_step(clk_tick, sp), s = abs % seq.n;
        if (abs != seq_last_step) {
            seq_last_step = abs;
            if (seq_note_on) { voice_off(seq_sounding); seq_note_on = 0; }
            seq_step_pub = (int32_t)s;
            if (seq.note[s]) {
                seq_sounding = seq.note[s];
                voice_on(seq_sounding, seq_pitch_of(seq_sounding), 0);
                seq_note_on = 1;
                seq_gate_left = 110250u * sp / bpm * seq_gate_q8 >> 8;
            }
        }
        if (seq_note_on) { if (seq_gate_left > n) seq_gate_left -= n; else { voice_off(seq_sounding); seq_note_on = 0; } }
    } else {
        if (seq_note_on) { voice_off(seq_sounding); seq_note_on = 0; }
        seq_step_pub = -1;
        seq_last_step = ~0u;
    }
}

/* ============================================================================================== the LFO */
static uint32_t lfo_ph, lfo_rnd = 0x1234567u;
static int32_t lfo_hold, lfo_prev_half;
static int32_t lfo_value(uint32_t ph)           /* -32767 .. 32767 */
{
    switch (lfo_shape) {
    case LS_TRIANGLE: { int32_t t = (int32_t)(ph >> 16); return t < 32768 ? t * 2 - 32767 : (65535 - t) * 2 - 32767; }
    case LS_SQUARE: return ph < 0x80000000u ? 32767 : -32767;
    case LS_RANDOM:
        if ((int32_t)(ph >> 31) != lfo_prev_half) { lfo_prev_half = (int32_t)(ph >> 31); lfo_hold = (int32_t)rnd_next(&lfo_rnd) - 32768; }
        return lfo_hold;
    default: return sinq(ph);
    }
}

/* ============================================================================================== the reading
 * A motor's numbers for one block: the turn's step, and for the two rings the sensor reads (RING between them), each
 * ring's count, its two blurs (FOCUS between them) and its level. */
typedef struct {
    uint32_t inc;                               /* the turn's step a frame */
    uint32_t cnt[2];                            /* the two rings' counts */
    const int16_t *ta[2], *tb[2];               /* each ring's pattern, at two blurs */
    int32_t wb[2];                              /* between the blurs (Q8) */
    int32_t g[2];                               /* each ring's share (Q15): RING, and a fade near the top */
    int32_t amp0, amp_step;
    uint8_t live, two;
} vblock_t;

static void ring_setup(vblock_t *vb, uint32_t k, uint32_t ring, uint32_t inc, int32_t focus, int32_t share)
{
    const disc_t *d = &discs[disc_ix % DISCS];
    uint32_t c = d->count[ring], c0 = d->count[0];
    vb->cnt[k] = c;
    uint64_t rinc = (uint64_t)inc * c;          /* the ring's pattern: its phase step a frame */
    /* the blur: FOCUS (the sensor's distance, a fixed width on the disc: a ring with more repeats is read blurrier),
     * and never less than the ring's speed needs (its harmonics past ~20 kHz 30 dB down: sigma >= 0.84 x step) */
    int32_t lv = focus + log2_q8(c * 256u / c0) - 8 * 256;
    uint32_t need = (uint32_t)(rinc >> 12);     /* (the step in 2^-20 of a cycle) */
    if (need) {                                 /* log2(0.84 x step / 0.003): 0.84 / 0.003 = 280 */
        int32_t la = log2_q8((uint32_t)((uint64_t)need * 280u >> 4)) - 16 * 256;
        if (la > lv) lv = la;
    }
    lv = clampi(lv, 0, (int32_t)(NBLUR - 1u) * 256 - 1);
    uint32_t b = (uint32_t)lv >> 8, pt = d->pat[ring];
    vb->ta[k] = &disc_q15[(pt * NBLUR + b) * 257u];
    vb->tb[k] = &disc_q15[(pt * NBLUR + b + 1u) * 257u];
    vb->wb[k] = lv & 255;
    /* a ring whose pattern goes past 12 kHz fades out by 18 kHz (its blur alone is no longer enough) */
    uint32_t top = (uint32_t)(rinc >> 16);      /* (12 kHz: a step of 1169000 x 2^16 / 2^16 ... in 2^-16 cycles) */
    int32_t fade = Q15;
    if (top > 17836u) fade = top >= 26755u ? 0 : (int32_t)((26755u - top) * 32767u / 8919u);
    vb->g[k] = mul15(share, fade);
}

static void voice_setup(vblock_t *vb, voice_t *v, int32_t ring, int32_t focus, int32_t amp)
{
    const disc_t *d = &discs[disc_ix % DISCS];
    uint32_t c0 = d->count[0];
    uint32_t inc = (uint32_t)(v->speed >> 8) / c0;   /* (the turn: the inner ring goes round c0 times in it) */
    vb->inc = inc;
    int32_t r = clampi(ring, 0, 2 * 256);
    uint32_t r0 = (uint32_t)r >> 8, t = (uint32_t)r & 255u;
    if (r0 >= 2u) { r0 = 1u; t = 256u; }
    ring_setup(vb, 0, r0, inc, focus, (int32_t)(256u - t) * 128);
    vb->two = t != 0u;
    if (vb->two) ring_setup(vb, 1, r0 + 1u, inc, focus, (int32_t)t * 128);
    vb->amp0 = v->amp;
    vb->amp_step = (amp - v->amp) / (int32_t)SUB;
    v->amp = amp;
    vb->live = vb->amp0 != 0 || amp != 0;
}

static inline int32_t ring_read(const vblock_t *vb, uint32_t k, uint32_t rev)
{
    uint32_t ph = rev * vb->cnt[k], i = ph >> 24, f = (ph >> 16) & 255u;
    const int16_t *a = vb->ta[k], *b = vb->tb[k];
    int32_t ya = a[i] + (((a[i + 1u] - a[i]) * (int32_t)f) >> 8);
    int32_t yb = b[i] + (((b[i + 1u] - b[i]) * (int32_t)f) >> 8);
    return ya + (((yb - ya) * vb->wb[k]) >> 8);
}

/* ---- the motor: driven to its note (a servo with weight: TORQUE its speed, BOUNCE its damping), or braking, or with
 * no power at all (POWER CUT) */
static void motor_block(voice_t *v, uint32_t i, int32_t vib)
{
    /* WOBBLE: the speed drifts to a new place every so often, smoothly */
    if (!v->wob_n--) { v->wob_n = 60u + (rnd_next(&v->rnd) & 255u); v->wob_to = (int32_t)rnd_next(&v->rnd) - 32768; }
    v->wob += (v->wob_to - v->wob) >> 7;
    int32_t p = v->target + vib + (int32_t)(((int64_t)v->wob * wobble_q8) >> 15);
    int64_t tgt = (int64_t)pitch_inc(p) << 8;
    uint8_t driven = (v->gate || v->held || !brake_fall_q16) && !cut_on;
    if (driven) {
        /* acc = w^2 (target - speed) - 2 z w vel (w, a radian a block, Q16; the products in Q32) */
        int64_t w = torque_w_q24, w2 = (w * w) >> 24, zw2 = (2 * w * bounce_z_q16) >> 16;   /* (Q24) */
        int64_t err = tgt - v->speed;
        v->vel += ((err * w2) >> 24) - ((v->vel * zw2) >> 24);
        v->speed += v->vel;
    } else {
        int32_t fall = cut_on ? 65536 - (((65536 - cut_fall_q16) * cut_spread[i]) >> 4) : brake_fall_q16;
        if (fall > 65535) fall = 65535;
        v->speed = (v->speed >> 16) * fall + (((v->speed & 0xFFFF) * fall) >> 16);
        v->vel = 0;
    }
    if (v->speed < 0) { v->speed = 0; v->vel = 0; }
    int64_t top = (int64_t)pitch_inc(124 * 256) << 8;
    if (v->speed > top) { v->speed = top; v->vel = 0; }
}

/* ============================================================================================== the effects */
/* LAMP: a state-variable low-pass, its cutoff where the lamp's light puts it */
static int32_t lamp_env, lamp_lp, lamp_bp, lamp_f_s;
/* SHUTTER */
static uint32_t sh_ph, sh_last_tick = ~0u;
/* ROTOR */
static int16_t rot_buf[ROT_N];
static uint32_t rot_w, rot_ph;
static int32_t rot_mhz_s;                       /* its speed now, mHz (Q8) */

/* ================================================================================================ the block */
static int32_t out_dc[2], lim_env;
static int32_t ring_s, focus_s;                 /* RING and FOCUS, gliding (Q16) */
static uint32_t prev_hold;

static void zoetrope_block(int32_t *out, uint32_t frames)
{
    /* ---- the events from the main loop */
    while (nq_r != nq_w) {
        nev_t e = nq[nq_r % NQ];
        nq_r++;
        switch (e.type) {
        case EV_ON: key_on(e.note, e.pitch); break;
        case EV_OFF: key_off(e.note); break;
        case EV_SHIFT:                          /* (a new KEY: the motors sounding are driven to their notes moved) */
            for (uint32_t i = 0; i < NVOI; i++)
                if (vo[i].gate || vo[i].held || vo[i].env) vo[i].target = clampi(vo[i].target + e.pitch, 12 * 256, 120 * 256);
            break;
        default: keys_all_off(); break;
        }
    }
    if (prev_hold && !hold_on)                  /* HOLD let go: the notes it kept end */
        for (uint32_t i = 0; i < NVOI; i++) if (vo[i].held) { vo[i].held = 0; vo[i].gate = 0; }
    prev_hold = hold_on;

    for (uint32_t b = 0; b < frames; b += SUB) {
        uint32_t n = frames - b < SUB ? frames - b : SUB;
        seq_arp_block(n);

        /* ---- the LFO */
        lfo_ph += lfo_inc * n;
        lfo_ph_pub = lfo_ph;
        int32_t lfo = lfo_on_now ? mul15(lfo_value(lfo_ph), lfo_depth_q15) : 0;
        int32_t vib = 0, l_ring = 0, l_focus = 0, l_rot = 0;
        switch (lfo_target) {
        case LT_PITCH: vib = (lfo * 256) >> 15; break;              /* (a semitone either way, through the motor's weight) */
        case LT_RING: l_ring = (lfo * 256) >> 15; break;            /* (a ring either way) */
        case LT_FOCUS: l_focus = (lfo * 3 * 256) >> 15; break;      /* (three blur steps either way) */
        default: l_rot = lfo; break;
        }
        ring_s += (ring_q8 * 256 - ring_s) >> 6;
        focus_s += (focus_q8 * 256 - focus_s) >> 6;
        int32_t ring = clampi((ring_s >> 8) + l_ring, 0, 512), focus = clampi((focus_s >> 8) + l_focus, 0, (int32_t)(NBLUR - 1u) * 256);
        ring_now_pub = ring;
        focus_now_pub = focus;

        /* ---- the motors: envelope, speed, their numbers for this block */
        vblock_t vb[NVOI];
        {
            static const int32_t share[NVOI + 1u] = {Q15, Q15, 23170, 18919, 16384};
            uint32_t on = 0;
            for (uint32_t i = 0; i < NVOI; i++) on += vo[i].gate || vo[i].held || vo[i].env > 0;
            vshare += (share[on] - vshare) >> 5;
        }
        int32_t cut_sum = 0;
        for (uint32_t i = 0; i < NVOI; i++) {
            voice_t *v = &vo[i];
            if (v->gate || v->held) {
                if (!v->stage) { v->env += atk_step; if (v->env >= Q15) { v->env = Q15; v->stage = 1; } }
                else v->env = sus_q15 + mul15(v->env - sus_q15, dec_fall);
            } else { v->env = mul15(v->env, rel_fall); if (v->env < 24) v->env = 0; }
            motor_block(v, i, vib);
            voice_setup(&vb[i], v, ring, focus, mul15(mul15(v->env, voice_lvl), vshare));
            voice_pub[i] = v->env > 300 ? v->target : -1;
            voice_lev_pub[i] = v->env;
            v->disp += (vb[i].inc >> 8) * n;
            disp_pub[i] = v->disp;
            speed_pub[i] = (int32_t)(v->speed >> 8 > 0x7FFFFFFF ? 0x7FFFFFFF : v->speed >> 8);
            target_pub[i] = v->target;
            if (v->env > 300) {                 /* (how far its speed is under its note: 32-bit, the chip divides no more) */
                uint32_t t = pitch_inc(v->target);
                cut_sum += clampi((int32_t)((uint32_t)(v->speed >> 8) / ((t >> 15) + 1u)), 0, Q15);
            } else cut_sum += Q15;
        }
        cut_pub = cut_sum / (int32_t)NVOI;
        int32_t nw = newest;
        newest_pub = nw;
        note_pub = nw >= 0 && vo[nw].env > 300 ? vo[nw].target : -1;

        /* ---- LAMP: the light follows the level (fast up, GLOW down); the cutoff from BASE up by SPAN with it */
        int32_t lamp_f = 0, lamp_q = lamp_damp_q15;
        int32_t lamp_in = clampi(mul15(lamp_q, 36045), 13000, Q15);   /* (PEAK: what goes in turned down, its ring no louder) */
        if (!lamp_open) {
            int32_t lp = lamp_base_q8 + (int32_t)(((int64_t)lamp_span_q8 * clampi(lamp_env >> 6, 0, Q15)) >> 15);
            lp = clampi(lp, 24 * 256, 118 * 256);   /* (under ~7.5 kHz: the filter stays steady) */
            lamp_f = lpk_at(lp);                    /* (Q16: ~2 pi fc / fs, near enough to 2 sin(pi fc / fs) up there) */
            lamp_f_s += (lamp_f - lamp_f_s) >> 2;
            lamp_f = lamp_f_s;
        }
        lamp_pub = clampi(lamp_env >> 6, 0, Q15);

        /* ---- SHUTTER: its step on the tempo (with SWING), or free at its rate */
        uint32_t sr = sh_rate % SH_RATES, synced = sr < SH_SYNCED;
        uint32_t sh_inc;                        /* the shutter's phase a frame: 2^32 for two steps (a pair) */
        if (synced) {
            uint32_t bpm = fx_bpm ? fx_bpm : 120u, pair = 2u * sh_ticks[sr];
            sh_inc = bpm * 38956u / pair;       /* (2^32 x 24 / 60 / 44100 = 38956: a tick a frame, at 1 BPM) */
            if (clk_run && clk_tick != sh_last_tick) {   /* (the clock leads: on each tick, where the pair is) */
                sh_last_tick = clk_tick;
                sh_ph = (clk_tick % pair) * (0xFFFFFFFFu / pair);
            }
        } else sh_inc = sh_hz[sr - SH_SYNCED] * 97392u;   /* (2^32 / 44100) */
        if (!clk_run) sh_last_tick = ~0u;
        int32_t sw = synced ? (int32_t)swing_pct * 655 : 32768;   /* (where the second step starts in the pair, Q16) */
        int32_t slot = sh_slot_q16, edge = sh_edge_q16, smix = sh_on ? sh_mix_q15 : 0;
        uint32_t inv_a = 0xFFFFFFFFu / (uint32_t)sw, inv_b = sw < 65536 ? 0xFFFFFFFFu / (uint32_t)(65536 - sw) : 0;
        uint32_t inv_e = edge ? 0x80000000u / (uint32_t)edge : 0;   /* (the ramps: p x 2^15 / EDGE = p x inv_e >> 16) */

        /* ---- ROTOR: its speed glides to SPEED (WEIGHT), down to nothing in a POWER CUT */
        int32_t rt = cut_on ? 0 : rot_speed_mhz + (int32_t)(((int64_t)rot_speed_mhz * l_rot) >> 16);
        rot_mhz_s += (int32_t)(((int64_t)(rt * 256 - rot_mhz_s) * (65536 - rot_weight_q16)) >> 16);
        rot_hz_pub = rot_mhz_s >> 8;
        uint32_t rot_inc = (uint32_t)(rot_mhz_s > 0 ? rot_mhz_s >> 8 : 0) * 97392u / 1000u;
        int32_t rmix = rot_mix_q15, rdep = rot_depth_q15;
        int32_t lvl = level_q15;

        int32_t lpk = 0, shut_last = Q15;
        for (uint32_t s = 0; s < n; s++) {
            /* the motors */
            int32_t x = 0;
            for (uint32_t i = 0; i < NVOI; i++) {
                voice_t *v = &vo[i];
                v->rev += vb[i].inc;
                if (!vb[i].live) continue;
                int32_t y = mul15(ring_read(&vb[i], 0, v->rev), vb[i].g[0]);
                if (vb[i].two) y += mul15(ring_read(&vb[i], 1, v->rev), vb[i].g[1]);
                x += mul15(y, vb[i].amp0 + vb[i].amp_step * (int32_t)s);
            }
            /* LAMP */
            {
                int32_t ax = x < 0 ? -x : x;
                /* (the light, Q8: up in ~3 ms, down by GLOW: lamp_glow_k = 2^24 / its time in frames) */
                if (ax << 8 > lamp_env) lamp_env += ((ax << 8) - lamp_env) >> 7;
                else lamp_env -= (int32_t)(((int64_t)lamp_env * lamp_glow_k) >> 24);
                if (ax > lpk) lpk = ax;
                if (lamp_f) {
                    /* (Chamberlin: lp += f bp; hp = x - lp - q bp; bp += f hp; states x 16) */
                    lamp_lp += (int32_t)(((int64_t)lamp_f * lamp_bp) >> 16);
                    int32_t hp = (mul15(x, lamp_in) << 4) - lamp_lp - (int32_t)(((int64_t)lamp_q * lamp_bp) >> 15);
                    lamp_bp += (int32_t)(((int64_t)lamp_f * hp) >> 16);
                    lamp_bp = clampi(lamp_bp, -(1 << 23), 1 << 23);
                    lamp_lp = clampi(lamp_lp, -(1 << 23), 1 << 23);
                    x = lamp_lp >> 4;
                }
            }
            /* SHUTTER: where in its step it is, then open (SLOT of the step) or shut, with soft EDGEs */
            if (smix) {
                sh_ph += sh_inc;
                uint32_t q = sh_ph >> 16;       /* (0 .. 65535 a pair; free: a step) */
                int32_t p;                      /* where in the step (Q16) */
                if (!synced) p = (int32_t)q;
                else if ((int32_t)q < sw) p = (int32_t)(((uint64_t)q * inv_a) >> 16);
                else p = (int32_t)(((uint64_t)(q - (uint32_t)sw) * inv_b) >> 16);
                int32_t g = 0;                  /* open 1 .. shut 0, with ramps EDGE wide at both ends of the slot */
                if (p < slot) {
                    g = Q15;
                    if (edge) {
                        int32_t up = (int32_t)(((uint64_t)(uint32_t)p * inv_e) >> 16);
                        int32_t dn = (int32_t)(((uint64_t)(uint32_t)(slot - p) * inv_e) >> 16);
                        g = clampi(up < dn ? up : dn, 0, Q15);
                    }
                }
                int32_t gain = Q15 - mul15(Q15 - g, smix);
                x = mul15(x, gain);
                shut_last = g;
            }
            /* ROTOR: a horn going round: two readings of a short line (left and right a quarter turn apart), their
             * delay swinging (the pitch: Doppler) and their level too */
            int32_t ol = x, or_ = x;
            if (rmix) {
                rot_buf[rot_w & (ROT_N - 1u)] = (int16_t)clampi(x, -32767, 32767);
                rot_ph += rot_inc;
                int32_t sl = sinq(rot_ph), sr2 = sinq(rot_ph + 0x40000000u);
                int32_t yo[2];
                for (uint32_t c = 0; c < 2u; c++) {
                    int32_t sn = c ? sr2 : sl;
                    int32_t d = 140 * 256 + (int32_t)(((int64_t)sn * rdep * 60) >> 22);   /* 3.2 ms +- 1.1 ms (Q8) */
                    uint32_t rp = (rot_w << 8) - (uint32_t)d, i0 = (rp >> 8) & (ROT_N - 1u), fr = rp & 255u;
                    int32_t a0 = rot_buf[i0], a1 = rot_buf[(i0 + 1u) & (ROT_N - 1u)];
                    int32_t y = a0 + (((a1 - a0) * (int32_t)fr) >> 8);
                    int32_t am = Q15 - mul15(mul15(Q15 - sinq((c ? rot_ph + 0x40000000u : rot_ph) + 0x40000000u), rdep), 9000);
                    yo[c] = mul15(y, am);
                }
                rot_w++;
                ol = x + mul15(yo[0] - x, rmix);
                or_ = x + mul15(yo[1] - x, rmix);
            }

            int32_t o[2] = {ol, or_}, pk = 0;
            for (uint32_t c = 0; c < 2u; c++) {
                o[c] = mul15(o[c], lvl);
                out_dc[c] += o[c] - (out_dc[c] >> 9);
                o[c] -= out_dc[c] >> 9;
                int32_t a = o[c] < 0 ? -o[c] : o[c];
                if (a > pk) pk = a;
            }
            /* the limiter: its gain moves smoothly (a fraction of a ms down, 200 ms back up), so below LIM_T the sound
             * passes untouched, and above it is turned down, not bent */
            if (pk > lim_env) lim_env += (pk - lim_env) >> 3; else lim_env -= lim_env >> 13;
            int32_t lg = lim_env > LIM_T ? (int32_t)((uint32_t)LIM_T * 32768u / (uint32_t)lim_env) : Q15;
            for (uint32_t c = 0; c < 2u; c++) {
                int32_t v = mul15(o[c], lg);
                out[2u * (b + s) + c] += clampi(v, -LIM_CEIL, LIM_CEIL);
            }
        }
        /* the lamp's light: the level it saw, as a share of a full motor's (Q15) */
        (void)lpk;
        shut_pub = shut_last;
        shut_ph_pub = sh_ph;
        rot_ph_pub = rot_ph;
        static uint32_t win;
        win += n;
        if (win >= 2048u) {
            win = 0;
            out_lev_pub = lim_env;
            lim_pub = lim_env > LIM_T ? (int32_t)((uint32_t)LIM_T * 32768u / (uint32_t)lim_env) : Q15;
        }
    }
}
