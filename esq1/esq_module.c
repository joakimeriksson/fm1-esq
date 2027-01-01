/* SPDX-License-Identifier: GPL-3.0-only */
/* The Ensoniq ESQ-1 as a fm1-dock module (../engine/esq_engine.c). The whole panel and screen are its own
 * (HOME held 1.5 s alone opens fm1-dock's list).
 *
 *   Keys          play, eight voices; velocity and pressure where the FM-1 senses them
 *   OCT- / OCT+   the keys' octave
 *   PRESETS       the program: INT 1-40 (yours, kept in flash), then ROM 1-40 (built in)
 *   HOME          the program page: ten names, as the ESQ-1 shows them; ALGORITHM there moves ten at a time
 *                 (the screen is the ESQ-1's fluorescent display: fourteen segments a character, the
 *                 selected one underlined)
 *   EDIT          OSC 1, 2, 3            SCL   DCA 1, 2, 3, DCA 4        FX    FILTER
 *   ENV           ENV 1, 2, 3, 4         LFO   LFO 1, 2, 3               GLO   MODES, SPLIT/LAYER, MASTER
 *   SEQ           the sequencer's page (the ESQ-1's LOCATE page: the song, its step, the sequence, the bar, the
 *                 tempo; SELECT or ALGORITHM there picks the song or sequence), then the eight tracks: their
 *                 programs, their MIX, their MIDI channels. Track 1 is the program in hand (with its split and
 *                 layer); the others play over MIDI, or from the sequencer
 *   PLAY          starts and stops the sequencer. It starts with the module's own demo (esq_demo.h: Joplin's
 *                 "The Entertainer" on the built-in programs). A file of the ESQ-1's or SQ-80's sequencer memory
 *                 (its 64 KiB and the 512 bytes kept with them, tools/sq80_disk.py's .sng), sent as the programs
 *                 are, takes its place: its songs play the programs in INT, or, sent as a .sqpack (the same with
 *                 its bank of forty programs after it), the pack's own. A file is kept in RAM: gone with the power
 *                 a page has up to ten parameters, as the ESQ-1's display with its ten buttons: SELECT moves the
 *                 cursor, KNOB1..4 turn the four parameters of the cursor's group (marked 1-4), ALGORITHM turns
 *                 the one under the cursor (the ESQ-1's data entry slider)
 *   SAVE          the program in hand into INT, at its number
 *   REC           COMPARE: the program as stored, and back to the edited one
 *   ARP           all notes off
 *
 * MIDI: notes with velocity, the pitch wheel, CC 1 the mod wheel, CC 4 the pedal, CC 7 the level, CC 64 sustain,
 * the external controller (MASTER's XCTRL, CC 2 as set), channel and key pressure, program change 0-79, CC 123.
 * MASTER's MIDI is OMNI (every channel plays track 1) or MULTI, the ESQ-1's mode of that name: a track hears its
 * own channel, its wheel, pedals and program changes with it; the eight voices go to the notes that come.
 * A file from the computer (tools/dock.py send, the dock's page): ESQ-1 SysEx. One program replaces the one in
 * hand; an All Program Dump replaces INT 1-40.
 *
 * The settings record keeps the program in hand as edited; the module's bank keeps INT. */
#include "hb_module.h"
#include "esq_engine.h"
#include "esq_patches.h"
#include "esq_demo.h"

#define N_INT 40u
#define N_PROG (N_INT + ESQ_N_FACTORY)
#define SET_MAGIC 0x32515345u                   /* "ESQ2" (the tracks came in) */
#define BANK_MAGIC 0x4B425145u                  /* "EQBK" */
#define C_ACC HB_RGB(60, 220, 190)              /* the ESQ-1's fluorescent blue-green */
#define C_DIMACC HB_RGB(20, 80, 70)
#define C_WHITE 0xFFFFu
#define C_GREY HB_RGB(120, 120, 120)
#define C_DIM HB_RGB(44, 44, 50)
#define C_RED HB_RGB(255, 90, 60)
#define C_BLACK 0u

static const hb_host_t *H;
static esq_t E;
/* One piece of RAM for the waves and the sequencer: the waves from its start, the sequencer's memory at its end.
 * The build's own waves are the ESQ-1's ROM (with the SQ-80's ROMs in the build its first and last: the other
 * two, attacks and drums, are read once from end to end, and the flash's cache serves them). A pack from the
 * computer (data(), "ESQP") brings the tables a song plays, of any of the four ROMs, and the song. */
#define POOL (220u * 1024u)
static uint8_t pool[POOL];
static uint32_t wav_len;                        /* the waves' bytes in it */
static int16_t fir_ram[256 * 16];
static struct { uint32_t magic; uint8_t pcb[N_INT][ESQ_PCB]; } bank;
static struct {
    uint32_t magic;
    uint8_t prog, page, oct, edited;
    uint8_t tune, bend, xctrl, vel, multi;      /* MASTER: 64 in tune, the bend's semitones, the CC, the fixed
                                                 * velocity, 1: MULTI (a track hears its channel) */
    struct { uint8_t prog, ch, mix; } trk[ESQ_PARTS];   /* a track's program (not track 1's: that is prog), its
                                                 * MIDI channel from 0, its level 0..63 */
    uint8_t pcb[ESQ_PCB];                       /* the program in hand */
} set;
static esq_prog_t cur;                          /* the same, unpacked */
static uint32_t cursor, compare, dirty, t_dirty, bank_dirty, full, t_note, noted;
static uint32_t drawn_page = ~0u, drawn_cursor = ~0u, drawn_prog = ~0u, drawn_state = ~0u, drawn_seq = ~0u;
static int32_t drawn_val[10];
static char note_msg[28];
static uint8_t rx[5u + 2u * N_INT * ESQ_PCB + 1u];   /* a file on its way in: an All Program Dump at most */
static uint32_t rx_size;

/* ---- pages */
enum { PG_PROG, PG_OSC1, PG_OSC2, PG_OSC3, PG_DCA1, PG_DCA2, PG_DCA3, PG_DCA4, PG_FILT, PG_ENV1, PG_ENV2, PG_ENV3,
       PG_ENV4, PG_LFO1, PG_LFO2, PG_LFO3, PG_MODES, PG_SPLIT, PG_MASTER, PG_SEQ, PG_TPROG, PG_TMIX, PG_TMIDI, N_PAGES };
enum { K_NUM, K_SIGNED, K_SRC, K_WAVE, K_LFOW, K_ONOFF, K_OCT, K_SEMI, K_LV, K_T4, K_SPLIT, K_PROG, K_KEY, K_TUNE,
       K_VEL, K_MIDI, K_TPROG, K_CH };
