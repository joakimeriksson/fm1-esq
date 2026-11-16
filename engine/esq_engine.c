/* SPDX-License-Identifier: GPL-3.0-only */
/* The ESQ-1's voice and how this file plays it.
 *
 * The DOC (Ensoniq 5503, Bob Yannes's chip after the SID): 24 oscillators here, three a voice, each a phase
 * accumulator stepped by a 16-bit frequency register and read into an 8-bit wave table without interpolation,
 * then multiplied by an 8-bit volume. All of that is kept: the register is rounded to 16 bits (low notes
 * move in steps of a few cents), the table is read at the top bits of the phase, the volume has 256 steps and
 * changes once a control tick. Hard sync restarts oscillator 2 when oscillator 1 ends its table; AM puts
 * oscillator 1's sample in place of oscillator 2's volume, and oscillator 1 itself is then silent (as MAME's
 * es5503.cpp has the chip).
 *
 * After the DOC each voice has a CEM3379: a four-pole lowpass with resonance, then an amplifier with pan,
 * all three driven by 8-bit DACs. The filter here is the linear model MAME's esq1.cpp states,
 *     out = in (1 + r) / ((1 + s / G)^4 + r),
 * solved without a delay in its loop (four one-pole stages, the feedback computed ahead), with the cutoff
 * and the amplifier's curve from the same source (esq_tables.h). The cutoff and the gains are not held to the
 * DACs' 256 steps: the ESQ-1 smooths them with the hold capacitors, here they are interpolated.
 *
 * The 6809's part (envelopes, LFOs, the routing of the fifteen sources) runs once a control tick of 32 native
 * frames (1202 Hz). The envelope times are the manual's chart; the pitch, level, cutoff and pan depths, the
 * LFO rates and the glide are estimates (README.md says which). */
#include "esq_engine.h"
#include "esq_tables.h"
/* the waves: the ESQ-1's own ROMs if tools/gen_waves.py found them in rom/ (their header is in build/, which
 * is not kept), else the computed stand-in. ESQ_STAND_IN forces the stand-in. */
#if !defined(ESQ_STAND_IN) && defined(__has_include) && __has_include("../build/rom/esq_waves.h")
#include "../build/rom/esq_waves.h"
#else
#include "esq_waves.h"
#endif

#define Q16(x) ((int32_t)(x) * 65536)
/* resonance: the feedback k is 4 at self-oscillation, which the CEM3379 reaches at 2.8 V on its pin (typical),
 * and the pin has the DAC's 0..5 V direct. The ESQ-1 does not self-oscillate, so its OS stops short: taken here
 * as RES * 4 DAC steps (2.42 V at RES 31, k = 3.46), an estimate. */
#define RES_Q12 457
/* the filter's overdrive: the data sheet has 1 % THD at the nominal input and an output swing 1.85 times the
 * nominal one. A cubic, y = x - x^3 / (3 L^2) held at 2 L / 3 past L, has both with L = 2.89 times the nominal
 * peak; the nominal peak is taken as one oscillator at full level (the manual: one alone can be at full volume,
 * three wide open clip). In the frame loop's units (the oscillators' sum times 8). */
#define SAT_L 739932
#define SAT_INV 1451                            /* 2^30 / SAT_L */

enum { EV_ON = 1, EV_OFF, EV_ALL_OFF, EV_BEND, EV_CTRL, EV_PRESS };
#define PART_OF(slot) ((slot) < 4u ? 0u : (slot) - 3u)   /* the part a program slot plays for */
enum { ST_DONE, ST_1, ST_2, ST_3, ST_SUSTAIN, ST_RELEASE, ST_RELEASE2 };

/* ESQ_HOT: the two loops over the frames. On the FM-1 code runs from the flash through a small cache; a build
 * that has RAM for code names its section in ESQ_HOT_SECTION (fm1-dock: ".ram_text.esq") and they run from
 * there. RAM and flash are farther apart than a call reaches: the flash calls them through ESQ_FAR, and they
 * call nothing (their helpers are ESQ_INLINE). */
#ifdef ESQ_HOT_SECTION
#define ESQ_HOT __attribute__((section(ESQ_HOT_SECTION), noinline))
static inline void *esq_far_pointer(void *p) { void *volatile q = p; return q; }
#define ESQ_FAR(fn) ((__typeof__(&fn))esq_far_pointer((void *)&fn))
#else
#define ESQ_HOT
#define ESQ_FAR(fn) (&(fn))
#endif
#define ESQ_INLINE static inline __attribute__((always_inline))

ESQ_INLINE int32_t mul28(int32_t a, int32_t b) { return (int32_t)(((int64_t)a * b) >> 28); }
ESQ_INLINE int32_t clampi(int32_t x, int32_t lo, int32_t hi) { return x < lo ? lo : x > hi ? hi : x; }
static uint32_t rnd(esq_t *e) { e->rng = e->rng * 1664525u + 1013904223u; return e->rng; }

/* ---- the program as 102 bytes (the manual's "Program Control Block") */
static int32_t s7(uint32_t b) { return (int32_t)((b & 0x7Fu) ^ 0x40u) - 0x40; }   /* seven bits, signed */
static int32_t s8h(uint32_t b) { return (int32_t)(int8_t)b >> 1; }                 /* -126..126 in steps of 2 */

