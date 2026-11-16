/* SPDX-License-Identifier: GPL-3.0-only */
/* The module's own logic on this computer, with a host of stubs (tests/check.py builds and runs it):
 * the panel, MIDI, a SysEx file in, SAVE and what a restart finds again.
 *   module_test FACTORY.syx      (build/factory.syx: forty programs as an All Program Dump) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define HB_DESC const hb_module_t hb_test
static void test_text(const char *s);
#define ESQ_TEXT_HOOK test_text          /* every text the module draws, as a string */
#include "../esq1/esq_module.c"

static uint32_t now, n_text, bank_n, set_n;
static uint8_t flash_set[240], flash_bank[HB_BANK_MAX];
static char last_text[64][40];
static uint32_t h_ms(void) { return now; }
static uint32_t h_ticks(void) { return now * 24000u; }
static void h_log(const char *s) { (void)s; }
static void h_log_u32(const char *s, uint32_t v) { (void)s; (void)v; }
static void h_fill(int32_t x, int32_t y, int32_t w, int32_t hh, uint16_t c) { (void)x; (void)y; (void)w; (void)hh; (void)c; }
static void h_text(int32_t x, int32_t y, int32_t w, uint32_t big, const char *s, uint16_t fg, uint32_t c)
{
    (void)x; (void)y; (void)w; (void)big; (void)s; (void)fg; (void)c;
}
static void test_text(const char *s) { strncpy(last_text[n_text++ % 64], s, 39); }
static uint32_t lit;                            /* pixels that are not black in what was blitted */
static void h_blit(int32_t x, int32_t y, int32_t w, int32_t hh, const uint16_t *px)
{
    int32_t i;
    (void)x; (void)y;
    for (i = 0; i < w * hh; i++) lit += px[i] != 0;
}
static void h_led(uint32_t id, uint32_t on) { (void)id; (void)on; }
static uint32_t h_rand(void) { return 4; }
static int h_load(void *p, uint32_t n) { if (!set_n || n > set_n) return 1; memcpy(p, flash_set, n); return 0; }
static void h_save(const void *p, uint32_t n) { memcpy(flash_set, p, n); set_n = n; }
static void h_midi_send(uint32_t a, uint32_t b, uint32_t c) { (void)a; (void)b; (void)c; }
static uint32_t h_master(void) { return 4096; }
static int h_bank_load(void *p, uint32_t n) { if (!bank_n || n > bank_n) return 1; memcpy(p, flash_bank, n); return 0; }
static int h_bank_save(const void *p, uint32_t n) { if (n > sizeof flash_bank) return 1; memcpy(flash_bank, p, n); bank_n = n; return 0; }
static uint32_t key_base_note;
static void h_key_base(uint32_t n) { key_base_note = n; }
static hb_host_t host;

static int fails;
static void check(const char *what, int ok) { printf("%s %s\n", ok ? "ok  " : "FAIL", what); fails += !ok; }
static int shown(const char *s)                 /* was s among the texts drawn since the last clear */
{
    uint32_t i;
    for (i = 0; i < 64; i++) if (!strcmp(last_text[i], s)) return 1;
    return 0;
}
static void redraw(void) { memset(last_text, 0, sizeof last_text); hb_test.draw(1); }
static uint32_t level(uint32_t frames)          /* the peak of what the module renders */
{
    static int32_t blk[512];
    uint32_t pk = 0, i;
    while (frames) {
        uint32_t n = frames > 256u ? 256u : frames;
        memset(blk, 0, sizeof blk);
        hb_test.render(blk, n);
        for (i = 0; i < 2 * n; i++) if ((uint32_t)abs(blk[i]) > pk) pk = (uint32_t)abs(blk[i]);
        frames -= n;
    }
    return pk;
}
static uint32_t file_arg, file_cut;             /* BEGIN's arg; bytes at the end that never come (and no END) */
static void file_in(const uint8_t *d, uint32_t n, int *err)
{
    uint8_t f[5 + 256];
    uint32_t at;
    f[0] = HB_FILE_BEGIN; memcpy(f + 1, &n, 4); memcpy(f + 5, &file_arg, 4);
    *err = hb_test.data(f, 9);
    for (at = 0; at < n - file_cut && !*err; at += 256) {
        uint32_t k = n - at > 256u ? 256u : n - at;
        f[0] = HB_FILE_DATA; memcpy(f + 1, &at, 4); memcpy(f + 5, d + at, k);
        *err = hb_test.data(f, 5 + k);
    }
    f[0] = HB_FILE_END;
    if (!*err && !file_cut) *err = hb_test.data(f, 1);
}