typedef struct { const char *name; uint8_t off, lo, hi, kind; } prm_t;
#define PO(t, f) ((uint8_t)__builtin_offsetof(t, f))
static const prm_t P_OSC[] = {
    {"OCT", PO(esq_osc_t, semi), 0, 8, K_OCT}, {"SEMI", PO(esq_osc_t, semi), 0, 11, K_SEMI},
    {"FINE", PO(esq_osc_t, fine), 0, 31, K_NUM}, {"WAVE", PO(esq_osc_t, wave), 0, ESQ_WAVES_MAX - 1, K_WAVE},
    {"MOD 1", PO(esq_osc_t, fm_src[0]), 0, 15, K_SRC}, {"DEPTH", PO(esq_osc_t, fm_amt[0]), 0, 126, K_SIGNED},
    {"MOD 2", PO(esq_osc_t, fm_src[1]), 0, 15, K_SRC}, {"DEPTH", PO(esq_osc_t, fm_amt[1]), 0, 126, K_SIGNED},
};
static const prm_t P_DCA[] = {
    {"LEVEL", PO(esq_osc_t, level), 0, 63, K_NUM}, {"OUTPUT", PO(esq_osc_t, on), 0, 1, K_ONOFF},
    {"MOD 1", PO(esq_osc_t, am_src[0]), 0, 15, K_SRC}, {"DEPTH", PO(esq_osc_t, am_amt[0]), 0, 126, K_SIGNED},
    {"MOD 2", PO(esq_osc_t, am_src[1]), 0, 15, K_SRC}, {"DEPTH", PO(esq_osc_t, am_amt[1]), 0, 126, K_SIGNED},
};
static const prm_t P_DCA4[] = {
    {"ENV 4", PO(esq_prog_t, dca4), 0, 63, K_NUM}, {"PAN", PO(esq_prog_t, pan), 0, 15, K_NUM},
    {"PAN MOD", PO(esq_prog_t, pan_src), 0, 15, K_SRC}, {"DEPTH", PO(esq_prog_t, pan_amt), 0, 126, K_SIGNED},
};
static const prm_t P_FILT[] = {
    {"FREQ", PO(esq_prog_t, fc), 0, 127, K_NUM}, {"RES", PO(esq_prog_t, q), 0, 31, K_NUM},
    {"KEYBD", PO(esq_prog_t, kbd), 0, 63, K_NUM}, {"", 0, 0, 0, K_NUM},
    {"MOD 1", PO(esq_prog_t, fc_src[0]), 0, 15, K_SRC}, {"DEPTH", PO(esq_prog_t, fc_amt[0]), 0, 126, K_SIGNED},
    {"MOD 2", PO(esq_prog_t, fc_src[1]), 0, 15, K_SRC}, {"DEPTH", PO(esq_prog_t, fc_amt[1]), 0, 126, K_SIGNED},
};
static const prm_t P_ENV[] = {
    {"L1", PO(esq_env_t, l[0]), 0, 126, K_SIGNED}, {"L2", PO(esq_env_t, l[1]), 0, 126, K_SIGNED},
    {"L3", PO(esq_env_t, l[2]), 0, 126, K_SIGNED}, {"LV", PO(esq_env_t, lv), 0, 127, K_LV},
    {"T1", PO(esq_env_t, t[0]), 0, 63, K_NUM}, {"T2", PO(esq_env_t, t[1]), 0, 63, K_NUM},
    {"T3", PO(esq_env_t, t[2]), 0, 63, K_NUM}, {"T4", PO(esq_env_t, t[3]), 0, 127, K_T4},
    {"T1V", PO(esq_env_t, t1v), 0, 63, K_NUM}, {"TK", PO(esq_env_t, tk), 0, 63, K_NUM},
};
static const prm_t P_LFO[] = {
    {"FREQ", PO(esq_lfo_t, freq), 0, 63, K_NUM}, {"WAV", PO(esq_lfo_t, wave), 0, 3, K_LFOW},
    {"RESET", PO(esq_lfo_t, reset), 0, 1, K_ONOFF}, {"HUMAN", PO(esq_lfo_t, human), 0, 1, K_ONOFF},
    {"L1", PO(esq_lfo_t, l1), 0, 63, K_NUM}, {"DELAY", PO(esq_lfo_t, delay), 0, 63, K_NUM},
    {"L2", PO(esq_lfo_t, l2), 0, 63, K_NUM}, {"MOD", PO(esq_lfo_t, mod), 0, 15, K_SRC},
};
static const prm_t P_MODES[] = {
    {"SYNC", PO(esq_prog_t, sync), 0, 1, K_ONOFF}, {"AM", PO(esq_prog_t, am), 0, 1, K_ONOFF},
    {"MONO", PO(esq_prog_t, mono), 0, 1, K_ONOFF}, {"GLIDE", PO(esq_prog_t, glide), 0, 63, K_NUM},
    {"VC", PO(esq_prog_t, vc), 0, 1, K_ONOFF}, {"ENV", PO(esq_prog_t, env_rst), 0, 1, K_ONOFF},
    {"OSC", PO(esq_prog_t, wave_rst), 0, 1, K_ONOFF}, {"CYC", PO(esq_prog_t, cyc), 0, 1, K_ONOFF},
};
static const prm_t P_SPLIT[] = {
    {"LAYER", PO(esq_prog_t, layer_on), 0, 1, K_ONOFF}, {"L PRG", PO(esq_prog_t, layer_prog), 0, N_PROG - 1, K_PROG},
    {"SPLIT", PO(esq_prog_t, split_on), 0, 2, K_SPLIT}, {"S PRG", PO(esq_prog_t, split_prog), 0, N_PROG - 1, K_PROG},
    {"S KEY", PO(esq_prog_t, split_point), 0, 127, K_KEY}, {"", 0, 0, 0, K_NUM},
    {"S/L", PO(esq_prog_t, sl_on), 0, 1, K_ONOFF}, {"SL PRG", PO(esq_prog_t, sl_prog), 0, N_PROG - 1, K_PROG},
};
static const prm_t P_MASTER[] = {                /* (these are in the settings, not in the program) */
    {"TUNE", 0, 0, 127, K_TUNE}, {"BEND", 1, 0, 12, K_NUM}, {"XCTRL", 2, 0, 119, K_NUM}, {"VEL", 3, 0, 127, K_VEL},
    {"MIDI", 4, 0, 1, K_MIDI},
};
#define TRK(k, lo, hi, kind) {                  /* the eight tracks' field k (0 prog, 1 ch, 2 mix) */ \
    {"TRACK 1", k, lo, hi, kind}, {"TRACK 2", 3 + k, lo, hi, kind}, {"TRACK 3", 6 + k, lo, hi, kind}, \
    {"TRACK 4", 9 + k, lo, hi, kind}, {"TRACK 5", 12 + k, lo, hi, kind}, {"TRACK 6", 15 + k, lo, hi, kind}, \
    {"TRACK 7", 18 + k, lo, hi, kind}, {"TRACK 8", 21 + k, lo, hi, kind} }
static const prm_t P_TPROG[] = TRK(0, 0, N_PROG - 1, K_TPROG), P_TMIX[] = TRK(2, 0, 63, K_NUM), P_TMIDI[] = TRK(1, 0, 15, K_CH);
static const struct { const char *name; const prm_t *p; uint8_t n, base, btn; } PAGE[N_PAGES] = {
    {"PROGRAM", 0, 0, 0, HB_BTN_HOME},
    {"OSC 1", P_OSC, 8, PO(esq_prog_t, osc[0]), HB_BTN_EDIT}, {"OSC 2", P_OSC, 8, PO(esq_prog_t, osc[1]), HB_BTN_EDIT},
    {"OSC 3", P_OSC, 8, PO(esq_prog_t, osc[2]), HB_BTN_EDIT},
    {"DCA 1", P_DCA, 6, PO(esq_prog_t, osc[0]), HB_BTN_SEL}, {"DCA 2", P_DCA, 6, PO(esq_prog_t, osc[1]), HB_BTN_SEL},
    {"DCA 3", P_DCA, 6, PO(esq_prog_t, osc[2]), HB_BTN_SEL}, {"DCA 4", P_DCA4, 4, 0, HB_BTN_SEL},
    {"FILTER", P_FILT, 8, 0, HB_BTN_FX},
    {"ENV 1", P_ENV, 10, PO(esq_prog_t, env[0]), HB_BTN_ENV}, {"ENV 2", P_ENV, 10, PO(esq_prog_t, env[1]), HB_BTN_ENV},
    {"ENV 3", P_ENV, 10, PO(esq_prog_t, env[2]), HB_BTN_ENV}, {"ENV 4", P_ENV, 10, PO(esq_prog_t, env[3]), HB_BTN_ENV},
    {"LFO 1", P_LFO, 8, PO(esq_prog_t, lfo[0]), HB_BTN_LFO}, {"LFO 2", P_LFO, 8, PO(esq_prog_t, lfo[1]), HB_BTN_LFO},
    {"LFO 3", P_LFO, 8, PO(esq_prog_t, lfo[2]), HB_BTN_LFO},
    {"MODES", P_MODES, 8, 0, HB_BTN_GLO}, {"SPLIT/LAYER", P_SPLIT, 8, 0, HB_BTN_GLO}, {"MASTER", P_MASTER, 5, 0, HB_BTN_GLO},
    {"SEQUENCER", 0, 0, 0, HB_BTN_SEQ},
    {"TRK PROG", P_TPROG, 8, 0, HB_BTN_SEQ}, {"TRK MIX", P_TMIX, 8, 0, HB_BTN_SEQ}, {"TRK MIDI", P_TMIDI, 8, 0, HB_BTN_SEQ},
};
static const char *const SRC_NAME[16] = {"LFO 1", "LFO 2", "LFO 3", "ENV 1", "ENV 2", "ENV 3", "ENV 4", "VEL", "VEL 2",
                                         "KYBD", "KYBD2", "WHEEL", "PEDAL", "XCTRL", "PRESS", "OFF"};
static const char *const LFOW_NAME[4] = {"TRI", "SAW", "SQR", "NOI"};
static const char *const NOTE_NAME[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};

/* ---- text */
static char *put_u(char *p, uint32_t v)
{
    if (v >= 100u) *p++ = (char)('0' + v / 100u % 10u);
    if (v >= 10u) *p++ = (char)('0' + v / 10u % 10u);
    *p++ = (char)('0' + v % 10u);
    *p = 0;
    return p;
}
static char *put_s(char *p, const char *s) { while (*s) *p++ = *s++; *p = 0; return p; }
static char *put_i(char *p, int32_t v) { if (v < 0) { *p++ = '-'; v = -v; } else if (v > 0) *p++ = '+'; return put_u(p, (uint32_t)v); }
static char *put_name(char *d, const esq_prog_t *q)   /* a program's name without the blanks that fill its six places */
{
    char *p = put_s(d, q->name);
    while (p > d && p[-1] == ' ') *--p = 0;
    return p;
}
static void prog_label(char *d, uint32_t n)      /* INT 07, ROM 31 */
{
    char *p = put_s(d, n < N_INT ? "INT " : "ROM ");
    uint32_t k = (n < N_INT ? n : n - N_INT) + 1u;
    if (k < 10u) *p++ = '0';
    put_u(p, k);
}