void esq_unpack(const uint8_t *b, esq_prog_t *p)
{
    uint32_t i, k;
    const uint8_t *m = b + 88;
    for (i = 0; i < 6; i++) p->name[i] = (char)(b[i] >= 32 && b[i] < 127 ? b[i] : ' ');
    p->name[6] = p->name[7] = 0;
    for (i = 0; i < 4; i++) {
        const uint8_t *q = b + 6 + 10 * i;
        esq_env_t *e = &p->env[i];
        for (k = 0; k < 3; k++) e->l[k] = (int8_t)s8h(q[k]);
        for (k = 0; k < 4; k++) e->t[k] = q[3 + k] & 63u;
        e->r2 = q[6] >> 7;
        e->lv = q[7] >> 2;
        e->lx = q[7] & 1u;
        e->t1v = q[8] & 63u;
        e->tk = q[9] & 63u;
    }
    for (i = 0; i < 3; i++) {
        const uint8_t *q = b + 46 + 4 * i;
        esq_lfo_t *l = &p->lfo[i];
        l->wave = q[0] >> 6;
        l->freq = q[0] & 63u;
        l->mod = (uint8_t)((q[1] >> 6) << 2 | (q[2] >> 6));   /* (the high half is in L1's byte: a real dump says so) */
        l->l1 = q[1] & 63u;
        l->l2 = q[2] & 63u;
        l->reset = q[3] >> 7;
        l->human = (q[3] >> 6) & 1u;
        l->delay = q[3] & 63u;
    }
    for (i = 0; i < 3; i++) {
        const uint8_t *q = b + 58 + 10 * i;
        esq_osc_t *o = &p->osc[i];
        o->semi = q[0] & 127u;
        o->fine = q[1] >> 3;
        o->fm_src[0] = q[2] & 15u;
        o->fm_src[1] = q[2] >> 4;
        o->fm_amt[0] = (int8_t)s8h(q[3]);
        o->fm_amt[1] = (int8_t)s8h(q[4]);
        o->wave = q[5];
        o->on = q[6] >> 7;
        o->level = (q[6] >> 1) & 63u;
        o->am_src[0] = q[7] & 15u;
        o->am_src[1] = q[7] >> 4;
        o->am_amt[0] = (int8_t)s8h(q[8]);
        o->am_amt[1] = (int8_t)s8h(q[9]);
    }
    p->am = m[0] >> 7;
    p->dca4 = (m[0] >> 1) & 63u;
    p->sync = m[1] >> 7;
    p->fc = m[1] & 127u;
    p->q = m[2] & 31u;
    p->fc_src[0] = m[3] & 15u;
    p->fc_src[1] = m[3] >> 4;
    p->vc = m[4] >> 7;
    p->fc_amt[0] = (int8_t)s7(m[4]);
    p->mono = m[5] >> 7;
    p->fc_amt[1] = (int8_t)s7(m[5]);
    p->env_rst = m[6] >> 7;
    p->kbd = (m[6] >> 1) & 63u;
    p->wave_rst = m[7] >> 7;
    p->glide = m[7] & 63u;
    p->split_dir = m[8] >> 7;
    p->split_point = m[8] & 127u;
    p->layer_on = m[9] >> 7;
    p->layer_prog = m[9] & 127u;
    p->split_on = m[10] >> 7;
    p->split_prog = m[10] & 127u;
    p->sl_on = m[11] >> 7;
    p->sl_prog = m[11] & 127u;
    p->pan = m[12] >> 4;
    p->pan_src = m[12] & 15u;
    p->cyc = m[13] >> 7;
    p->pan_amt = (int8_t)s7(m[13]);
}

void esq_pack(const esq_prog_t *p, uint8_t *b)
{
    uint32_t i, k;
    uint8_t *m = b + 88;
    for (i = 0; i < 6; i++) b[i] = (uint8_t)(p->name[i] ? p->name[i] : ' ');
    for (i = 0; i < 4; i++) {
        uint8_t *q = b + 6 + 10 * i;
        const esq_env_t *e = &p->env[i];
        for (k = 0; k < 3; k++) q[k] = (uint8_t)(e->l[k] * 2);
        for (k = 0; k < 4; k++) q[3 + k] = e->t[k] & 63u;
        q[6] |= (uint8_t)(e->r2 << 7);
        q[7] = (uint8_t)(e->lv << 2 | (e->lx & 1u));
        q[8] = e->t1v & 63u;
        q[9] = e->tk & 63u;
    }
    for (i = 0; i < 3; i++) {
        uint8_t *q = b + 46 + 4 * i;
        const esq_lfo_t *l = &p->lfo[i];
        q[0] = (uint8_t)(l->wave << 6 | (l->freq & 63u));
        q[1] = (uint8_t)((l->mod >> 2 & 3u) << 6 | (l->l1 & 63u));
        q[2] = (uint8_t)((l->mod & 3u) << 6 | (l->l2 & 63u));
        q[3] = (uint8_t)(l->reset << 7 | (l->human & 1u) << 6 | (l->delay & 63u));
    }
    for (i = 0; i < 3; i++) {
        uint8_t *q = b + 58 + 10 * i;
        const esq_osc_t *o = &p->osc[i];
        q[0] = o->semi & 127u;
        q[1] = (uint8_t)(o->fine << 3);
        q[2] = (uint8_t)((o->fm_src[1] & 15u) << 4 | (o->fm_src[0] & 15u));
        q[3] = (uint8_t)(o->fm_amt[0] * 2);
        q[4] = (uint8_t)(o->fm_amt[1] * 2);
        q[5] = o->wave;
        q[6] = (uint8_t)(o->on << 7 | (o->level & 63u) << 1);
        q[7] = (uint8_t)((o->am_src[1] & 15u) << 4 | (o->am_src[0] & 15u));
        q[8] = (uint8_t)(o->am_amt[0] * 2);
        q[9] = (uint8_t)(o->am_amt[1] * 2);
    }
    m[0] = (uint8_t)(p->am << 7 | (p->dca4 & 63u) << 1);
    m[1] = (uint8_t)(p->sync << 7 | (p->fc & 127u));
    m[2] = p->q & 31u;
    m[3] = (uint8_t)((p->fc_src[1] & 15u) << 4 | (p->fc_src[0] & 15u));
    m[4] = (uint8_t)(p->vc << 7 | ((uint8_t)p->fc_amt[0] & 127u));
    m[5] = (uint8_t)(p->mono << 7 | ((uint8_t)p->fc_amt[1] & 127u));
    m[6] = (uint8_t)(p->env_rst << 7 | (p->kbd & 63u) << 1);
    m[7] = (uint8_t)(p->wave_rst << 7 | (p->glide & 63u));
    m[8] = (uint8_t)(p->split_dir << 7 | (p->split_point & 127u));
    m[9] = (uint8_t)(p->layer_on << 7 | (p->layer_prog & 127u));
    m[10] = (uint8_t)(p->split_on << 7 | (p->split_prog & 127u));
    m[11] = (uint8_t)(p->sl_on << 7 | (p->sl_prog & 127u));
    m[12] = (uint8_t)((p->pan & 15u) << 4 | (p->pan_src & 15u));
    m[13] = (uint8_t)(p->cyc << 7 | ((uint8_t)p->pan_amt & 127u));
}

