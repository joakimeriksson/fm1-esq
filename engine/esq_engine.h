/* SPDX-License-Identifier: GPL-3.0-only */
/* The Ensoniq ESQ-1 (1986) as an engine: eight voices, each three DOC oscillators reading the wave ROM, one
 * four-pole lowpass, a final amplifier with pan, four envelopes, three LFOs and the ESQ-1's modulation routing.
 * Integer C, no dependencies, no division of 64-bit values: for the FM-1 (see esq_engine.c for how it works).
 *
 * The engine runs at the DOC's own rate (8 MHz / 8 / 26 = 38461.5 Hz) and resamples its mix to 44100 Hz.
 * Everything that plays is touched by esq_render() only: the note and controller calls queue an event, so they
 * may come from another context (the FM-1's main loop, while esq_render() runs in the audio interrupt). */
#ifndef ESQ_ENGINE_H
#define ESQ_ENGINE_H
#include <stdint.h>

#define ESQ_VOICES 8
#define ESQ_RAW_MAX 151                         /* raw wave tables: the ESQ-1's 82 and the SQ-80's 69 */
#define ESQ_PCB 102                             /* a program as the ESQ-1 keeps and sends it */
#define ESQ_PARTS 8                             /* the ESQ-1's eight tracks: a program each, the voices shared */
#define ESQ_SLOTS (4 + ESQ_PARTS - 1)           /* part 0's program, its layer, its split, the split's layer; */
enum { ESQ_SLOT_MAIN, ESQ_SLOT_LAYER, ESQ_SLOT_SPLIT, ESQ_SLOT_SPLIT_LAYER };   /* then parts 1..7, a program each */
#define ESQ_SLOT_PART(n) ((n) ? 3u + (n) : 0u)  /* (part 0 is the keyboard's: only it splits and layers) */

/* modulation sources, as the ESQ-1 numbers them */
enum { ESQ_SRC_LFO1, ESQ_SRC_LFO2, ESQ_SRC_LFO3, ESQ_SRC_ENV1, ESQ_SRC_ENV2, ESQ_SRC_ENV3, ESQ_SRC_ENV4,
       ESQ_SRC_VEL, ESQ_SRC_VEL2, ESQ_SRC_KBD, ESQ_SRC_KBD2, ESQ_SRC_WHEEL, ESQ_SRC_PEDAL, ESQ_SRC_XCTRL,
       ESQ_SRC_PRESS, ESQ_SRC_OFF, ESQ_N_SRC };
enum { ESQ_LFO_TRI, ESQ_LFO_SAW, ESQ_LFO_SQR, ESQ_LFO_NOISE };

/* a program, unpacked: every field one byte, so a page of an editor can point at them by offset */
typedef struct {
    int8_t l[3];                                /* LEVEL 1..3, -63..63 */
    uint8_t t[4];                               /* TIME 1..4, 0..63 */
    uint8_t lv;                                 /* velocity -> levels, 0..63 */
    uint8_t lx;                                 /* 1: LV's exponential curve (the SQ-80's 00X..63X) */
    uint8_t t1v, tk;                            /* velocity -> TIME 1, keyboard -> TIME 2 and 3 */
    uint8_t r2;                                 /* 1: the second release (the SQ-80's 00R..63R) */
} esq_env_t;
typedef struct {
    uint8_t freq, wave, l1, l2, delay, mod;     /* 0..63, ESQ_LFO_*, 0..63, 0..63, 0..63, a source */
    uint8_t reset, human;
} esq_lfo_t;
typedef struct {
    uint8_t semi;                               /* octave and semitone: 36 is the key's own pitch (OCT -3 = 0) */
    uint8_t fine;                               /* 0..31, a 32nd of a semitone each */
    uint8_t wave;                               /* 0..31 */
    uint8_t fm_src[2];
    int8_t fm_amt[2];                           /* -63..63 */
    uint8_t level, on;                          /* the DCA: 0..63, its output switch */
    uint8_t am_src[2];
    int8_t am_amt[2];
} esq_osc_t;
typedef struct {
    char name[8];                               /* six characters and a 0 */
    esq_env_t env[4];
    esq_lfo_t lfo[3];
    esq_osc_t osc[3];
    uint8_t dca4;                               /* ENV 4's depth on the final amplifier, 0..63 */
    uint8_t fc, q;                              /* 0..127, 0..31 */
    uint8_t fc_src[2];
    int8_t fc_amt[2];
    uint8_t kbd;                                /* keyboard -> cutoff, 0..63 */
    uint8_t glide;                              /* 0..63 */
    uint8_t am, sync, mono, vc, env_rst, wave_rst, cyc;
    uint8_t pan, pan_src;                       /* 0..15 */
    int8_t pan_amt;
    uint8_t split_on, split_dir, split_point, split_prog;   /* split_dir 1: the split program plays the upper keys */
    uint8_t layer_on, layer_prog, sl_on, sl_prog;
} esq_prog_t;