/* ---- the programs */
static const uint8_t *prog_pcb(uint32_t n)      /* 0..39 INT, then the built-in ones (an ESQ-1's cartridges land there) */
{
    return n < N_INT ? bank.pcb[n] : ESQ_FACTORY[(n - N_INT) % ESQ_N_FACTORY];
}
static void to_engine(void)                     /* the program in hand (or, comparing, the stored one), and its partners */
{
    esq_prog_t p = cur, q;
    if (compare) esq_unpack(prog_pcb(set.prog), &p);
    esq_set_prog(&E, ESQ_SLOT_MAIN, &p);
    esq_unpack(prog_pcb(p.layer_prog % N_PROG), &q);
    esq_set_prog(&E, ESQ_SLOT_LAYER, &q);
    esq_unpack(prog_pcb(p.split_prog % N_PROG), &q);
    esq_set_prog(&E, ESQ_SLOT_SPLIT, &q);
    esq_unpack(prog_pcb(p.sl_prog % N_PROG), &q);
    esq_set_prog(&E, ESQ_SLOT_SPLIT_LAYER, &q);
}
static void master_out(void)
{
    esq_ctrl(&E, 0, ESQ_CTL_TUNE, set.tune);
    esq_ctrl(&E, 0, ESQ_CTL_BEND_RANGE, set.bend);
}
static void track_out(uint32_t n)               /* track n's program (track 1's is to_engine()'s) and its level */
{
    esq_prog_t q;
    if (n) {
        esq_unpack(prog_pcb(set.trk[n].prog % N_PROG), &q);
        esq_set_prog(&E, ESQ_SLOT_PART(n), &q);
    }
    esq_ctrl(&E, n, ESQ_CTL_VOLUME, set.trk[n].mix >= 63u ? 127u : set.trk[n].mix * 2u);
}
static void tracks_out(void) { uint32_t n; for (n = 0; n < ESQ_PARTS; n++) track_out(n); }
static void touch(void) { dirty = 1; t_dirty = H->ms(); }
static void say(const char *s) { put_s(note_msg, s); t_note = H->ms(); noted = 1; drawn_state = ~0u; }   /* a line for 2.5 s */
static void load_prog(uint32_t n)
{
    set.prog = (uint8_t)(n % N_PROG);
    esq_unpack(prog_pcb(set.prog), &cur);
    set.edited = 0;
    compare = 0;
    to_engine();
    touch();
    drawn_prog = ~0u;
}
static void edited(void)
{
    set.edited = 1;
    compare = 0;
    to_engine();
    touch();
}

/* ---- the sequencer: a file of the ESQ-1's / SQ-80's sequencer memory, played (tools/sq80_song.py has the
 * format, as far as the factory disks' files show it). The panel asks (sq.want), render() does: the clock
 * runs between two calls of esq_render(), so a note starts on its frame. */
#define SQ_MEM 65536u                           /* the most there is; sq_size of it are here, 512 bytes follow */
#define SQ_DEMO 4096u                           /* the module's own song's */
#define SQ_BANK (N_INT * ESQ_PCB)                /* a pack's bank */
#define SQH(i) sq_mem[sq_size + (i)]             /* the 512 bytes: the pointers, the states, the songs' names */
typedef char demo_fits[sizeof ESQ_DEMO_MEM <= SQ_DEMO ? 1 : -1];
static uint8_t *sq_mem = pool + POOL - SQ_DEMO - 512u, sq_bank[SQ_BANK];
static uint32_t sq_size = SQ_DEMO;
static uint32_t sq_at(uint32_t i) { i &= 0xFFFFu; return i < sq_size ? sq_mem[i] : 0u; }   /* (a file is not to be trusted
                                                 * with a place outside) */
static void sq_place(uint32_t size) { sq_size = size; sq_mem = pool + POOL - size - 512u; }
static struct {
    volatile uint8_t loaded, want, playing, restore;   /* want: 1 play, 2 stop */
    uint8_t own;                                /* 1: programs 0..39 are sq_bank's, not INT's */
    uint8_t sel;                                /* what PLAY starts: 0..19 a song, 20..79 sequence sel - 20 */
    uint8_t song, step, rep, seq, bpm;          /* song 0xFF: a sequence alone, round and round */
    int8_t tr;
    uint16_t wait, tick;
    uint32_t pos, end, acc, per;                /* frames to the next clock and a clock's frames, Q12 */
    struct { uint8_t on, trk, key; uint16_t left; } off[32];   /* the keys down: clocks to their end (0xFFFF:
                                                 * until its own event) */
} sq;
/* a file on its way into the pool (data()). While ld.on, render() is silent and keeps out of the engine and the
 * pool: it runs in the audio interrupt, so once the main loop has set ld.on no render is under way. */
#define LD_RUNS 60u
enum { LD_SNG = 1, LD_PACK };
static struct {
    volatile uint32_t on;
    uint8_t kind, head, flags, what, nrun, dirty;   /* dirty: 1 the sequencer's memory, 2 the waves are written over */
    uint32_t size, next, t, hdr, wav, mem;
    struct { uint8_t rom, page; uint16_t pages; uint32_t off; } run[LD_RUNS];
} ld;
static void ld_drop(void);
static uint32_t sq_ptr(uint32_t i) { return (uint32_t)SQH(0x39u + 2u * i) << 8 | SQH(0x3Au + 2u * i); }
static uint32_t sq_len(uint32_t p) { return (uint32_t)sq_at(p) << 8 | sq_at(p + 1u); }
static uint32_t sq_seq_ok(uint32_t n) { return n < 60u && SQH(0xD9u + n) != 0xFFu && sq_len(sq_ptr(n)) > 34u; }
static uint32_t sq_song_ok(uint32_t n) { return n < 20u && SQH(0x115u + n) != 0xFFu && sq_len(sq_ptr(60u + n)) >= 10u; }
static uint32_t sq_sel_ok(uint32_t n) { return n < 20u ? sq_song_ok(n) : sq_seq_ok(n - 20u); }
static void sq_sel_move(int32_t d)              /* the next song or sequence there is, that way */
{
    uint32_t n = sq.sel, k;
    for (k = 0; k < 80u; k++) {
        n = (uint32_t)((int32_t)n + (d < 0 ? 79 : 1)) % 80u;
        if (sq_sel_ok(n)) { sq.sel = (uint8_t)n; return; }
    }
}
static void sq_key_end(uint32_t trk, uint32_t key, uint32_t all)   /* a key's end by its event; all: every held one */
{
    uint32_t i;
    for (i = 0; i < 32u; i++)
        if (sq.off[i].on && (all ? sq.off[i].left == 0xFFFFu : sq.off[i].trk == trk && sq.off[i].key == key)) {
            esq_note_off(&E, sq.off[i].trk, sq.off[i].key);
            sq.off[i].on = 0;
        }
}
static void sq_key(uint32_t trk, uint32_t key, uint32_t vel, uint32_t dur)
{
    uint32_t i, at = 32;
    for (i = 0; i < 32u; i++) {
        if (sq.off[i].on && sq.off[i].trk == trk && sq.off[i].key == key) { at = i; break; }   /* struck again */
        if (!sq.off[i].on && at == 32u) at = i;
    }
    if (at == 32u) { at = 0; esq_note_off(&E, sq.off[0].trk, sq.off[0].key); }   /* (more than 32 down: one ends) */
    sq.off[at].on = 1;
    sq.off[at].trk = (uint8_t)trk;
    sq.off[at].key = (uint8_t)key;
    sq.off[at].left = (uint16_t)(dur ? dur : 0xFFFFu);
    esq_note_on(&E, trk, key, vel);
}
static uint32_t sq_begin(uint32_t n)            /* sequence n from its start: its tempo, its tracks' programs and levels */
{
    uint32_t p, t;
    if (!sq_seq_ok(n)) return 0;
    p = sq_ptr(n);
    sq.seq = (uint8_t)n;
    sq.pos = p + 33u;
    sq.end = p + sq_len(p);
    sq.wait = sq.tick = 0;
    sq.bpm = sq_at(p + 8u) >= 20u ? sq_at(p + 8u) : 120u;
    sq.per = 451584000u / sq.bpm;               /* 44100 * 60 / 24 frames a clock at 1 BPM, Q12 */
    for (t = 0; t < ESQ_PARTS; t++) {
        uint32_t prog = sq_at(p + 9u + 3u * t), mix = sq_at(p + 11u + 3u * t);
        esq_prog_t q;
        if (prog == 0xFFu) continue;
        esq_unpack(sq.own && prog < N_INT ? sq_bank + prog * ESQ_PCB : prog_pcb(prog % N_PROG), &q);
        q.split_on = q.layer_on = q.sl_on = 0;  /* (a track plays its program alone) */
        esq_set_prog(&E, ESQ_SLOT_PART(t), &q);
        esq_ctrl(&E, t, ESQ_CTL_VOLUME, mix > 127u ? 127u : mix);
    }
    return 1;
}
static uint32_t sq_step(uint32_t first)         /* the song's step in hand again, or its next; 0: the song is over */
{
    uint32_t p, n;
    if (sq.song == 0xFFu) return sq_begin(sq.seq);
    p = sq_ptr(60u + sq.song);
    n = sq_len(p) >= 10u ? (sq_len(p) - 7u) / 3u : 0u;
    if (n > 99u) n = 99;                        /* (a song has 99 steps at most: a file that says more is not one) */
    if (!first && sq.step < n && (uint32_t)sq.rep + 1u < sq_at(p + 7u + 3u * sq.step)) { sq.rep++; return sq_begin(sq.seq); }
    for (sq.step = (uint8_t)(first ? 0u : sq.step + 1u); sq.step < n; sq.step++) {
        sq.rep = 0;
        sq.tr = (int8_t)sq_at(p + 8u + 3u * sq.step);
        if (sq_begin(sq_at(p + 6u + 3u * sq.step))) return 1;
    }
    return 0;
}
static void sq_stop(void)
{
    uint32_t t;
    sq.playing = 0;
    for (t = 0; t < 32u; t++) sq.off[t].on = 0;
    esq_all_off(&E);
    for (t = 0; t < ESQ_PARTS; t++) { esq_bend(&E, t, 0); esq_ctrl(&E, t, ESQ_CTL_WHEEL, 0); }
    sq.restore = 1;                             /* (the panel's programs and levels back: draw() does it) */
}
static void sq_start(void)
{
    uint32_t t;
    for (t = 0; t < 32u; t++) sq.off[t].on = 0;
    sq.tr = 0;
    sq.step = sq.rep = 0;
    sq.acc = 0;
    if (sq.sel < 20u) { sq.song = sq.sel; sq.playing = (uint8_t)sq_step(1); }
    else { sq.song = 0xFFu; sq.playing = (uint8_t)sq_begin(sq.sel - 20u); }
}
static void sq_demo(void)                       /* the module's own song into the memory */
{
    uint32_t i;
    sq_place(SQ_DEMO);
    for (i = 0; i < SQ_DEMO + 512u; i++) sq_mem[i] = i >= SQ_DEMO + 0xD9u && i < SQ_DEMO + 0x129u ? 0xFFu : 0u;
    for (i = 0; i < sizeof ESQ_DEMO_MEM; i++) sq_mem[i] = ESQ_DEMO_MEM[i];
    for (i = 0; i < sizeof ESQ_DEMO_AT / sizeof ESQ_DEMO_AT[0]; i++) {
        uint32_t n = ESQ_DEMO_AT[i][0], at = ESQ_DEMO_AT[i][1];
        SQH(0x39u + 2u * n) = (uint8_t)(at >> 8);
        SQH(0x3Au + 2u * n) = (uint8_t)at;
        SQH(n < 60u ? 0xD9u + n : 0x115u + n - 60u) = 0;
    }
    for (i = 0; i < 6u; i++) SQH(0x129u + i) = (uint8_t)ESQ_DEMO_NAME[i];
    sq.own = 0;
    sq.sel = 0;
    sq.loaded = 1;
}
static uint32_t sq_note(uint32_t key) { int32_t k = (int32_t)key + 21 + sq.tr; return (uint32_t)(k < 0 ? 0 : k > 127 ? 127 : k); }   /* key 0: A0 */
static void sq_clock(void)                      /* one of the 24 clocks of a quarter note */
{
    uint32_t i, n = 0;
    for (i = 0; i < 32u; i++)
        if (sq.off[i].on && sq.off[i].left != 0xFFFFu && --sq.off[i].left == 0u) {
            esq_note_off(&E, sq.off[i].trk, sq.off[i].key);
            sq.off[i].on = 0;
        }
    sq.tick++;
    if (sq.wait && --sq.wait) return;
    while (sq.playing) {
        uint32_t b = sq_at(sq.pos), c = sq_at(sq.pos + 1u), w = 0;
        if (++n > 400u) { sq_stop(); return; }  /* (no file of the ESQ-1's has so much on one clock: not one) */
        if (sq.pos >= sq.end) b = 0xF3u;
        if (b < 0x58u) {
            uint32_t d = sq_at(sq.pos + 2u);
            sq_key(c & 7u, sq_note(b), (c >> 3) * 4u + 3u, d & 0x7Fu);
            sq.pos += 3u;
            if (!(d & 0x80u)) w = sq_at(sq.pos++);
        } else if (b < 0xB0u) {
            if (c & 0x80u) { esq_pressure(&E, c & 7u, (int32_t)sq_note(b - 0x58u), sq_at(sq.pos + 2u)); sq.pos += 3u; }
            else { sq_key_end(c & 7u, sq_note(b - 0x58u), 0); sq.pos += 2u; }
        } else if (b < 0xC0u) { esq_bend(&E, b & 7u, ((int32_t)c - 64) * 128); sq.pos += 2u; }
        else if (b < 0xD0u) { esq_ctrl(&E, b & 7u, ESQ_CTL_WHEEL, c); sq.pos += 2u; }
        else if (b == 0xF5u) { w = c; sq.pos += 2u; }
        else if (b == 0xF1u) sq.pos += 3u;
        else {                                  /* 0xF3: the sequence's end (anything else: taken for it) */
            sq_key_end(0, 0, 1);
            if (!sq_step(0)) { sq_stop(); return; }
            sq.tick = 1;
        }
        if (w) { sq.wait = (uint16_t)w; return; }
    }
}