/* ---- pitch: 1/256 semitone from MIDI note 0 -> the DOC's frequency register */
static uint32_t doc_fr(int32_t p)
{
    uint32_t oct, r, i, v, sh;
    p = clampi(p, -60 * 256, 127 * 256 + 255) + 60 * 256;   /* (a sample tuned down: five octaves under MIDI 0) */
    oct = (uint32_t)p / 3072u;
    r = (uint32_t)p - oct * 3072u;
    i = r >> 3;
    v = ESQ_FR[i] + (((ESQ_FR[i + 1u] - ESQ_FR[i]) * (r & 7u)) >> 3);
    sh = 23u - oct;                             /* the table is the octave from MIDI 120, times 256 */
    v = (v + (1u << (sh - 1u))) >> sh;
    return v > 65535u ? 65535u : v ? v : 1u;
}

/* ---- envelopes: straight lines in level, each over its own time */
static void env_seg(esq_envgen_t *g, int32_t tgt, uint32_t ticks, uint32_t stage)
{
    g->tgt = tgt;
    g->left = (uint16_t)(ticks ? ticks : 1u);
    g->d = (tgt - g->lvl) / (int32_t)g->left;
    g->stage = (uint8_t)stage;
}
static uint32_t env_time(int32_t t) { return ESQ_ENV_TICKS[clampi(t, 0, 63)]; }

static void env_start(esq_voice_t *v, const esq_prog_t *p, uint32_t i, uint32_t keep)
{
    const esq_env_t *c = &p->env[i];
    esq_envgen_t *g = &v->env[i];
    int32_t vv = c->lx ? ESQ_VEL2[v->vel] : v->vel >> 1;
    int32_t f = (63 - (int32_t)c->lv) * 63 + (int32_t)c->lv * vv, k;   /* 3969: the levels as set */
    for (k = 0; k < 3; k++)
        v->lev[i][k] = (c->l[k] * f * 4227) >> 8;   /* L * f / 3969, Q16 */
    if (!keep) g->lvl = 0;
    env_seg(g, v->lev[i][0], env_time((int32_t)c->t[0] - ((int32_t)c->t1v * v->vel) / 127), ST_1);
}

static void env_release(esq_voice_t *v, const esq_prog_t *p, uint32_t i)
{
    const esq_env_t *c = &p->env[i];
    esq_envgen_t *g = &v->env[i];
    if (g->stage == ST_DONE || g->stage >= ST_RELEASE) return;
    if (c->r2) env_seg(g, g->lvl / 8, env_time(c->t[3]), ST_RELEASE);   /* down to a low level, then the tail */
    else env_seg(g, 0, env_time(c->t[3]), ST_RELEASE);
}

static void env_tick(esq_voice_t *v, const esq_prog_t *p, uint32_t i)
{
    const esq_env_t *c = &p->env[i];
    esq_envgen_t *g = &v->env[i];
    int32_t tk;
    if (!g->left) return;                       /* done, or holding LEVEL 3 */
    g->lvl += g->d;
    if (--g->left) return;
    g->lvl = g->tgt;
    tk = ((int32_t)c->tk * v->key) >> 8;
    switch (g->stage) {
    case ST_1: env_seg(g, v->lev[i][1], env_time((int32_t)c->t[1] - tk), ST_2); break;
    case ST_2: env_seg(g, v->lev[i][2], env_time((int32_t)c->t[2] - tk), ST_3); break;
    case ST_3:
        g->stage = ST_SUSTAIN;
        if (p->cyc) env_release(v, p, i);       /* the full cycle: no waiting for the key */
        break;
    case ST_RELEASE:
        if (c->r2 && g->lvl) env_seg(g, 0, env_time(40), ST_RELEASE2);
        else g->stage = ST_DONE;
        break;
    default: g->stage = ST_DONE; break;
    }
}

/* ---- LFOs, in Q8: their level is the ramp from L1 to L2 plus a source; at level 63 they swing 15.75 either
 * way, not 63 (an estimate: with the full swing the ESQ-1's own programs, LFO 1 at depth 5 on every pitch,
 * would bend a tone and a half at the wheel's top) */
static void lfo_tick(esq_t *e, esq_voice_t *v, const esq_prog_t *p, uint32_t i)
{
    const esq_lfo_t *c = &p->lfo[i];
    esq_lfogen_t *l = &v->lfo[i];
    uint32_t ph = l->ph, old = ph;
    int32_t w, depth, tgt = Q16(c->l2), step = (int32_t)ESQ_LFO_RAMP[c->delay & 63u];
    if (!c->human) l->inc = ESQ_LFO_INC[c->freq & 63u];
    ph += l->inc;
    if (ph < old) {                             /* a new cycle */
        l->rnd = (int32_t)(rnd(e) >> 16) - 32768;
        l->inc = ESQ_LFO_INC[c->freq & 63u];
        if (c->human) l->inc += (uint32_t)(((int64_t)l->inc * ((int32_t)(rnd(e) >> 16) - 32768)) >> 18);
    }
    l->ph = ph;
    switch (c->wave & 3u) {
    case ESQ_LFO_TRI: {
        int32_t t = (int32_t)((ph + 0x40000000u) >> 16);
        w = (t < 32768 ? t : 65535 - t) * 2 - 32767;
        break;
    }
    case ESQ_LFO_SAW: w = (int32_t)(ph >> 16) - 32768; break;
    case ESQ_LFO_SQR: w = ph < 0x80000000u ? 32767 : 0; break;   /* positive only */
    default: w = l->rnd; break;
    }
    if (l->lvl < tgt) { l->lvl += step; if (l->lvl > tgt) l->lvl = tgt; }
    else if (l->lvl > tgt) { l->lvl -= step; if (l->lvl < tgt) l->lvl = tgt; }
    depth = clampi((l->lvl >> 8) + v->src[c->mod & 15u], 0, 63 << 8);
    l->out = (w * (depth >> 2)) >> 15;          /* a quarter of its level: 63 * 63 >> 8, an 8-bit product's top */
}

/* ---- a voice's control tick: sources, pitch, levels, cutoff, gain */
static inline int32_t lvl_mod(int32_t src, int32_t amt) { return (src * amt * 65) >> 12; }   /* src * amt / 63 */