int main(int argc, char **argv)
{
    static uint8_t syx[16384], one[6 + 204];
    uint32_t n, i;
    int err;
    FILE *fp = argc > 1 ? fopen(argv[1], "rb") : 0;
    if (!fp) { fprintf(stderr, "module_test FACTORY.syx\n"); return 2; }
    n = (uint32_t)fread(syx, 1, sizeof syx, fp);
    fclose(fp);
    host.abi = HB_ABI; host.size = sizeof host; host.ms = h_ms; host.ticks = h_ticks; host.log = h_log;
    host.log_u32 = h_log_u32; host.fill = h_fill; host.text = h_text; host.led = h_led; host.rand = h_rand;
    host.load = h_load; host.save = h_save; host.midi_send = h_midi_send; host.master = h_master;
    host.bank_load = h_bank_load; host.bank_save = h_bank_save;
    host.key_base = h_key_base;
    host.blit = h_blit;

    check("init; the keys start at F3", hb_test.init(&host) == 0 && hb_test.abi == HB_ABI && (hb_test.flags & HB_F_DATA) != 0u && key_base_note == 53u);
    redraw();
    check("the program page shows INT 01 and ten names, in lit segments", shown("INT 01") && shown("EPIANO") && shown("KOTO") && lit > 1500u);
    hb_test.ui(HB_EV_KEY_DOWN | 7u, 100);
    check("a key sounds", level(8000) > 500);
    hb_test.ui(HB_EV_KEY_UP | 7u, 0);
    level(44100 * 4);
    check("and ends", level(4000) == 0);
    hb_test.midi(0x90, 60, 100);
    check("a MIDI note sounds", level(8000) > 500);
    hb_test.midi(0xB0, 123, 0);
    level(44100 * 4);

    hb_test.ui(HB_EV_ENC | HB_ENC_PRESETS, 12);
    redraw();
    check("PRESETS +12 is INT 13, BRASS", shown("INT 13") && shown("BRASS"));
    hb_test.ui(HB_EV_ENC | HB_ENC_ALGORITHM, 4);
    redraw();
    check("ALGORITHM +4 on the program page is ROM 13", shown("ROM 13"));
    hb_test.ui(HB_EV_ENC | HB_ENC_PRESETS, -40);
    hb_test.ui(HB_EV_BTN_DOWN | HB_BTN_FX, 0);
    redraw();
    check("FX is the FILTER page with BRASS's FREQ 36", shown("FILTER") && shown("FREQ") && shown("36"));
    hb_test.ui(HB_EV_ENC | HB_ENC_KNOB1, 20);
    redraw();
    check("KNOB1 +20: FREQ 56, the program marked as edited", shown("56") && shown("INT 13 *"));
    hb_test.ui(HB_EV_BTN_DOWN | HB_BTN_REC, 0);
    redraw();
    check("REC compares: the number marked, no turning", shown("INT 13 ="));
    hb_test.ui(HB_EV_ENC | HB_ENC_KNOB1, 5);
    redraw();
    check("(a knob while comparing changes nothing)", shown("56") && !shown("61"));
    hb_test.ui(HB_EV_BTN_DOWN | HB_BTN_REC, 0);
    hb_test.ui(HB_EV_ENC | HB_ENC_SELECT, 5);
    hb_test.ui(HB_EV_ENC | HB_ENC_ALGORITHM, -3);
    redraw();
    check("SELECT to MOD 1's depth, ALGORITHM -3: +60", shown("+60"));
    hb_test.ui(HB_EV_BTN_DOWN | HB_BTN_ENV, 0);
    hb_test.ui(HB_EV_BTN_DOWN | HB_BTN_ENV, 0);
    redraw();
    check("ENV twice is ENV 2", shown("ENV 2") && shown("T1V"));
    hb_test.ui(HB_EV_BTN_DOWN | HB_BTN_SAVE, 0);
    now += 3000;
    redraw();
    check("SAVE writes INT and the settings when nothing sounds", bank_n && set_n && shown("INT SAVED"));

    hb_test.release();
    check("init again", hb_test.init(&host) == 0);
    hb_test.ui(HB_EV_BTN_DOWN | HB_BTN_FX, 0);
    redraw();
    check("the restart finds INT 13 as saved, FREQ 56", shown("INT 13") && shown("56") && shown("BRASS") && !shown("INT 13 *"));

    for (i = 0; i < 6 + 204; i++) one[i] = i < 5 ? syx[i] : i < 209 ? syx[5 + 204 * 5 + (i - 5)] : 0xF7;   /* program 6 of the dump */
    one[4] = 1;
    file_in(one, sizeof one, &err);
    redraw();
    check("a Single Program Dump becomes the program in hand", !err && shown("MARIMB") && shown("INT 13 *"));
    file_in(syx, n, &err);
    redraw();
    check("an All Program Dump replaces INT and selects INT 01", !err && shown("INT 01") && shown("EPIANO"));
    file_in((const uint8_t *)"not a dump at all, but long enough to be looked at: 0123456789 0123456789 0123456789 0123456789 "
            "0123456789 0123456789 0123456789 0123456789 0123456789 0123456789 0123456789 0123456789 0123456789 0123456789", 200, &err);
    check("another file is refused with the module's error 2", err == 2);
    hb_test.ui(HB_EV_ENC | HB_ENC_PRESETS, 12);
    hb_test.ui(HB_EV_BTN_DOWN | HB_BTN_FX, 0);
    redraw();
    check("the dump's INT 13 is BRASS with FREQ 36 again", shown("INT 13") && shown("36") && shown("BRASS"));

    /* ---- the tracks and MULTI */
    level(44100 * 4);
    hb_test.midi(0x91, 60, 100);
    check("OMNI: a note on channel 2 plays", level(8000) > 500);
    hb_test.midi(0x81, 60, 0);
    level(44100 * 4);
    hb_test.ui(HB_EV_BTN_DOWN | HB_BTN_SEQ, 0);
    redraw();
    check("SEQ is the sequencer's page, with the module's own song", shown("SEQUENCER") && shown("SONG") && shown("ENTRTN") && shown("PLAY STARTS"));
    hb_test.ui(HB_EV_BTN_DOWN | HB_BTN_SEQ, 0);
    redraw();
    check("SEQ again is the tracks' programs: track 1 the one in hand, track 2 BASS", shown("TRK PROG") && shown("TRACK 8") && shown("BRASS") && shown("BASS"));
    hb_test.ui(HB_EV_ENC | HB_ENC_KNOB2, -20);
    redraw();
    check("KNOB2 -20: track 2 plays ROM 01, EPIANO", shown("EPIANO"));
    hb_test.ui(HB_EV_BTN_DOWN | HB_BTN_SEQ, 0);
    hb_test.ui(HB_EV_BTN_DOWN | HB_BTN_SEQ, 0);
    hb_test.ui(HB_EV_ENC | HB_ENC_KNOB2, 8);
    redraw();
    check("SEQ twice more is the channels; KNOB2 +8: track 2 on channel 10", shown("TRK MIDI") && shown("10"));
    hb_test.ui(HB_EV_BTN_DOWN | HB_BTN_GLO, 0);
    hb_test.ui(HB_EV_BTN_DOWN | HB_BTN_GLO, 0);
    hb_test.ui(HB_EV_BTN_DOWN | HB_BTN_GLO, 0);
    hb_test.ui(HB_EV_ENC | HB_ENC_SELECT, 4);
    hb_test.ui(HB_EV_ENC | HB_ENC_ALGORITHM, 1);
    redraw();
    now += 3000;                                /* (the dump's INT SAVED has had its time on the bottom line) */
    redraw();
    check("MASTER's MIDI turns to MULTI", shown("MASTER") && shown("MULTI") && shown("VOICES 0  OCT 0  MULTI"));
    hb_test.midi(0x9F, 60, 100);
    check("MULTI: a note on channel 16 is nobody's", level(8000) == 0);
    hb_test.midi(0x99, 60, 100);
    check("one on channel 10 is track 2's", level(8000) > 500);
    hb_test.midi(0xB0, 123, 0);
    check("track 1's all notes off leaves it", level(8000) > 500);
    hb_test.midi(0xB9, 7, 0);
    level(4000);
    check("its own CC 7 at 0 silences it", level(8000) < 20);
    hb_test.midi(0xB9, 7, 127);
    check("and at 127 brings it back", level(8000) > 500);
    hb_test.midi(0xC9, N_INT + 36, 0);
    hb_test.ui(HB_EV_BTN_DOWN | HB_BTN_SEQ, 0);
    hb_test.ui(HB_EV_BTN_DOWN | HB_BTN_SEQ, 0);
    redraw();
    check("a program change on channel 10 gives track 2 KICK, track 1 keeps BRASS", shown("KICK") && shown("BRASS") && shown("INT 13"));
    hb_test.midi(0x89, 60, 0);
    now += 3000;
    level(44100 * 4);
    redraw();
    hb_test.release();
    check("init again", hb_test.init(&host) == 0);
    hb_test.midi(0x99, 60, 100);
    check("the restart is still MULTI with track 2 on channel 10", level(8000) > 500);
    hb_test.midi(0x89, 60, 0);

    /* ---- the sequencer: a file with one sequence (a bar at 240 BPM: a second) and a song that plays it twice */
    {
        static uint8_t sng[65536 + 512];
        static const uint8_t SEQ[] = {0x00, 40, 0, 1, 0, 0, 0, 0x8A, 240,
                                      12, 0x70, 0x7E, 0xFF, 0x40, 0x7E, 0xFF, 0x40, 0x7E, 0xFF, 0x40, 0x7E,
                                      0xFF, 0x40, 0x7E, 0xFF, 0x40, 0x7E, 0xFF, 0x40, 0x7E, 0xFF, 0x40, 0x7E,
                                      39, 31 << 3, 12, 24, 0xF5, 72, 0xF3};   /* C4 on track 1 for 12 clocks; 96 in all */
        static const uint8_t SONG[] = {0x00, 10, 0, 0, 60, 1, 0, 2, 0, 0xF3};  /* sequence 0, twice */
        uint8_t *h = sng + 65536;
        memcpy(sng, SEQ, sizeof SEQ);
        memcpy(sng + 0x100, SONG, sizeof SONG);
        memset(h + 0xD9, 0xFF, 60 + 20);
        h[0xD9] = 0;                            /* sequence 0 at 0 */
        h[0x115] = 0;                           /* song 0 at 0x100 */
        h[0x39 + 120] = 0x01;
        memcpy(h + 0x129, "TEST  ", 6);
        hb_test.midi(0xB0, 123, 0);
        hb_test.midi(0xB9, 123, 0);
        level(44100 * 4);
        hb_test.ui(HB_EV_BTN_DOWN | HB_BTN_PLAY, 0);
        i = level(44100);
        redraw();
        check("PLAY plays the module's own song (The Entertainer, at 84)", i > 500 && shown("ENTRTN") && shown("TMP=84") && shown("STEP=01.01"));
        level(44100 * 8);
        redraw();
        check("eight seconds on it is in its second step", shown("STEP=02.01") && level(4000) > 200);
        hb_test.ui(HB_EV_BTN_DOWN | HB_BTN_PLAY, 0);
        level(44100 * 4);
        check("PLAY stops it", level(4000) == 0);
        file_in(sng, sizeof sng, &err);
        redraw();
        check("a sequencer file is taken", !err && shown("SEQUENCES IN: PLAY"));
        hb_test.ui(HB_EV_BTN_DOWN | HB_BTN_PLAY, 0);
        i = level(4000);
        redraw();
        check("PLAY starts the song: its note sounds, the page shows the step, the sequence, the bar and the tempo",
              i > 500 && shown("SEQUENCER") && shown("TEST") && shown("STEP=01.01") && shown("SEQ=00") && shown("BAR=001") && shown("TMP=240"));
        level(18000);
        check("the note is over before the bar is", level(8000) < 20);
        level(44100 - 30000 + 2000);
        i = level(4000);
        redraw();
        check("the step's second time round", i > 500 && shown("STEP=01.02"));
        level(44100);
        redraw();
        check("the song ends by itself", shown("PLAY STARTS") && level(8000) == 0);
        hb_test.ui(HB_EV_KEY_DOWN | 7u, 100);
        check("and the keys play the panel's program again", level(8000) > 500);
        hb_test.ui(HB_EV_KEY_UP | 7u, 0);
        hb_test.ui(HB_EV_BTN_DOWN | HB_BTN_PLAY, 0);
        level(2000);
        hb_test.ui(HB_EV_BTN_DOWN | HB_BTN_PLAY, 0);
        level(44100 * 4);
        redraw();
        check("PLAY while it plays stops it", shown("PLAY STARTS") && level(4000) == 0);
        err = hb_test.data((const uint8_t *)"P\0", 2);
        i = level(4000);
        check("the frame P 0 from the computer plays song 0", !err && i > 500);
        err = hb_test.data((const uint8_t *)"S", 1);
        level(44100 * 4);
        check("and S stops it; P for a song that is not there is refused", !err && level(4000) == 0 && hb_test.data((const uint8_t *)"P\7", 2) == 2);
        {                                       /* a pack: the same file with a bank after it, whose program 12 is silent */
            static uint8_t pack[65536 + 512 + 4080];
            memcpy(pack, sng, sizeof sng);
            memcpy(pack + sizeof sng, flash_bank + 4, 4080);    /* (INT as saved: a bank of real programs) */
            memset(pack + sizeof sng + 12 * 102 + 6, 0, 96);    /* program 12: every level 0 */
            file_in(pack, sizeof pack, &err);
            hb_test.ui(HB_EV_BTN_DOWN | HB_BTN_PLAY, 0);
            i = level(8000);
            check("a .sqpack plays its own bank's program, not INT's", !err && i < 20);
            hb_test.ui(HB_EV_BTN_DOWN | HB_BTN_PLAY, 0);
            level(44100 * 2);
            file_in(sng, sizeof sng, &err);
        }
        {                                       /* packs ("ESQP"): wave tables, and a song with its bank */
            static uint8_t pk[12 + 4 + 65536 + 300 + 512 + 4080];
            static const uint8_t HEAD[16] = {'E', 'S', 'Q', 'P', 1, 0, 0, 1, 0, 0, 0, 0, /* a run: */ 0, 0, 0, 1};
            const int8_t *rom = esq_wave_rom();
            uint32_t k, loud;
            file_in(sng, sizeof sng, &err);
            redraw();                           /* (the panel's programs back after the sequencer's) */
            hb_test.ui(HB_EV_KEY_DOWN | 7u, 100);
            loud = level(8000);
            hb_test.ui(HB_EV_KEY_UP | 7u, 0);
            level(44100 * 3);
            file_arg = 0x50515345u;
            memcpy(pk, HEAD, 16);
            memset(pk + 16, 0x80, 65536);       /* the ESQ-1's ROM, every byte the middle */
            file_in(pk, 16 + 65536, &err);
            redraw();
            hb_test.ui(HB_EV_KEY_DOWN | 7u, 100);
            i = level(8000);
            hb_test.ui(HB_EV_KEY_UP | 7u, 0);
            level(44100);
            check("a pack of waves is taken, and the keys play them (these are silence)", !err && shown("WAVES IN") && loud > 500 && i < 20);
            hb_test.data((const uint8_t *)"P\0", 2);
            i = level(4000);
            hb_test.data((const uint8_t *)"S", 1);
            level(44100);
            check("the song there was is still there (and as silent)", i < 20);
            for (k = 0; k < 65536u; k++) pk[16 + k] = (uint8_t)(rom[k] + 128 ? rom[k] + 128 : 1);
            pk[5] = 3;                          /* a song too, played at once: the sequence and the song of before */
            pk[8] = 0x2C; pk[9] = 1;            /* 300 bytes of memory */
            memcpy(pk + 16 + 65536, sng, 300);
            memcpy(pk + 16 + 65536 + 300, sng + 65536, 512);
            memcpy(pk + 16 + 65536 + 812, flash_bank + 4, 4080);
            file_in(pk, sizeof pk, &err);
            i = level(4000);
            redraw();
            check("a pack with a song and the play flag plays at once, with its waves", !err && i > 500 && shown("TEST") && shown("STEP=01.01"));
            level(44100 * 3);
            hb_test.ui(HB_EV_KEY_DOWN | 7u, 100);
            i = level(8000);
            hb_test.ui(HB_EV_KEY_UP | 7u, 0);
            level(44100);
            check("and the keys sound as with the build's waves", i > loud - loud / 8u && i < loud + loud / 8u);
            pk[12] = 3; pk[13] = 0x40; pk[14] = 0x40; pk[15] = 0;   /* the same bytes as 64 pages of ROM 4: the ESQ-1's tables are not in it */
            pk[5] = 0; pk[8] = pk[9] = 0;
            file_in(pk, 16 + 0x4000, &err);
            hb_test.ui(HB_EV_KEY_DOWN | 7u, 100);
            i = level(8000);
            hb_test.ui(HB_EV_KEY_UP | 7u, 0);
            level(44100);
            check("a table the pack does not hold is silent", !err && i < 20);
            pk[12] = 0; pk[13] = 0; pk[14] = 0; pk[15] = 1;
            pk[5] = 1; pk[8] = 0x2C; pk[9] = 1; /* (with the song again) */
            file_cut = 20000;
            file_in(pk, sizeof pk, &err);
            hb_test.ui(HB_EV_KEY_DOWN | 7u, 100);
            i = level(8000);
            now += 5000;
            redraw();
            k = level(8000);
            hb_test.ui(HB_EV_KEY_UP | 7u, 0);
            level(44100);
            file_cut = 0;
            check("a pack that stops coming: silence while it comes, then the build's waves and its own song again",
                  !err && i == 0 && k > 500 && shown("THE FILE DID NOT COME"));
            now += 3000;
            redraw();
            hb_test.data((const uint8_t *)"P\0", 2);
            level(4000);
            redraw();
            check("(The Entertainer)", shown("ENTRTN"));
            hb_test.data((const uint8_t *)"S", 1);
            level(44100 * 3);
            pk[5] = 0; pk[8] = pk[9] = 0;
            pk[14] = 0; pk[15] = 1; pk[7] = 4;  /* four runs of 256 pages: more than there is room for */
            memcpy(pk + 16, pk + 12, 4); memcpy(pk + 20, pk + 12, 4); memcpy(pk + 24, pk + 12, 4);
            pk[16] = 1; pk[20] = 2; pk[24] = 3;
            {
                uint8_t f[5 + 256];
                uint32_t n = 28 + 4 * 65536, at = 0;
                f[0] = HB_FILE_BEGIN; memcpy(f + 1, &n, 4); memcpy(f + 5, &file_arg, 4);
                err = hb_test.data(f, 9);
                f[0] = HB_FILE_DATA; memcpy(f + 1, &at, 4); memcpy(f + 5, pk, 256);
                k = (uint32_t)hb_test.data(f, 5 + 256);
            }
            hb_test.ui(HB_EV_KEY_DOWN | 7u, 100);
            i = level(8000);
            hb_test.ui(HB_EV_KEY_UP | 7u, 0);
            level(44100);
            check("a pack too big for the pool is refused, and nothing is lost", !err && k == 7 && i > 500);
            memset(pk + 16, 0x80, 65536);       /* silent waves once more, then O: the module's own again */
            pk[7] = 1;
            file_in(pk, 16 + 65536, &err);
            k = (uint32_t)hb_test.data((const uint8_t *)"O", 1);
            hb_test.ui(HB_EV_KEY_DOWN | 7u, 100);
            i = level(8000);
            hb_test.ui(HB_EV_KEY_UP | 7u, 0);
            level(44100);
            check("the frame O brings the module's own waves back", !err && !k && i > 500);
            file_arg = 0;
            file_in(sng, sizeof sng, &err);
        }
        sng[0] = 0xFF;                          /* a sequence that says it is 65000 bytes of anything */
        memset(sng + 40, 0x27, 4000);
        file_in(sng, sizeof sng, &err);
        hb_test.ui(HB_EV_BTN_DOWN | HB_BTN_PLAY, 0);
        level(44100 * 3);
        hb_test.ui(HB_EV_BTN_DOWN | HB_BTN_PLAY, 0);
        level(44100);
        check("a file of nonsense is played or not, and harms nothing", !err || err == 2);
    }

    printf(fails ? "\n%d failed\n" : "\nall passed\n", fails);
    return fails != 0;
}