/* ---- a parameter's value, as a number to turn and as text */
static uint8_t *field(uint32_t pg, const prm_t *q)
{
    if (pg >= PG_TPROG) return &set.trk[0].prog + q->off;
    return pg == PG_MASTER ? &set.tune + q->off : (uint8_t *)&cur + PAGE[pg].base + q->off;
}
static int32_t value(uint32_t pg, const prm_t *q)
{
    const uint8_t *f = field(pg, q);
    switch (q->kind) {
    case K_SIGNED: return (int8_t)*f + 63;
    case K_OCT: return *f / 12u;
    case K_SEMI: return *f % 12u;
    case K_LV: return *f + 64 * f[PO(esq_env_t, lx) - PO(esq_env_t, lv)];
    case K_T4: return *f + 64 * f[PO(esq_env_t, r2) - PO(esq_env_t, t[3])];
    case K_SPLIT: return *f ? 1 + f[PO(esq_prog_t, split_dir) - PO(esq_prog_t, split_on)] : 0;
    case K_TPROG: return q->off ? *f : set.prog;   /* (track 1: the program in hand) */
    default: return *f;
    }
}
static void set_value(uint32_t pg, const prm_t *q, int32_t v)
{
    uint8_t *f = field(pg, q);
    v = v < q->lo ? q->lo : v > q->hi ? q->hi : v;
    if (q->kind == K_WAVE && v >= (int32_t)esq_wave_count(&E)) v = (int32_t)esq_wave_count(&E) - 1;
    switch (q->kind) {
    case K_SIGNED: *f = (uint8_t)(int8_t)(v - 63); break;
    case K_OCT: *f = (uint8_t)(v * 12 + *f % 12u); break;
    case K_SEMI: *f = (uint8_t)(*f / 12u * 12u + (uint32_t)v); break;
    case K_LV: *f = (uint8_t)(v & 63); f[PO(esq_env_t, lx) - PO(esq_env_t, lv)] = (uint8_t)(v >> 6); break;
    case K_T4: *f = (uint8_t)(v & 63); f[PO(esq_env_t, r2) - PO(esq_env_t, t[3])] = (uint8_t)(v >> 6); break;
    case K_SPLIT: *f = v != 0; f[PO(esq_prog_t, split_dir) - PO(esq_prog_t, split_on)] = v == 2; break;
    default: *f = (uint8_t)v; break;
    }
}
static void value_text(char *d, const prm_t *q, int32_t v)
{
    char *p = d;
    switch (q->kind) {
    case K_SIGNED: put_i(d, v - 63); break;
    case K_SRC: put_s(d, SRC_NAME[v & 15]); break;
    case K_WAVE: put_s(d, esq_wave_name((uint32_t)v)); break;
    case K_LFOW: put_s(d, LFOW_NAME[v & 3]); break;
    case K_ONOFF: put_s(d, v ? "ON" : "OFF"); break;
    case K_OCT: put_i(d, v - 3); break;
    case K_LV: p = put_u(p, (uint32_t)v & 63u); put_s(p, v >> 6 ? "X" : "L"); break;
    case K_T4: p = put_u(p, (uint32_t)v & 63u); put_s(p, v >> 6 ? "R" : ""); break;
    case K_SPLIT: put_s(d, v == 0 ? "OFF" : v == 1 ? "LOWER" : "UPPER"); break;
    case K_PROG: prog_label(d, (uint32_t)v); break;
    case K_KEY: p = put_s(p, NOTE_NAME[v % 12]); put_i(p, v / 12 - 1); break;
    case K_TUNE: put_i(d, v - 64); break;
    case K_VEL: if (v) put_u(d, (uint32_t)v); else put_s(d, "KEYS"); break;
    case K_MIDI: put_s(d, v ? "MULTI" : "OMNI"); break;
    case K_CH: put_u(d, (uint32_t)v + 1u); break;
    case K_TPROG:                               /* its name, as the ESQ-1's track page has it */
        if (q->off) { esq_prog_t t; esq_unpack(prog_pcb((uint32_t)v % N_PROG), &t); put_name(d, &t); }
        else put_name(d, &cur);
        break;
    default: put_u(d, (uint32_t)v); break;
    }
}

/* ---- the screen: the ESQ-1's fluorescent display, fourteen segments a character, the one selected underlined.
 * A text is drawn into a strip of pixels and put on the screen in one go.
 *
 *      -a-        segments: a b c d e f around, g1 g2 across the middle, h i j the upper three inside
 *    f|\|/|b      (h and j the diagonals, i upright), k l m the lower three; then a colon and a point
 *     -g1 g2-
 *    e|/|\|c
 *      -d-   */
enum { SA = 1, SB = 2, SC = 4, SD = 8, SE = 16, SF = 32, SG1 = 64, SG2 = 128, SH = 256, SI = 512, SJ = 1024,
       SK = 2048, SL = 4096, SM = 8192, SCOL = 16384, SDOT = 32768, SG = SG1 | SG2 };