static void voice_tick(esq_t *e, esq_voice_t *v)
{
    const esq_prog_t *p = &e->prog[v->slot];
    const uint8_t *ctl = e->ctl[v->part];
    int32_t *src = v->src, base, x, dac, a, pan, tl, tr;
    uint32_t i, g;
    for (i = 0; i < 4; i++) { env_tick(v, p, i); src[ESQ_SRC_ENV1 + i] = v->env[i].lvl >> 8; }
    if (v->ampl == 0 && v->ampr == 0
        && (v->env[3].stage == ST_DONE || (v->env[3].stage == ST_SUSTAIN && v->env[3].lvl <= 0))) {
        v->active = 0;                          /* ENV 4 is over and the amplifier is shut: the voice is free */
        return;
    }
    src[ESQ_SRC_VEL] = (v->vel >> 1) << 8;
    src[ESQ_SRC_VEL2] = ESQ_VEL2[v->vel] << 8;
    src[ESQ_SRC_KBD] = (v->key >> 1) << 8;
    src[ESQ_SRC_KBD2] = clampi(((int32_t)v->key - 64) * 2, -63, 63) * 256;
    src[ESQ_SRC_WHEEL] = (ctl[0] >> 1) << 8;
    src[ESQ_SRC_PEDAL] = (ctl[1] >> 1) << 8;
    src[ESQ_SRC_XCTRL] = (ctl[2] >> 1) << 8;
    src[ESQ_SRC_PRESS] = ((v->press > ctl[3] ? v->press : ctl[3]) >> 1) << 8;
    src[ESQ_SRC_OFF] = 0;
    for (i = 0; i < 3; i++) lfo_tick(e, v, p, i);
    for (i = 0; i < 3; i++) src[ESQ_SRC_LFO1 + i] = v->lfo[i].out;

    if (v->pitch != v->pitch_tgt) {             /* glide: a fixed rate in semitones */
        int32_t st = (int32_t)ESQ_GLIDE[p->glide & 63u];
        if (!st) v->pitch = v->pitch_tgt;
        else if (v->pitch < v->pitch_tgt) { v->pitch += st; if (v->pitch > v->pitch_tgt) v->pitch = v->pitch_tgt; }
        else { v->pitch -= st; if (v->pitch < v->pitch_tgt) v->pitch = v->pitch_tgt; }
    }
    base = (v->pitch >> 8) + e->tune + ((e->bend[v->part] * (int32_t)e->bend_range * 256) >> 13);
    for (i = 0; i < 3; i++) {
        const esq_osc_t *o = &p->osc[i];
        const esq_raw_t *r;
        int32_t tr_ = (int32_t)o->semi - 36, zk = clampi((int32_t)v->key + tr_, 0, 127);
        uint32_t rn = ESQ_ZONE[o->wave < ESQ_N_WAVES ? o->wave : 0][zk >> 3], end = e->tab_end[rn];
        r = &ESQ_RAW[rn];
        x = ((int32_t)o->level << 8) + lvl_mod(src[o->am_src[0] & 15u], o->am_amt[0])
          + lvl_mod(src[o->am_src[1] & 15u], o->am_amt[1]);
        if (!e->tab[rn]) {                      /* a table that is not there (esq_table): one silent byte */
            v->wav[i] = &e->none;
            v->shift[i] = 24;
            v->inc[i] = v->ph[i] = v->lim[i] = 0;
            v->vol[i] = 0;
            continue;
        }
        v->wav[i] = e->tab[rn];
        v->shift[i] = (uint8_t)(32u - r->bits);
        v->inc[i] = doc_fr(base + tr_ * 256 + (int32_t)o->fine * 8 + r->semi * 256 + r->fine
          + ((src[o->fm_src[0] & 15u] * o->fm_amt[0] + src[o->fm_src[1] & 15u] * o->fm_amt[1]) >> 7)) << (15u - r->res);
        /* a table that plays once (the SQ-80's attacks and drums): to its first zero byte or its end, from
         * its start at every key; lim is that place as a phase, 0 for a table that goes round */
        v->lim[i] = end == 0xFFFFu ? 0u : end >> r->bits ? 0xFFFFFFFFu : end << (32u - r->bits);
        if (v->lim[i] && v->fresh) v->ph[i] = 0;
        v->vol[i] = o->on && !(v->lim[i] && v->ph[i] >= v->lim[i]) ? (uint8_t)(clampi(x, 0, 63 << 8) >> 6) : 0;
    }
    v->fresh = 0;
    v->once = (v->lim[0] | v->lim[1] | v->lim[2]) != 0u;
    v->am = p->am;
    v->sync = p->sync;

    /* the cutoff: FREQ, the keyboard (63: an octave an octave), two sources; two DAC steps a unit */
    x = ((int32_t)p->fc << 8) + ((int32_t)v->key * p->kbd * 936 >> 8)   /* key * KBD / 63 * 0.9 (21.6 steps an octave), Q8 */
      + lvl_mod(src[p->fc_src[0] & 15u], p->fc_amt[0]) + lvl_mod(src[p->fc_src[1] & 15u], p->fc_amt[1]);
    dac = clampi(x * 2, 0, 255 << 8);
    g = ESQ_FC_G[dac >> 8] + (((ESQ_FC_G[(dac >> 8) + 1] - ESQ_FC_G[dac >> 8]) * (uint32_t)(dac & 255)) >> 8);
    if (g != v->g || v->kq != (int32_t)p->q * RES_Q12) {
        int32_t G = (int32_t)g, G2 = mul28(G, G), G3 = mul28(G2, G), G4 = mul28(G3, G), omg = (1 << 28) - G;
        v->g = g;
        v->kq = (int32_t)p->q * RES_Q12;
        v->a[0] = mul28(omg, G3);
        v->a[1] = mul28(omg, G2);
        v->a[2] = mul28(omg, G);
        v->a[3] = omg;
        v->kgain = 4096 + (v->kq * 3 >> 3);     /* the input's share into the resonance VCA: -6 dB at k = 4, not -14 */
        v->inv = (int32_t)(0x80000000u / (uint32_t)(4096 + (int32_t)(((int64_t)v->kq * G4) >> 28)));   /* Q19 */
    }

    /* the amplifier: ENV 4 by its depth, through the VCA's curve; then the pan */
    x = src[ESQ_SRC_ENV4] > 0 ? (src[ESQ_SRC_ENV4] * (int32_t)p->dca4 * 263) >> 12 : 0;   /* * 255 / 3969 */
    dac = (clampi(x, 0, 255 << 8) * (int32_t)e->vol[v->part]) >> 7;   /* the part's level: a smaller DAC value (an
                                                 * estimate: the ESQ-1 has no other place for a track's MIX) */
    if (v->cv_pan < 0) v->cv_amp = 0;           /* (a voice from rest) */
    v->cv_amp += ((dac - v->cv_amp) * ESQ_VCA_SMOOTH) >> 15;
    if (dac - v->cv_amp < 24 && v->cv_amp - dac < 24) v->cv_amp = dac;
    dac = v->cv_amp;
    a = ESQ_AMP[dac >> 8];
    if ((dac >> 8) < 255) a += ((ESQ_AMP[(dac >> 8) + 1] - a) * (dac & 255)) >> 8;
    pan = p->pan * 16;                          /* 8: 2.5 V, the middle */
    pan = clampi(pan + (lvl_mod(src[p->pan_src & 15u], p->pan_amt) >> 7), 0, 255) << 8;
    if (v->cv_pan < 0) v->cv_pan = pan;         /* (a voice from rest starts where its pan is) */
    v->cv_pan += ((pan - v->cv_pan) * ESQ_PAN_SMOOTH) >> 15;
    pan = v->cv_pan >> 8;
    tr = (a * (int32_t)ESQ_PAN[pan]) >> 15;
    tl = a - tr;
    v->dl = (tl - v->ampl) / (int32_t)ESQ_TICK; /* a ramp over the tick: the hold capacitor's part */
    v->dr = (tr - v->ampr) / (int32_t)ESQ_TICK;
    if (!v->dl) v->ampl = tl;
    if (!v->dr) v->ampr = tr;
}