void esq_unpack(const uint8_t *pcb, esq_prog_t *p);
void esq_pack(const esq_prog_t *p, uint8_t *pcb);

/* ---- the engine's state (its fields are esq_engine.c's) */
typedef struct { int32_t lvl, d, tgt; uint16_t left; uint8_t stage; } esq_envgen_t;
typedef struct { uint32_t ph, inc; int32_t lvl; int32_t rnd, out; } esq_lfogen_t;
typedef struct {
    uint8_t active, gate, held, slot, part, key, vel, mono, press;
    uint32_t age;
    int32_t pitch, pitch_tgt;                   /* the key's pitch as it glides, semitones Q16 */
    int32_t lev[4][3];                          /* the envelopes' levels for this note's velocity, Q16 */
    esq_envgen_t env[4];
    esq_lfogen_t lfo[3];
    int32_t src[ESQ_N_SRC];                     /* the sources' values now, -63..63 in Q8 */
    /* what the frame loop reads: set at each control tick */
    uint32_t ph[3], inc[3];
    const int8_t *wav[3];
    uint8_t shift[3], vol[3], am, sync, fresh, once;
    uint32_t lim[3];                            /* where a table that plays once ends (0: it goes round) */
    int32_t s[4];                               /* the filter's four integrators */
    int32_t a[4], kq, kgain, inv;               /* its coefficients for this tick */
    uint32_t g;
    int32_t ampl, ampr, dl, dr;                 /* the amplifier with its pan: gains now and their step a frame */
    int32_t cv_amp, cv_pan;                     /* their control voltages behind their RCs, DAC steps in Q8 */
    int32_t hp;                                 /* the coupling capacitor between the filter and the amplifier */
} esq_voice_t;

typedef struct {
    const int8_t *tab[ESQ_RAW_MAX];             /* the raw wave tables (0: not there, silent) */
    uint16_t tab_end[ESQ_RAW_MAX];              /* where each stops when it plays once (0xFFFF: it goes round) */
    int8_t none;                                /* what a table that is not there reads */
    uint8_t waves;                              /* esq_wave_count() */
    const int16_t *fir;
    esq_prog_t prog[ESQ_SLOTS];
    esq_prog_t pend[ESQ_SLOTS];                 /* a program on its way in (esq_set_prog) */
    volatile uint32_t pend_seq[ESQ_SLOTS], pend_done[ESQ_SLOTS];
    esq_voice_t voice[ESQ_VOICES];
    uint32_t ages, rng;
    uint8_t mono_keys[ESQ_SLOTS][8], mono_n[ESQ_SLOTS];
    uint8_t ctl[ESQ_PARTS][4];                  /* a part's wheel, pedal, xctrl, channel pressure: 0..127 */
    uint8_t sustain[ESQ_PARTS], vol[ESQ_PARTS]; /* its pedal; its level in the mix, 0..128 */
    uint8_t bend_range;
    uint8_t direct;                             /* 1: the calls act at once (esq_direct) */
    int32_t bend[ESQ_PARTS], tune;              /* -8192..8191; the master tune in 1/256 semitone */
    volatile uint32_t ev[64], ev_w;             /* events: the callers write, esq_render() reads */
    uint32_t ev_r;
    uint32_t tick_left;                         /* native frames until the next control tick */
    uint32_t frac;                              /* the resampler's place between two native frames, Q32 */
    int16_t nat[2 * (16 + 260)];                /* native frames: 16 of history, then this block's */
    int32_t mix[2 * 32];
    int32_t out_lp[4];                          /* the output stage's two lowpasses, left and right */
} esq_t;