static const uint16_t GLYPH[64] = {             /* ASCII 32..95 */
    0, SB | SDOT, SF | SB, SB | SC | SD | SG | SI | SL, SA | SF | SG | SC | SD | SI | SL, SF | SC | SJ | SK | SI | SL,
    SA | SH | SG1 | SE | SD | SM | SJ, SI,                                                  /* space ! " # $ % & ' */
    SJ | SM, SH | SK, SG | SH | SI | SJ | SK | SL | SM, SG | SI | SL, SK, SG, SDOT, SJ | SK,   /* ( ) * + , - . / */
    SA | SB | SC | SD | SE | SF | SJ | SK, SB | SC | SJ, SA | SB | SG | SE | SD, SA | SB | SC | SD | SG2,
    SF | SG | SB | SC, SA | SF | SG | SC | SD, SA | SF | SE | SD | SC | SG, SA | SB | SC,
    SA | SB | SC | SD | SE | SF | SG, SA | SB | SC | SD | SF | SG,                           /* 0..9 */
    SCOL, SCOL, SJ | SM, SG | SD, SH | SK, SA | SB | SG2 | SL,                              /* : ; < = > ? */
    SA | SB | SD | SE | SF | SG2 | SI, SA | SB | SC | SE | SF | SG, SA | SB | SC | SD | SI | SL | SG2, SA | SD | SE | SF,
    SA | SB | SC | SD | SI | SL, SA | SD | SE | SF | SG1, SA | SE | SF | SG1, SA | SC | SD | SE | SF | SG2,
    SB | SC | SE | SF | SG, SA | SD | SI | SL, SB | SC | SD | SE, SE | SF | SG1 | SJ | SM, SD | SE | SF,
    SB | SC | SE | SF | SH | SJ, SB | SC | SE | SF | SH | SM, SA | SB | SC | SD | SE | SF, SA | SB | SE | SF | SG,
    SA | SB | SC | SD | SE | SF | SM, SA | SB | SE | SF | SG | SM, SA | SC | SD | SF | SG, SA | SI | SL,
    SB | SC | SD | SE | SF, SE | SF | SK | SJ, SB | SC | SE | SF | SK | SM, SH | SJ | SK | SM, SH | SJ | SL,
    SA | SD | SJ | SK,                                                                      /* @ A..Z */
    SA | SD | SE | SF, SH | SM, SA | SB | SC | SD, SK | SM, SD,                             /* [ \ ] ^ _ */
};
#define SEG_W 9                                 /* a character: 9 x 15, a row under it for the underline */
#define SEG_H 17
#define SEG_ADV 10
static uint16_t strip[240 * 2 * SEG_H];         /* a text at twice the size, the screen's width: pixels as the panel takes them */

static void seg_dot(int32_t w, int32_t x, int32_t y, uint32_t sc, uint16_t c)   /* one of the character's pixels */
{
    uint32_t i, j;
    for (j = 0; j < sc; j++)
        for (i = 0; i < sc; i++)
            if (x * (int32_t)sc + (int32_t)i < w) strip[(y * (int32_t)sc + (int32_t)j) * w + x * (int32_t)sc + (int32_t)i] = c;
}
static void seg_char(int32_t w, int32_t x, uint32_t sc, uint32_t g, uint16_t c)
{
    static const uint8_t UP[6] = {1, 1, 2, 2, 3, 3};   /* a diagonal's steps from the corner to the middle */
    int32_t k;
    for (k = 1; k <= 7; k++) {
        if (g & SA) seg_dot(w, x + k, 0, sc, c);
        if (g & SD) seg_dot(w, x + k, 14, sc, c);
        if ((g & SG1) && k <= 4) seg_dot(w, x + k, 7, sc, c);
        if ((g & SG2) && k >= 4) seg_dot(w, x + k, 7, sc, c);
    }
    for (k = 0; k < 6; k++) {
        if (g & SF) seg_dot(w, x, 1 + k, sc, c);
        if (g & SB) seg_dot(w, x + 8, 1 + k, sc, c);
        if (g & SE) seg_dot(w, x, 8 + k, sc, c);
        if (g & SC) seg_dot(w, x + 8, 8 + k, sc, c);
        if (g & SI) seg_dot(w, x + 4, 1 + k, sc, c);
        if (g & SL) seg_dot(w, x + 4, 8 + k, sc, c);
        if (g & SH) seg_dot(w, x + UP[k], 1 + k, sc, c);
        if (g & SJ) seg_dot(w, x + 8 - UP[k], 1 + k, sc, c);
        if (g & SK) seg_dot(w, x + 4 - UP[k], 8 + k, sc, c);
        if (g & SM) seg_dot(w, x + 4 + UP[k], 8 + k, sc, c);
    }
    if (g & SCOL) { seg_dot(w, x + 4, 4, sc, c); seg_dot(w, x + 4, 10, sc, c); }
    if (g & SDOT) seg_dot(w, x + 4, 14, sc, c);
}
/* s at x, y in a field w wide, sc times the size (1 or 2), underlined or not: the field's other pixels black */
static void seg_text(int32_t x, int32_t y, int32_t w, uint32_t sc, const char *s, uint16_t fg, uint32_t underline)
{
    int32_t h = SEG_H * (int32_t)sc, cx = 0, i, n = 0;
    uint16_t c = (uint16_t)(fg >> 8 | fg << 8);
#ifdef ESQ_TEXT_HOOK
    ESQ_TEXT_HOOK(s);
#endif
    if (w > 240) w = 240;
    if (!HB_HOST_HAS(H, blit)) { H->text(x, y, w, sc > 1u, s, fg, 0); return; }   /* (a host before blit(): its own letters) */
    for (i = 0; i < w * h; i++) strip[i] = 0;
    for (; s[n]; n++) {
        uint32_t ch = (uint8_t)s[n];
        if (ch >= 'a' && ch <= 'z') ch -= 32u;
        if ((cx + SEG_W) * (int32_t)sc > w) break;
        seg_char(w, cx, sc, ch >= 32u && ch < 96u ? GLYPH[ch - 32u] : 0u, c);
        cx += SEG_ADV;
    }
    if (underline && n)
        for (i = 0; i < cx - 1; i++) seg_dot(w, i, 16, sc, c);
    H->blit(x, y, w, h, strip);
}