/* ---- the frame loop: three oscillators, the filter, the amplifier into the mix */
ESQ_HOT static void voice_run(esq_voice_t *v, int32_t *mix, uint32_t n)
{
    uint32_t ph0 = v->ph[0], ph1 = v->ph[1], ph2 = v->ph[2], i;
    const uint32_t i0 = v->inc[0], i1 = v->inc[1], i2 = v->inc[2];
    const uint32_t h0 = v->shift[0], h1 = v->shift[1], h2 = v->shift[2];
    const int8_t *w0 = v->wav[0], *w1 = v->wav[1], *w2 = v->wav[2];
    int32_t v0 = v->vol[0], v1 = v->vol[1], v2 = v->vol[2];
    const uint32_t once = v->once, l0 = v->lim[0], l1 = v->lim[1], l2 = v->lim[2];
    const int32_t G = (int32_t)v->g, kq = v->kq, kgain = v->kgain, inv = v->inv;
    const int32_t a0 = v->a[0], a1 = v->a[1], a2 = v->a[2], a3 = v->a[3];
    const uint32_t am = v->am, sync = v->sync;
    int32_t s0 = v->s[0], s1 = v->s[1], s2 = v->s[2], s3 = v->s[3];
    int32_t al = v->ampl, ar = v->ampr, hp = v->hp;
    const int32_t dl = v->dl, dr = v->dr;
    for (i = 0; i < n; i++) {
        int32_t d0 = w0[ph0 >> h0], d1 = w1[ph1 >> h1], d2 = w2[ph2 >> h2], x, u, t;
        uint32_t o0 = ph0, o1 = ph1, o2 = ph2;
        ph0 += i0;
        ph1 += i1;
        ph2 += i2;
        if (sync && ph0 < o0) ph1 = 0;          /* oscillator 1 ended its table */
        if (once) {                             /* a table that plays once: there it stays, silent */
            if (l0 && (ph0 >= l0 || ph0 < o0)) { ph0 = l0; v0 = 0; }
            if (l1 && (ph1 >= l1 || ph1 < o1)) { ph1 = l1; v1 = 0; }
            if (l2 && (ph2 >= l2 || ph2 < o2)) { ph2 = l2; v2 = 0; }
        }
        x = d2 * v2 + (am ? d1 * (d0 + 128) : d0 * v0 + d1 * v1);
        u = x * 8;
        if (kq) {
            int32_t S = (int32_t)(((int64_t)a0 * s0 + (int64_t)a1 * s1 + (int64_t)a2 * s2 + (int64_t)a3 * s3) >> 28);
            u = (int32_t)(((int64_t)u * kgain - (int64_t)kq * S) >> 12);
            u = (int32_t)(((int64_t)u * inv) >> 19);
        }
        if (u >= SAT_L) u = SAT_L / 3 * 2;                      /* the filter's overdrive (SAT_L) */
        else if (u <= -SAT_L) u = -(SAT_L / 3 * 2);
        else {
            t = (u * SAT_INV) >> 15;                            /* u / L, Q15 */
            u -= (int32_t)(((int64_t)u * (((t * t) >> 15) * 10923)) >> 30);
        }
        t = mul28(u - s0, G); u = t + s0; s0 = u + t;
        t = mul28(u - s1, G); u = t + s1; s1 = u + t;
        t = mul28(u - s2, G); u = t + s2; s2 = u + t;
        t = mul28(u - s3, G); u = t + s3; s3 = u + t;
        hp += (u - hp) >> 10;                                   /* 3.3 uF into the amplifier: a highpass at 6 Hz */
        u -= hp;
        mix[0] += (int32_t)(((int64_t)u * al) >> 19);   /* (the level: esq_tables.h's ESQ_AMP) */
        mix[1] += (int32_t)(((int64_t)u * ar) >> 19);
        mix += 2;
        al += dl;
        ar += dr;
    }
    v->ph[0] = ph0; v->ph[1] = ph1; v->ph[2] = ph2;
    v->s[0] = s0; v->s[1] = s1; v->s[2] = s2; v->s[3] = s3;
    v->ampl = al;
    v->ampr = ar;
    v->hp = hp;
}