/* rom: esq_rom_bytes() signed bytes, fir: the resampler's table; 0 for the engine's own in the flash
 * (esq_waves.h's ESQ_WAVE_ROM, esq_tables.h's ESQ_FIR). The FM-1 reads flash through a small cache: give it
 * copies in RAM (esq_rom_bank() for one 64 KiB ROM at a time, when not all of them fit). */
void esq_init(esq_t *e, const int8_t *rom, const int16_t *fir);
void esq_set_prog(esq_t *e, uint32_t slot, const esq_prog_t *p);
/* part: 0..7. Part 0 plays slots 0..3 by its program's split and layer, part n slot ESQ_SLOT_PART(n). */
void esq_note_on(esq_t *e, uint32_t part, uint32_t key, uint32_t vel);
void esq_note_off(esq_t *e, uint32_t part, uint32_t key);
void esq_all_off(esq_t *e);                     /* every part */
void esq_bend(esq_t *e, uint32_t part, int32_t v);     /* -8192..8191 */
void esq_ctrl(esq_t *e, uint32_t part, uint32_t which, uint32_t v);   /* ESQ_CTL_*, 0..127 */
void esq_pressure(esq_t *e, uint32_t part, int32_t key, uint32_t v);  /* key < 0: channel pressure */
enum { ESQ_CTL_WHEEL, ESQ_CTL_PEDAL, ESQ_CTL_XCTRL, ESQ_CTL_SUSTAIN,
       ESQ_CTL_VOLUME,                          /* the part's level in the mix (a track's MIX, MIDI's CC 7) */
       ESQ_CTL_NOTES_OFF,                       /* the part's notes off, its pedal up */
       ESQ_CTL_BEND_RANGE, ESQ_CTL_TUNE };      /* these two for every part */
/* From the context esq_render() runs in (a sequencer inside the audio interrupt, between two calls of it), the
 * note, controller and program calls must not go through the queue the other context writes: esq_direct(e, 1),
 * the calls (they act at once), esq_direct(e, 0). */
void esq_direct(esq_t *e, uint32_t on);
void esq_silence(esq_t *e);                     /* every voice ends at once, what was asked and not yet done is
                                                 * forgotten: for a host about to change the tables. Not while
                                                 * esq_render() may run. */
void esq_render(esq_t *e, int32_t *out, uint32_t n);   /* adds n stereo frames (L R, Q15) at 44100 Hz */
uint32_t esq_sounding(const esq_t *e);          /* voices that still play */

/* the engine's tables, for a host that copies them to RAM or names the waves */
#define ESQ_WAVES_MAX 75                        /* the SQ-80's count */
uint32_t esq_wave_count(const esq_t *e);        /* 32: the ESQ-1's waves; 75 while one of the SQ-80's has a table */
const int8_t *esq_wave_rom(void);               /* esq_rom_bytes() bytes */
uint32_t esq_rom_bytes(void);                   /* 65536, or 262144 with the SQ-80's ROMs */
void esq_rom_bank(esq_t *e, uint32_t n, const int8_t *p);   /* ROM n (from 0) is at p from now on (0: nowhere) */
/* The SQ-80's waves without its ROMs in the build: the tables are known (where each is in the ROMs, its length,
 * its tuning), and a host gives the engine the ones it has, wherever it keeps them. Table n's bytes (signed,
 * a ROM's zero byte as 0) are at p from now on, or nowhere (0: it is silent). end: where it stops when it plays
 * once (the place of the ROM's first zero byte in it), ESQ_END_OWN when it has none: the table's own way.
 * Not while esq_render() may run. */
#define ESQ_END_OWN 0xFFFFFFFFu
void esq_table(esq_t *e, uint32_t n, const int8_t *p, uint32_t end);
uint32_t esq_raw_count(void);
void esq_raw_info(uint32_t n, uint32_t *page, uint32_t *bytes);   /* page: 256 bytes each, ROM b's first is b * 256 */
const int16_t *esq_fir_table(uint32_t *n);      /* n values */
const char *esq_wave_name(uint32_t w);
uint32_t esq_rom_is_real(void);                 /* 1: built with the ESQ-1's wave ROMs, 0: the stand-in */

#endif