static void draw_head(void)
{
    char t[24], *p;
    H->fill(0, 0, 240, 46, C_BLACK);
    prog_label(t, set.prog);
    p = t;
    while (*p) p++;
    put_s(p, compare ? " =" : set.edited ? " *" : "");
    seg_text(4, 3, 100, 1, t, compare ? C_RED : C_GREY, 0);
    seg_text(4, 24, 112, 1, PAGE[set.page].name, C_WHITE, 0);
    put_name(t, &cur);
    seg_text(118, 5, 120, 2, t, C_ACC, 0);      /* the name, large */
    H->fill(0, 45, 240, 1, C_DIMACC);
}
static void draw_progs(void)                    /* ten names, the one in hand underlined */
{
    uint32_t base = set.prog / 10u * 10u, i;
    char t[12];
    for (i = 0; i < 10u; i++) {
        esq_prog_t q;
        int32_t x = 4 + (int32_t)(i % 2u) * 118, y = 56 + (int32_t)(i / 2u) * 32;
        uint32_t n = base + i;
        esq_unpack(prog_pcb(n), &q);
        t[0] = (char)('0' + (n % 10u + 1u) % 10u);
        t[1] = 0;
        seg_text(x + 4, y + 4, 12, 1, t, C_DIMACC, 0);
        put_name(t, &q);
        seg_text(x + 24, y + 4, 90, 1, t, n == set.prog ? C_WHITE : C_ACC, n == set.prog);
    }
}
static void draw_seq(void)                      /* the ESQ-1's LOCATE page: the song, its step, the sequence, the bar, the tempo */
{
    char t[28], *p;
    uint32_t i;
    if (!sq.loaded) {
        seg_text(4, 60, 232, 1, "NO SEQUENCES", C_ACC, 0);
        seg_text(4, 94, 232, 1, ld.on ? "A FILE COMES IN" : "SEND A FILE", C_DIMACC, 0);
        return;
    }
    if (sq.sel < 20u) {
        for (i = 0; i < 6u; i++) t[i] = (char)SQH(0x129u + 6u * sq.sel + i);
        t[6] = 0;
        for (i = 6; i > 0u && t[i - 1u] == ' '; i--) t[i - 1u] = 0;
        seg_text(4, 56, 60, 1, "SONG", C_GREY, 0);
    } else {
        p = put_s(t, "SEQ ");
        if (sq.sel - 20u < 10u) *p++ = '0';
        put_u(p, sq.sel - 20u);
        seg_text(4, 56, 60, 1, "", C_GREY, 0);
    }
    seg_text(70, 52, 168, 2, t, sq.playing ? C_WHITE : C_ACC, !sq.playing);
    if (sq.playing) {
        p = put_s(t, "STEP=");
        if (sq.song == 0xFFu) p = put_s(p, "--");
        else { if (sq.step + 1u < 10u) *p++ = '0'; p = put_u(p, sq.step + 1u); *p++ = '.'; if (sq.rep + 1u < 10u) *p++ = '0'; p = put_u(p, sq.rep + 1u); }
        seg_text(4, 100, 120, 1, t, C_ACC, 0);
        p = put_s(t, "SEQ=");
        if (sq.seq < 10u) *p++ = '0';
        put_u(p, sq.seq);
        seg_text(124, 100, 112, 1, t, C_ACC, 0);
        p = put_s(t, "BAR=");
        i = (sq.tick ? sq.tick - 1u : 0u) / 96u + 1u;   /* (four quarters a bar taken for granted) */
        if (i < 100u) *p++ = '0';
        if (i < 10u) *p++ = '0';
        put_u(p, i);
        seg_text(4, 134, 120, 1, t, C_WHITE, 0);   /* (to the next field: nothing of the line before stays between) */
        p = put_s(t, "TMP=");
        put_u(p, sq.bpm);
        seg_text(124, 134, 112, 1, t, C_ACC, 0);
        seg_text(4, 180, 232, 1, "PLAY STOPS", C_DIMACC, 0);
    } else {
        seg_text(4, 100, 232, 1, "", C_ACC, 0);
        seg_text(4, 134, 232, 1, "SELECT PICKS", C_DIMACC, 0);
        seg_text(4, 180, 232, 1, "PLAY STARTS", C_DIMACC, 0);
    }
}
static void draw_cell(uint32_t i)
{
    const prm_t *q = &PAGE[set.page].p[i];
    int32_t x = 2 + (int32_t)(i % 2u) * 119, y = 52 + (int32_t)(i / 2u) * 34;
    uint32_t grp = i / 4u == cursor / 4u;
    char d[12];
    H->fill(x, y, 117, 34, C_BLACK);
    if (!q->name[0]) return;
    H->fill(x, y + 1, 3, 31, grp ? C_ACC : C_DIM);   /* the knobs' group, and which knob */
    d[0] = grp ? (char)('1' + i % 4u) : ' ';
    d[1] = 0;
    seg_text(x + 5, y, 10, 1, d, C_DIMACC, 0);
    seg_text(x + 18, y, 98, 1, q->name, C_GREY, 0);
    value_text(d, q, drawn_val[i]);
    seg_text(x + 18, y + 17, 98, 1, d, i == cursor ? C_WHITE : C_ACC, i == cursor);   /* the one selected: underlined */
}
static void draw(uint32_t all)
{
    uint32_t i, n = PAGE[set.page].n, state;
    if (all || full || set.page != drawn_page || set.prog != drawn_prog) {
        H->fill(0, 46, 240, 194, C_BLACK);
        draw_head();
        if (set.page == PG_PROG) draw_progs();
        drawn_seq = ~0u;
        for (i = 0; i < 10u; i++) drawn_val[i] = -1000;
        drawn_page = set.page;
        drawn_prog = set.prog;
        drawn_cursor = ~0u;
        drawn_state = ~0u;
        full = 0;
    }
    if (set.page != PG_PROG) {
        for (i = 0; i < n; i++) {
            int32_t v = value(set.page, &PAGE[set.page].p[i]);
            if (v != drawn_val[i] || (cursor != drawn_cursor && (i / 4u == cursor / 4u || i / 4u == drawn_cursor / 4u))) {
                drawn_val[i] = v;
                draw_cell(i);
            }
        }
        drawn_cursor = cursor;
    }
    if (sq.restore) {                           /* the sequencer has ended: the panel's programs and levels again */
        sq.restore = 0;
        to_engine();
        tracks_out();
    }
    if (set.page == PG_SEQ) {
        uint32_t st = (sq.loaded ^ ld.on << 31) | (uint32_t)sq.playing << 1 | (uint32_t)sq.sel << 2 | (uint32_t)sq.step << 9 | (uint32_t)sq.rep << 16
                    | (uint32_t)sq.seq << 20 | ((sq.tick ? sq.tick - 1u : 0u) / 96u) << 26;
        if (st != drawn_seq) { drawn_seq = st; draw_seq(); }
    }
    if (dirty && H->ms() - t_dirty > 2000u) {
        esq_pack(&cur, set.pcb);
        set.magic = SET_MAGIC;
        H->save(&set, sizeof set);
        dirty = 0;
    }
    if (bank_dirty && !esq_sounding(&E)) {      /* the bank's erase stops the sound: when nothing plays */
        bank.magic = BANK_MAGIC;
        say(H->bank_save(&bank, sizeof bank) == 0 ? "INT SAVED" : "INT NOT SAVED: NO FLASH");
        bank_dirty = 0;
    }
    if (noted && H->ms() - t_note > 2500u) { noted = 0; drawn_state = ~0u; }
    if (ld.on && H->ms() - ld.t > 4000u) {      /* a file that stopped coming: what it wrote over is the module's own again */
        ld_drop();
        say("THE FILE DID NOT COME");
        full = 1;
    }
    state = esq_sounding(&E) | (uint32_t)set.oct << 8 | (uint32_t)set.edited << 16 | compare << 17 | noted << 18
          | (uint32_t)set.multi << 19;
    if (state != drawn_state) {
        char t[32], *p;
        if ((state ^ drawn_state) & 0x30000u) draw_head();
        drawn_state = state;
        if (noted) seg_text(4, 223, 232, 1, note_msg, C_RED, 0);
        else {
            p = put_s(t, "VOICES "); p = put_u(p, state & 15u); p = put_s(p, "  OCT "); p = put_i(p, (int32_t)set.oct - 2);
            if (set.multi) put_s(p, "  MULTI");
            seg_text(4, 223, 232, 1, t, C_DIMACC, 0);
        }
    }
    H->led(HB_BTN_EDIT, set.page >= PG_OSC1 && set.page <= PG_OSC3);
    H->led(HB_BTN_SEL, set.page >= PG_DCA1 && set.page <= PG_DCA4);
    H->led(HB_BTN_FX, set.page == PG_FILT);
    H->led(HB_BTN_ENV, set.page >= PG_ENV1 && set.page <= PG_ENV4);
    H->led(HB_BTN_LFO, set.page >= PG_LFO1 && set.page <= PG_LFO3);
    H->led(HB_BTN_GLO, set.page >= PG_MODES && set.page <= PG_MASTER);
    H->led(HB_BTN_SEQ, set.page >= PG_SEQ);
    H->led(HB_BTN_PLAY, sq.playing);
    H->led(HB_BTN_REC, compare);
    H->led(HB_BTN_SAVE, set.edited ? 2u : 0u);
}

/* ---- the panel */
static void page_to(uint32_t pg)
{
    set.page = (uint8_t)pg;
    cursor = 0;
    touch();
}
static void cycle(uint32_t a, uint32_t b) { page_to(set.page >= a && set.page < b ? set.page + 1u : a); }   /* a..b in turn */
static uint32_t key_note(uint32_t k) { return 53u + k + 12u * set.oct - 24u; }   /* F3 at oct 2 */
static void turn(uint32_t i, int32_t clicks)    /* parameter i of the page */
{
    const prm_t *q;
    if (set.page == PG_PROG || i >= PAGE[set.page].n) return;
    q = &PAGE[set.page].p[i];
    if (!q->name[0]) return;
    if (set.page >= PG_TPROG) {                 /* a track: in the settings, not in the program */
        if (q->kind == K_TPROG && !q->off) { load_prog((uint32_t)((int32_t)set.prog + clicks + 8 * (int32_t)N_PROG) % N_PROG); return; }
        set_value(set.page, q, value(set.page, q) + clicks);
        if (set.page == PG_TMIDI) esq_all_off(&E);   /* (a note on its way would not find its end) */
        else track_out(i);
        touch();
        return;
    }
    if (compare) { say("COMPARE: REC TO EDIT"); return; }
    set_value(set.page, q, value(set.page, q) + clicks);
    if (set.page == PG_MASTER) { if (q->kind == K_MIDI) esq_all_off(&E); master_out(); touch(); }
    else edited();
}
static void ui(uint32_t ev, int32_t arg)
{
    uint32_t id = HB_EV_ID(ev);
    switch (HB_EV_KIND(ev)) {
    case HB_EV_KEY_DOWN: esq_note_on(&E, 0, key_note(id), set.vel ? set.vel : arg > 0 ? (uint32_t)arg : 100u); return;
    case HB_EV_KEY_UP: esq_note_off(&E, 0, key_note(id)); return;
    case HB_EV_KEY_PRESSURE: esq_pressure(&E, 0, (int32_t)key_note(id), (uint32_t)arg); return;
    case HB_EV_BTN_DOWN:
        switch (id) {
        case HB_BTN_HOME: page_to(PG_PROG); break;
        case HB_BTN_EDIT: cycle(PG_OSC1, PG_OSC3); break;
        case HB_BTN_SEL: cycle(PG_DCA1, PG_DCA4); break;
        case HB_BTN_FX: page_to(PG_FILT); break;
        case HB_BTN_ENV: cycle(PG_ENV1, PG_ENV4); break;
        case HB_BTN_LFO: cycle(PG_LFO1, PG_LFO3); break;
        case HB_BTN_GLO: cycle(PG_MODES, PG_MASTER); break;
        case HB_BTN_SEQ: cycle(PG_SEQ, PG_TMIDI); break;
        case HB_BTN_ARP: esq_all_off(&E); break;
        case HB_BTN_REC: compare = !compare; to_engine(); break;
        case HB_BTN_PLAY:
            if (!sq.loaded) { say("NO SEQUENCES: SEND A FILE"); break; }
            sq.want = sq.playing ? 2u : 1u;
            if (set.page != PG_SEQ) page_to(PG_SEQ);
            break;
        case HB_BTN_SAVE: {
            uint32_t n = set.prog % N_INT;
            esq_pack(&cur, bank.pcb[n]);
            set.prog = (uint8_t)n;
            set.edited = 0;
            compare = 0;
            bank_dirty = 1;
            tracks_out();                       /* (a track may play the program just written) */
            touch();
            drawn_prog = ~0u;
            break;
        }
        case HB_BTN_OCT_DOWN: if (set.oct > 0u) { set.oct--; touch(); } break;
        case HB_BTN_OCT_UP: if (set.oct < 5u) { set.oct++; touch(); } break;
        default: break;
        }
        if (HB_HOST_HAS(H, key_base)) H->key_base(key_note(0));
        return;
    case HB_EV_ENC:
        switch (id) {
        case HB_ENC_PRESETS: load_prog((uint32_t)((int32_t)set.prog + arg + 8 * (int32_t)N_PROG) % N_PROG); return;
        case HB_ENC_SELECT:
            if (set.page == PG_PROG) load_prog((uint32_t)((int32_t)set.prog + arg + 8 * (int32_t)N_PROG) % N_PROG);
            else if (set.page == PG_SEQ) { if (sq.loaded && !sq.playing) sq_sel_move(arg); }
            else {
                int32_t c = (int32_t)cursor + arg, n = PAGE[set.page].n;
                c = c < 0 ? 0 : c >= n ? n - 1 : c;
                if (!PAGE[set.page].p[c].name[0]) c += arg > 0 ? 1 : -1;   /* (a gap in the page) */
                cursor = (uint32_t)c;
            }
            return;
        case HB_ENC_ALGORITHM:
            if (set.page == PG_PROG) load_prog((uint32_t)((int32_t)set.prog + 10 * arg + 8 * (int32_t)N_PROG) % N_PROG);
            else if (set.page == PG_SEQ) { if (sq.loaded && !sq.playing) sq_sel_move(arg); }
            else turn(cursor, arg);
            return;
        default:
            if (id >= HB_ENC_KNOB1 && id <= HB_ENC_KNOB4) turn(cursor / 4u * 4u + (id - HB_ENC_KNOB1), arg);
            return;
        }
    default: return;
    }
}