/* ---- notes */
static void voice_release(esq_t *e, esq_voice_t *v)
{
    const esq_prog_t *p = &e->prog[v->slot];
    uint32_t i;
    v->gate = 0;
    if (p->cyc) return;                         /* the envelopes run their course by themselves */
    for (i = 0; i < 4; i++) env_release(v, p, i);
}

static esq_voice_t *voice_pick(esq_t *e)
{
    esq_voice_t *best = &e->voice[0];
    uint32_t i, bs = 0xFFFFFFFFu;
    for (i = 0; i < ESQ_VOICES; i++) {
        esq_voice_t *v = &e->voice[i];
        uint32_t s = !v->active ? 0u : !v->gate ? 0x10000000u + (uint32_t)(v->env[3].lvl > 0 ? v->env[3].lvl >> 8 : 0)
                   : 0x40000000u + (v->age & 0x3FFFFFFFu);
        if (s < bs) { bs = s; best = v; }
    }
    return best;
}

static void voice_start(esq_t *e, esq_voice_t *v, uint32_t slot, uint32_t key, uint32_t vel, uint32_t same)
{
    const esq_prog_t *p = &e->prog[slot];
    uint32_t i, was = v->active;
    int32_t from = v->pitch;
    if (!was) {
        v->ampl = v->ampr = 0;
        v->s[0] = v->s[1] = v->s[2] = v->s[3] = v->hp = 0;
        v->cv_pan = -1;
    }
    v->active = 1;
    v->gate = v->held = 1;
    v->slot = (uint8_t)slot;
    v->part = (uint8_t)PART_OF(slot);
    v->key = (uint8_t)key;
    v->vel = (uint8_t)vel;
    v->mono = p->mono;
    v->press = 0;
    v->age = ++e->ages;
    v->fresh = 1;
    v->pitch_tgt = Q16(key);
    v->pitch = p->glide && !p->mono && from ? from : v->pitch_tgt;   /* poly: from this voice's last note */
    for (i = 0; i < 4; i++)                     /* from zero; a restruck note with ENV restart off, and the */
        env_start(v, p, i, was && ((same && !p->env_rst) || i == 3));   /* amplifier of a stolen voice, go on */
    for (i = 0; i < 3; i++) {
        const esq_lfo_t *c = &p->lfo[i];
        esq_lfogen_t *l = &v->lfo[i];
        if (c->reset || !was) l->ph = 0;
        l->inc = ESQ_LFO_INC[c->freq & 63u];
        l->lvl = Q16(c->l1);
        if (!was) l->out = 0;
    }
    if (p->wave_rst || !was) v->ph[0] = v->ph[1] = v->ph[2] = 0;
    v->g = 0;
    voice_tick(e, v);                           /* what the frame loop reads, before the next tick */
}

static void slot_on(esq_t *e, uint32_t slot, uint32_t key, uint32_t vel)
{
    const esq_prog_t *p = &e->prog[slot];
    esq_voice_t *v = 0, *o = 0;
    uint32_t i, n = 0;
    if (p->mono) {
        uint8_t *k = e->mono_keys[slot];
        uint32_t m = e->mono_n[slot], j = 0;
        for (i = 0; i < m; i++) if (k[i] != key) k[j++] = k[i];   /* the key held last is last */
        if (j == 8u) { for (i = 1; i < 8u; i++) k[i - 1u] = k[i]; j = 7; }
        k[j++] = (uint8_t)key;
        e->mono_n[slot] = (uint8_t)j;
        for (i = 0; i < ESQ_VOICES; i++)
            if (e->voice[i].active && e->voice[i].mono && e->voice[i].slot == slot) v = &e->voice[i];
        if (v && v->gate && v->held) {          /* legato: the pitch moves, nothing restarts */
            v->key = (uint8_t)key;
            v->pitch_tgt = Q16(key);
            if (!p->glide) v->pitch = v->pitch_tgt;
            return;
        }
        voice_start(e, v ? v : voice_pick(e), slot, key, vel, v && v->key == key);
        return;
    }
    for (i = 0; i < ESQ_VOICES; i++) {
        esq_voice_t *w = &e->voice[i];
        if (w->active && w->slot == slot && w->key == key && !w->mono) {
            n++;
            if (!o || w->age < o->age) o = w;
        }
    }
    if (o && (p->vc || n >= 2u)) v = o;         /* the same key again: its voice, or the older of its two */
    voice_start(e, v ? v : voice_pick(e), slot, key, vel, v != 0);
}

static void ev_note_on(esq_t *e, uint32_t part, uint32_t key, uint32_t vel)
{
    const esq_prog_t *p = &e->prog[ESQ_SLOT_MAIN];
    if (part) slot_on(e, ESQ_SLOT_PART(part), key, vel);
    else if (p->split_on && ((key >= p->split_point) == (p->split_dir != 0))) {
        slot_on(e, ESQ_SLOT_SPLIT, key, vel);
        if (p->sl_on) slot_on(e, ESQ_SLOT_SPLIT_LAYER, key, vel);
    } else {
        slot_on(e, ESQ_SLOT_MAIN, key, vel);
        if (p->layer_on) slot_on(e, ESQ_SLOT_LAYER, key, vel);
    }
}

static void ev_note_off(esq_t *e, uint32_t part, uint32_t key)
{
    uint32_t i, s;
    for (s = 0; s < ESQ_SLOTS; s++) {           /* mono: back to the key still held, if there is one */
        uint8_t *k = e->mono_keys[s];
        uint32_t m = e->mono_n[s], j = 0;
        if (PART_OF(s) != part) continue;
        for (i = 0; i < m; i++) if (k[i] != key) k[j++] = k[i];
        e->mono_n[s] = (uint8_t)j;
    }
    for (i = 0; i < ESQ_VOICES; i++) {
        esq_voice_t *v = &e->voice[i];
        if (!v->active || v->part != part || v->key != key || !v->held) continue;
        if (v->mono && e->mono_n[v->slot]) {
            v->key = e->mono_keys[v->slot][e->mono_n[v->slot] - 1u];
            v->pitch_tgt = Q16(v->key);
            if (!e->prog[v->slot].glide) v->pitch = v->pitch_tgt;
            continue;
        }
        v->held = 0;
        if (!e->sustain[part]) voice_release(e, v);
    }
}