static void track_midi(uint32_t n, uint32_t st, uint32_t d1, uint32_t d2)   /* a message for track n (from 0) */
{
    switch (st & 0xF0u) {
    case 0x90: esq_note_on(&E, n, d1, d2); break;
    case 0x80: esq_note_off(&E, n, d1); break;
    case 0xA0: esq_pressure(&E, n, (int32_t)d1, d2); break;
    case 0xD0: esq_pressure(&E, n, -1, d1); break;
    case 0xE0: esq_bend(&E, n, (int32_t)(d1 | d2 << 7) - 8192); break;
    case 0xC0:
        if (d1 >= N_PROG) break;
        if (!n) load_prog(d1);
        else { set.trk[n].prog = (uint8_t)d1; track_out(n); }   /* (not written to the flash for a sequencer's sake) */
        break;
    case 0xB0:
        if (d1 == 1u) esq_ctrl(&E, n, ESQ_CTL_WHEEL, d2);
        else if (d1 == 4u) esq_ctrl(&E, n, ESQ_CTL_PEDAL, d2);
        else if (d1 == 7u) { set.trk[n].mix = (uint8_t)(d2 >> 1); esq_ctrl(&E, n, ESQ_CTL_VOLUME, d2); }
        else if (d1 == 64u) esq_ctrl(&E, n, ESQ_CTL_SUSTAIN, d2);
        else if (d1 == 123u || d1 == 120u) { if (set.multi) esq_ctrl(&E, n, ESQ_CTL_NOTES_OFF, 0); else esq_all_off(&E); }
        else if (d1 == set.xctrl) esq_ctrl(&E, n, ESQ_CTL_XCTRL, d2);
        break;
    default: break;
    }
}
static void midi(uint32_t st, uint32_t d1, uint32_t d2)
{
    uint32_t n;
    if (st >= 0xF0u) return;
    if (!set.multi) { track_midi(0, st, d1, d2); return; }   /* OMNI: every channel is the keyboard's */
    for (n = 0; n < ESQ_PARTS; n++)             /* MULTI: the tracks on this channel */
        if (set.trk[n].ch == (st & 15u)) track_midi(n, st, d1, d2);
}
static void note(uint32_t ch, uint32_t key, uint32_t vel) { midi(0x90u | (ch & 15u), key, vel); }
static void cc(uint32_t ch, uint32_t num, uint32_t val) { midi(0xB0u | ch, num, val); }
static void render(int32_t *out, uint32_t n)
{
    if (ld.on) return;                          /* a file comes into the pool: the main loop has the engine */
    if (sq.want) {                              /* (the calls from here act at once: this is where the engine runs) */
        esq_direct(&E, 1);
        if (sq.playing) sq_stop();
        if (sq.want == 1u && sq.loaded) sq_start();
        esq_direct(&E, 0);
        sq.want = 0;
    }
    while (n) {
        uint32_t k = n;
        if (sq.playing) {
            k = sq.acc >> 12;                   /* frames to the next clock */
            if (!k) {
                esq_direct(&E, 1);
                sq_clock();
                esq_direct(&E, 0);
                sq.acc += sq.per;
                continue;
            }
            if (k > n) k = n;
            sq.acc -= k << 12;
        }
        esq_render(&E, out, k);
        out += 2u * k;
        n -= k;
    }
}

/* ---- a file from the computer, one of
 *   ESQ-1 SysEx (F0 0F 02 0n, 01 one program / 02 all forty, nybbles, F7);
 *   the sequencer's memory with its 512 bytes (66048 bytes: a .sng), or that and a bank's 4080 (a .sqpack);
 *   a pack (BEGIN's arg "ESQP"): the wave tables a song plays, and the song (tools/esq_pack.py writes them)
 *       0  "ESQP", 1
 *       5  flags: 1 a song follows the waves, 2 it plays at once
 *       6  what plays (as 'P' below)
 *       7  n, the runs of the ROMs' pages that follow (0: the waves stay as they are)
 *       8  the sequencer's memory's bytes (4)
 *      12  n times: the ROM 0..3, its first page, the pages (2); then their bytes as the ROM has them;
 *          then the memory, its 512 bytes, a bank
 *       Every table is the pack's from then on: one it does not hold is silent.
 * and three frames of this module's own: 'P' and 'S', the sequencer's PLAY from the computer, and 'O': the
 * module's own waves and song again.
 * What goes into the pool arrives in order (a frame again is taken; one ahead of its turn is error 8). */
#define PACK_ARG 0x50515345u                    /* "ESQP" */
static uint32_t rd32(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

static void waves_own(void)                     /* the build's waves */
{
    const int8_t *rom = esq_wave_rom();
    uint32_t b, k, n = esq_rom_bytes() / 65536u;
    wav_len = 0;
    for (b = 0; b < 4u; b++) {
        if (b >= n) esq_rom_bank(&E, b, 0);
        else if (b == 0u || b == 3u) {
            for (k = 0; k < 65536u; k++) pool[wav_len + k] = (uint8_t)rom[b * 65536u + k];
            esq_rom_bank(&E, b, (const int8_t *)pool + wav_len);
            wav_len += 65536u;
        } else esq_rom_bank(&E, b, rom + b * 65536u);
    }
}
static void waves_in(void)                      /* the pack's: each table where its run is, the bytes signed */
{
    uint32_t n, i, k;
    for (n = 0; n < esq_raw_count(); n++) {
        uint32_t page, bytes, end = ESQ_END_OWN;
        const uint8_t *q = 0;
        esq_raw_info(n, &page, &bytes);
        for (i = 0; i < ld.nrun; i++)
            if (ld.run[i].rom == page >> 8 && (page & 255u) >= ld.run[i].page
                && (page & 255u) + bytes / 256u <= (uint32_t)ld.run[i].page + ld.run[i].pages)
                q = pool + ld.run[i].off + ((page & 255u) - ld.run[i].page) * 256u;
        for (k = 0; q && k < bytes; k++)        /* the ROM's zero byte: the DOC stops there */
            if (!q[k]) { end = k; break; }
        esq_table(&E, n, (const int8_t *)q, end);
    }
    for (i = 0; i < ld.wav; i++) pool[i] = pool[i] ? (uint8_t)(pool[i] - 128u) : 0u;
    wav_len = ld.wav;
}
static void ld_drop(void)                       /* a file that failed: what it wrote over is the module's own again */
{
    if (!ld.on) return;
    if (ld.dirty & 2u) waves_own();
    if (ld.dirty & 1u) sq_demo();
    ld.on = 0;
}
static int ld_head(const uint8_t *d, uint32_t len)   /* a pack's first bytes; 0: it is one, and it fits */
{
    uint32_t i, song, wav = 0, mem;
    if (len < 12u || d[0] != 'E' || d[1] != 'S' || d[2] != 'Q' || d[3] != 'P' || d[4] != 1u) return 2;
    song = d[5] & 1u;
    mem = rd32(d + 8);
    if (d[7] > LD_RUNS || len < 12u + 4u * d[7] || (song ? mem > SQ_MEM : mem != 0u)) return 2;
    for (i = 0; i < d[7]; i++) {
        const uint8_t *r = d + 12u + 4u * i;
        uint32_t pages = r[2] | (uint32_t)r[3] << 8;
        if (r[0] > 3u || !pages || r[1] + pages > 256u) return 2;
        ld.run[i].rom = r[0];
        ld.run[i].page = r[1];
        ld.run[i].pages = (uint16_t)pages;
        ld.run[i].off = wav;
        wav += pages * 256u;
    }
    ld.hdr = 12u + 4u * d[7];
    if (ld.size != ld.hdr + wav + (song ? mem + 512u + SQ_BANK : 0u)) return 2;
    if (!song) mem = sq_size;                   /* (the song there is stays) */
    if ((d[7] ? wav : wav_len) + (mem > SQ_DEMO ? mem : SQ_DEMO) + 512u > POOL) return 7;   /* (the own song fits too) */
    ld.flags = d[5];
    ld.what = d[6];
    ld.nrun = d[7];
    ld.wav = wav;
    ld.mem = mem;
    ld.head = 1;
    if (ld.nrun) ld.dirty |= 2u;
    if (song) { sq.loaded = 0; sq_place(mem); ld.dirty |= 1u; }
    return 0;
}
static void ld_put(uint32_t at, uint8_t b)
{
    if (ld.kind == LD_PACK) {
        if (at < ld.hdr) return;
        at -= ld.hdr;
        if (at < ld.wav) { pool[at] = b; return; }
        at -= ld.wav;
    }
    if (at < sq_size + 512u) sq_mem[at] = b;
    else if (at - sq_size - 512u < SQ_BANK) sq_bank[at - sq_size - 512u] = b;
}
static int data(const uint8_t *p, uint32_t n)
{
    uint32_t i, k, cnt;
    if (!n) return 1;
    if (p[0] == 'P' || p[0] == 'S') {           /* the sequencer from the computer: P [what] plays (a song 0..19,
                                                 * a sequence 20..79; none: the one selected), S stops */
        if (!sq.loaded || ld.on) return 6;
        if (p[0] == 'P' && n >= 2u) {
            if (!sq_sel_ok(p[1])) return 2;
            sq.sel = p[1];
        }
        sq.want = p[0] == 'P' ? 1u : 2u;
        if (set.page != PG_SEQ) page_to(PG_SEQ);
        return 0;
    }
    if (p[0] == 'O') {                          /* the module's own waves and song again */
        ld_drop();
        ld.on = 1;
        if (sq.playing) { esq_direct(&E, 1); sq_stop(); esq_direct(&E, 0); }
        sq.want = 0;
        esq_silence(&E);
        waves_own();
        sq_demo();
        ld.on = 0;
        full = 1;
        say("THE OWN WAVES AND SONG");
        return 0;
    }
    if (p[0] == HB_FILE_BEGIN) {
        uint32_t size, kind;
        if (n < 9u) return 3;
        size = rd32(p + 1);
        kind = rd32(p + 5) == PACK_ARG ? LD_PACK : size == SQ_MEM + 512u || size == SQ_MEM + 512u + SQ_BANK ? LD_SNG : 0u;
        if (!kind) {                            /* SysEx: into rx */
            if (size > sizeof rx) return 3;
            ld_drop();
            rx_size = size;
            return 0;
        }
        if (kind == LD_PACK ? size < 12u : wav_len + SQ_MEM + 512u > POOL) return kind == LD_PACK ? 3 : 7;
        ld_drop();
        ld.on = 1;                              /* render() keeps out from here on */
        if (sq.playing) { esq_direct(&E, 1); sq_stop(); esq_direct(&E, 0); }
        sq.want = 0;
        esq_silence(&E);
        ld.kind = (uint8_t)kind;
        ld.size = size;
        ld.next = 0;
        ld.head = ld.dirty = ld.nrun = 0;
        ld.flags = 1;
        ld.t = H->ms();
        if (kind == LD_SNG) { sq.loaded = 0; sq_place(SQ_MEM); ld.dirty = 1; }
        full = 1;
        return 0;
    }
    if (p[0] == HB_FILE_DATA && ld.on) {
        uint32_t at = n >= 5u ? rd32(p + 1) : ~0u, len = n - 5u;
        int r;
        if (at > ld.size || len > ld.size - at) return 4;
        ld.t = H->ms();
        if (at + len <= ld.next) return 0;      /* (sent again: its answer was lost) */
        if (at != ld.next) return 8;
        if (ld.kind == LD_PACK && !ld.head && (r = ld_head(p + 5u, len)) != 0) { ld_drop(); full = 1; return r; }
        for (i = 0; i < len; i++) ld_put(at + i, p[5u + i]);
        ld.next = at + len;
        return 0;
    }
    if (p[0] == HB_FILE_DATA) {
        uint32_t at = n >= 5u ? rd32(p + 1) : ~0u;
        if (at > rx_size || n - 5u > rx_size - at) return 4;
        for (i = 0; i < n - 5u; i++) rx[at + i] = p[5u + i];
        return 0;
    }
    if (p[0] != HB_FILE_END) return 1;
    if (ld.on) {
        full = 1;
        if (ld.next != ld.size || (ld.kind == LD_PACK && !ld.head)) { ld_drop(); return 4; }
        if (ld.nrun) waves_in();
        if (ld.flags & 1u) {                    /* a song: the first there is, or the first sequence if it has none */
            sq.sel = 79;
            sq_sel_move(1);
            if (!sq_sel_ok(sq.sel)) { ld_drop(); return 2; }   /* nothing in it to play */
            sq.own = ld.kind == LD_PACK || ld.size > SQ_MEM + 512u;
            sq.loaded = 1;
        }
        ld.on = 0;
        if (ld.kind == LD_PACK && (ld.flags & 3u) == 3u) {
            if (sq_sel_ok(ld.what)) sq.sel = ld.what;
            sq.want = 1;
            if (set.page != PG_SEQ) page_to(PG_SEQ);
        }
        say(!(ld.flags & 1u) ? "WAVES IN" : ld.nrun ? "SONG AND WAVES IN" : "SEQUENCES IN: PLAY");
        H->log_u32(ld.flags & 1u ? "esq1: a sequencer file in, wave bytes" : "esq1: waves in, bytes", ld.nrun ? ld.wav : 0u);
        return 0;
    }
    if (rx_size < 6u + 2u * ESQ_PCB || rx[0] != 0xF0u || rx[1] != 0x0Fu || rx[2] != 0x02u || (rx[4] != 1u && rx[4] != 2u))
        return 2;                               /* not an ESQ-1 program dump */
    cnt = (rx_size - 6u) / (2u * ESQ_PCB);
    if (cnt > N_INT) cnt = N_INT;
    if (rx[4] == 1u || cnt == 1u) {             /* one program: the one in hand, to be saved where it should go */
        for (k = 0; k < ESQ_PCB; k++) set.pcb[k] = (uint8_t)((rx[5u + 2u * k] & 15u) | (rx[6u + 2u * k] & 15u) << 4);
        esq_unpack(set.pcb, &cur);
        edited();
        say("PROGRAM IN: SAVE KEEPS");
    } else {
        for (i = 0; i < cnt; i++)
            for (k = 0; k < ESQ_PCB; k++) {
                const uint8_t *q = rx + 5u + 2u * (i * ESQ_PCB + k);
                bank.pcb[i][k] = (uint8_t)((q[0] & 15u) | (q[1] & 15u) << 4);
            }
        bank_dirty = 1;
        load_prog(0);
        tracks_out();
    }
    full = 1;
    H->log_u32("esq1: programs in", cnt);
    return 0;
}

static int init(const hb_host_t *h)
{
    uint32_t i, nfir;
    const int16_t *fir = esq_fir_table(&nfir);
    H = h;
    for (i = 0; i < nfir && i < sizeof fir_ram / sizeof fir_ram[0]; i++) fir_ram[i] = fir[i];
    esq_init(&E, 0, nfir <= sizeof fir_ram / sizeof fir_ram[0] ? fir_ram : 0);
    ld.on = 0;
    waves_own();
    if (H->bank_load(&bank, sizeof bank) || bank.magic != BANK_MAGIC) {   /* INT as the ESQ-1 leaves the factory */
        for (i = 0; i < N_INT * ESQ_PCB; i++) bank.pcb[i / ESQ_PCB][i % ESQ_PCB] = ESQ_FACTORY[i / ESQ_PCB % ESQ_N_FACTORY][i % ESQ_PCB];
        bank.magic = BANK_MAGIC;
    }
    if (H->load(&set, sizeof set) || set.magic != SET_MAGIC || set.prog >= N_PROG || set.page >= N_PAGES) {
        set.magic = SET_MAGIC;
        set.prog = 0;
        set.page = PG_PROG;
        set.oct = 2;
        set.tune = 64;
        set.bend = 2;
        set.xctrl = 2;
        set.vel = 0;
        set.edited = 0;
        set.multi = 0;
        for (i = 0; i < ESQ_PARTS; i++) {       /* a band to start with: track n on channel n */
            static const uint8_t BAND[ESQ_PARTS] = {0, 20, 10, 12, 30, 33, 25, 36};   /* -, BASS, STRING, BRASS, PAD, BELLS, LEAD, KICK */
            set.trk[i].prog = (uint8_t)(N_INT + BAND[i]);
            set.trk[i].ch = (uint8_t)i;
            set.trk[i].mix = 63;
        }
        for (i = 0; i < ESQ_PCB; i++) set.pcb[i] = prog_pcb(0)[i];
    }
    if (set.oct > 5u) set.oct = 2;
    for (i = 0; i < ESQ_PARTS; i++) {
        if (set.trk[i].prog >= N_PROG) set.trk[i].prog = 0;
        set.trk[i].ch &= 15u;
        if (set.trk[i].mix > 63u) set.trk[i].mix = 63;
    }
    if (set.edited) esq_unpack(set.pcb, &cur);
    else esq_unpack(prog_pcb(set.prog), &cur);
    cursor = compare = dirty = bank_dirty = noted = 0;
    sq.playing = sq.want = sq.restore = 0;
    sq_demo();
    drawn_page = drawn_prog = drawn_state = ~0u;
    to_engine();
    master_out();
    tracks_out();
    if (HB_HOST_HAS(H, key_base)) H->key_base(key_note(0));
    H->log(!esq_rom_is_real() ? "esq1: ESQ-1, the stand-in waves" : esq_wave_count(&E) > 32u ? "esq1: SQ-80's wave ROMs, 75 waves"
           : "esq1: ESQ-1, the wave ROMs");
    return 0;
}
static void release(void) { esq_all_off(&E); }

#ifndef HB_F_DRAW_MIDI
#define HB_F_DRAW_MIDI 128u                      /* (a fm1-dock before 1.2.1: it does nothing there) */
#endif
HB_DESC = {HB_ABI, "ESQ-1", init, release, note, cc, render, ui, draw, 0, 0, HB_F_SCREEN | HB_F_PANEL | HB_F_DATA | HB_F_DRAW_MIDI, midi, data};