static void notes_off(esq_t *e, uint32_t part)   /* a part's notes off and its pedal up */
{
    uint32_t i, s;
    for (i = 0; i < ESQ_VOICES; i++)
        if (e->voice[i].active && e->voice[i].part == part) { e->voice[i].held = 0; voice_release(e, &e->voice[i]); }
    for (s = 0; s < ESQ_SLOTS; s++) if (PART_OF(s) == part) e->mono_n[s] = 0;
    e->sustain[part] = 0;
}

static void event(esq_t *e, uint32_t x)      /* one of the queue's, acted on */
{
    uint32_t i, s, a = (x >> 8) & 0xFFu, b = x & 0xFFu, pt = (x >> 16) & (ESQ_PARTS - 1u);
    switch (x >> 24) {
    case EV_ON: ev_note_on(e, pt, a, b); break;
    case EV_OFF: ev_note_off(e, pt, a); break;
    case EV_ALL_OFF: for (s = 0; s < ESQ_PARTS; s++) notes_off(e, s); break;
    case EV_BEND: e->bend[pt] = (int32_t)(x & 0xFFFFu) - 8192; break;
    case EV_CTRL:
        if (a < 3u) e->ctl[pt][a] = (uint8_t)b;
        else if (a == ESQ_CTL_VOLUME) e->vol[pt] = (uint8_t)(b >= 127u ? 128u : b);
        else if (a == ESQ_CTL_NOTES_OFF) notes_off(e, pt);
        else if (a == ESQ_CTL_BEND_RANGE) e->bend_range = (uint8_t)(b > 12u ? 12u : b);
        else if (a == ESQ_CTL_TUNE) e->tune = (int32_t)b * 4 - 256;   /* 64: in tune; a semitone either way */
        else if (a == ESQ_CTL_SUSTAIN) {
            e->sustain[pt] = b >= 64u;
            if (!e->sustain[pt])
                for (i = 0; i < ESQ_VOICES; i++) {
                    esq_voice_t *v = &e->voice[i];
                    if (v->active && v->part == pt && v->gate && !v->held) voice_release(e, v);
                }
        }
        break;
    case EV_PRESS:
        if (a & 0x80u) e->ctl[pt][3] = (uint8_t)b;
        else for (i = 0; i < ESQ_VOICES; i++) {
            esq_voice_t *v = &e->voice[i];
            if (v->active && v->part == pt && v->key == a && v->held) v->press = (uint8_t)b;
        }
        break;
    default: break;
    }
}

static void events(esq_t *e)
{
    uint32_t s;
    for (s = 0; s < ESQ_SLOTS; s++) {           /* a program handed in whole: not while it is being written */
        uint32_t q = e->pend_seq[s];
        if (!(q & 1u) && q != e->pend_done[s]) { e->prog[s] = e->pend[s]; e->pend_done[s] = q; }
    }
    while (e->ev_r != e->ev_w) event(e, e->ev[e->ev_r++ & 63u]);
}

static void post(esq_t *e, uint32_t x)
{
    uint32_t w = e->ev_w;
    if (e->direct) { event(e, x); return; }     /* (the caller is where esq_render() is: at once) */
    if (w - e->ev_r >= 64u) return;             /* full: dropped */
    e->ev[w & 63u] = x;
    e->ev_w = w + 1u;
}
#define EV(kind, part) ((uint32_t)(kind) << 24 | ((part) & (ESQ_PARTS - 1u)) << 16)   /* (a part past 7: its low bits) */
void esq_note_on(esq_t *e, uint32_t part, uint32_t key, uint32_t vel)
{
    if (key > 127u) return;
    if (!vel) { esq_note_off(e, part, key); return; }
    post(e, EV(EV_ON, part) | key << 8 | (vel > 127u ? 127u : vel));
}
void esq_note_off(esq_t *e, uint32_t part, uint32_t key) { if (key <= 127u) post(e, EV(EV_OFF, part) | key << 8); }
void esq_all_off(esq_t *e) { post(e, EV(EV_ALL_OFF, 0u)); }
void esq_bend(esq_t *e, uint32_t part, int32_t v) { post(e, EV(EV_BEND, part) | (uint32_t)(clampi(v, -8192, 8191) + 8192)); }
void esq_ctrl(esq_t *e, uint32_t part, uint32_t which, uint32_t v)
{
    post(e, EV(EV_CTRL, part) | (which & 0xFFu) << 8 | (v & 0xFFu));
}
void esq_pressure(esq_t *e, uint32_t part, int32_t key, uint32_t v)
{
    post(e, EV(EV_PRESS, part) | (key < 0 ? 0x80u : (uint32_t)key & 0x7Fu) << 8 | (v & 0x7Fu));
}

void esq_set_prog(esq_t *e, uint32_t slot, const esq_prog_t *p)
{
    if (slot >= ESQ_SLOTS) return;
    if (e->direct) { e->prog[slot] = *p; return; }
    e->pend_seq[slot]++;                        /* odd: being written */
    e->pend[slot] = *p;
    e->pend_seq[slot]++;
}

void esq_init(esq_t *e, const int8_t *rom, const int16_t *fir)
{
    uint8_t *b = (uint8_t *)e;
    uint32_t i;
    for (i = 0; i < sizeof *e; i++) b[i] = 0;
    for (i = 0; i < ESQ_ROM_BYTES / 65536u; i++) esq_rom_bank(e, i, (rom ? rom : ESQ_WAVE_ROM) + i * 65536u);
    e->fir = fir ? fir : &ESQ_FIR[0][0];
    e->rng = 0x45535131u;
    e->bend_range = 2;
    for (i = 0; i < ESQ_PARTS; i++) e->vol[i] = 128;
}

const int8_t *esq_wave_rom(void) { return ESQ_WAVE_ROM; }
const int16_t *esq_fir_table(uint32_t *n) { if (n) *n = ESQ_FIR_PHASES * ESQ_FIR_TAPS; return &ESQ_FIR[0][0]; }
const char *esq_wave_name(uint32_t w) { return ESQ_WAVE_NAME[w < ESQ_N_WAVES ? w : 0]; }
void esq_direct(esq_t *e, uint32_t on) { e->direct = (uint8_t)(on != 0u); }
void esq_silence(esq_t *e)
{
    uint32_t i;
    for (i = 0; i < ESQ_VOICES; i++) e->voice[i].active = e->voice[i].gate = e->voice[i].held = 0;
    for (i = 0; i < ESQ_SLOTS; i++) e->mono_n[i] = 0;
    e->ev_r = e->ev_w;
}
uint32_t esq_wave_count(const esq_t *e) { return e->waves; }
uint32_t esq_rom_bytes(void) { return ESQ_ROM_BYTES; }
uint32_t esq_raw_count(void) { return ESQ_N_RAW; }

void esq_raw_info(uint32_t n, uint32_t *page, uint32_t *bytes)
{
    *page = n < ESQ_N_RAW ? ESQ_RAW[n].page : 0u;
    *bytes = n < ESQ_N_RAW ? 1u << ESQ_RAW[n].bits : 0u;
}

#define ESQ_RAW_ESQ1 82u                        /* the ESQ-1's raw tables come first */
/* the waves there are to choose from: the ESQ-1's 32 until one of the SQ-80's has a table */
static void waves_count(esq_t *e)
{
    uint32_t i, more = 0;
    for (i = ESQ_RAW_ESQ1; i < ESQ_N_RAW; i++) more |= e->tab[i] != 0;
    e->waves = (uint8_t)(more ? ESQ_N_WAVES : ESQ_N_WAVES < 32 ? ESQ_N_WAVES : 32);
}

void esq_table(esq_t *e, uint32_t n, const int8_t *p, uint32_t end)
{
    if (n >= ESQ_N_RAW) return;
    e->tab[n] = p;
    e->tab_end[n] = (uint16_t)(end == ESQ_END_OWN ? ESQ_RAW[n].end : end);
    waves_count(e);
}

void esq_rom_bank(esq_t *e, uint32_t n, const int8_t *p)
{
    uint32_t i;
    for (i = 0; i < ESQ_N_RAW; i++)
        if (ESQ_RAW[i].page >> 8 == n) {
            e->tab[i] = p ? p + ((uint32_t)(ESQ_RAW[i].page & 255u) << 8) : 0;
            e->tab_end[i] = ESQ_RAW[i].end;
        }
    waves_count(e);
}
uint32_t esq_rom_is_real(void) { return ESQ_WAVES_ROM; }

uint32_t esq_sounding(const esq_t *e)
{
    uint32_t i, n = 0;
    for (i = 0; i < ESQ_VOICES; i++) n += e->voice[i].active;
    return n;
}

/* ---- the mix at the native rate, then 44100 Hz */
static inline int32_t sat16(int32_t x)          /* straight to 3/4 of full scale, 4:1 above, never past it */
{
    if (x > 24576) { x = 24576 + ((x - 24576) >> 2); return x > 32767 ? 32767 : x; }
    if (x < -24576) { x = -24576 + ((x + 24576) >> 2); return x < -32767 ? -32767 : x; }
    return x;
}

static void native(esq_t *e, int16_t *dst, uint32_t need)
{
    uint32_t i, k;
    while (need) {
        if (!e->tick_left) {
            for (i = 0; i < ESQ_VOICES; i++)
                if (e->voice[i].active) voice_tick(e, &e->voice[i]);
            e->tick_left = ESQ_TICK;
        }
        k = need < e->tick_left ? need : e->tick_left;
        for (i = 0; i < 2u * k; i++) e->mix[i] = 0;
        for (i = 0; i < ESQ_VOICES; i++)
            if (e->voice[i].active) ESQ_FAR(voice_run)(&e->voice[i], e->mix, k);
        for (i = 0; i < 2u * k; i++) dst[i] = (int16_t)sat16(e->mix[i]);
        dst += 2u * k;
        need -= k;
        e->tick_left -= k;
    }
}

/* n output frames from the native ones at nat (16 of history first); returns the place between two frames */
ESQ_HOT static uint32_t fir_run(const int16_t *nat, const int16_t *fir, int32_t *out, uint32_t n, uint32_t frac, int32_t *lp)
{
    uint32_t i, k;
    int32_t l0 = lp[0], l1 = lp[1], r0 = lp[2], r1 = lp[3], t;
    for (i = 0; i < n; i++) {
        uint32_t f = frac + ESQ_STEP_Q32;
        const int16_t *h;
        int32_t l = 0, r = 0;
        if (f < frac) nat += 2;                 /* a native frame further */
        frac = f;
        h = fir + (f >> 24) * ESQ_FIR_TAPS;
        for (k = 0; k < ESQ_FIR_TAPS; k++) { l += h[k] * nat[2u * k]; r += h[k] * nat[2u * k + 1u]; }
        l >>= 6;                                /* (eight bits kept under the sample for the lowpasses) */
        r >>= 6;
        t = (int32_t)(((int64_t)(l - l0) * ESQ_OUT_G1) >> 15); l = t + l0; l0 = l + t;   /* the output stage: 20.8 kHz, */
        t = (int32_t)(((int64_t)(l - l1) * ESQ_OUT_G2) >> 15); l = t + l1; l1 = l + t;   /* then 15.4 kHz */
        t = (int32_t)(((int64_t)(r - r0) * ESQ_OUT_G1) >> 15); r = t + r0; r0 = r + t;
        t = (int32_t)(((int64_t)(r - r1) * ESQ_OUT_G2) >> 15); r = t + r1; r1 = r + t;
        out[2u * i] += l >> 8;
        out[2u * i + 1u] += r >> 8;
    }
    lp[0] = l0; lp[1] = l1; lp[2] = r0; lp[3] = r1;
    return frac;
}

void esq_render(esq_t *e, int32_t *out, uint32_t n)
{
    events(e);
    while (n) {
        uint32_t chunk = n > 256u ? 256u : n, i;
        uint32_t need = (uint32_t)(((uint64_t)e->frac + (uint64_t)ESQ_STEP_Q32 * chunk) >> 32);
        int16_t *nat = e->nat;
        native(e, nat + 2 * ESQ_FIR_TAPS, need);
        e->frac = ESQ_FAR(fir_run)(nat, e->fir, out, chunk, e->frac, e->out_lp);
        for (i = 0; i < 2u * ESQ_FIR_TAPS; i++) nat[i] = nat[2u * need + i];   /* the last 16: the next block's history */
        out += 2u * chunk;
        n -= chunk;
    }
}
