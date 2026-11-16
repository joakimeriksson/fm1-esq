/* SPDX-License-Identifier: GPL-3.0-only */
/* The engine on this computer: a bank, a program and a list of timed events in, a 16-bit stereo WAV out.
 *
 *   esq_host BANK PROG OUT.wav EVENT...
 *
 * BANK: programs of 102 bytes one after another (build/factory.bin), or ESQ-1 SysEx (a .syx of one or all
 * programs). PROG: its number in the bank, from 0. EVENT, the time in milliseconds first:
 *   MS:on:KEY:VEL   MS:off:KEY   MS:cc:NUM:VAL (1 wheel, 4 pedal, 2 xctrl, 64 sustain)   MS:bend:VAL (-8192..8191)
 *   MS:press:VAL (channel)   MS:kpress:KEY:VAL   MS:prog:N   MS:end
 *   MS:part:N       the events after it are for part N (0..7, the ESQ-1's tracks; cc 7 is a part's level and
 *                   prog its program: part 0's with the ones it layers and splits with, another's alone)
 *   MS:tprog:N      a track's program: N alone on the part, part 0 too (no split, no layer)
 * in order of time; the render stops at the end event (or two seconds after the last one).
 * An argument @FILE stands for the events in FILE, one a line or with blanks between them.
 * With ESQ_HOST_RAW=1 in the environment the output is raw int16 frames with no header; ESQ_HOST_BLOCK=N renders
 * N frames a call (256, the FM-1's block, if not given).
 *
 *   esq_host --repack BANK OUT.bin      every program through esq_unpack and esq_pack (tests/check.py) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "esq_engine.h"

static uint8_t bank[128 * ESQ_PCB];
static uint32_t n_progs;
static esq_t e;

static void load_bank(const char *path)
{
    static uint8_t raw[1 << 20];
    FILE *f = fopen(path, "rb");
    size_t n, i = 0, o = 0;
    if (!f) { fprintf(stderr, "esq_host: no %s\n", path); exit(1); }
    n = fread(raw, 1, sizeof raw, f);
    fclose(f);
    if (n && raw[0] != 0xF0) {
        if (n > sizeof bank) n = sizeof bank;
        memcpy(bank, raw, n);
        n_progs = (uint32_t)(n / ESQ_PCB);
        return;
    }
    while (i + 5 < n) {                             /* F0 0F 02 0n 01|02, nybbles (low first), F7 */
        if (raw[i] == 0xF0 && raw[i + 1] == 0x0F && raw[i + 2] == 0x02 && (raw[i + 4] == 1 || raw[i + 4] == 2)) {
            for (i += 5; i + 1 < n && raw[i] != 0xF7 && o < sizeof bank; i += 2)
                bank[o++] = (uint8_t)((raw[i] & 15) | (raw[i + 1] & 15) << 4);
        } else
            i++;
    }
    n_progs = (uint32_t)(o / ESQ_PCB);
}

static void load_prog(uint32_t n)                   /* the program, and the ones it layers and splits with */
{
    esq_prog_t p, q;
    esq_unpack(bank + (n % n_progs) * ESQ_PCB, &p);
    esq_set_prog(&e, ESQ_SLOT_MAIN, &p);
    esq_unpack(bank + (p.layer_prog % n_progs) * ESQ_PCB, &q);
    esq_set_prog(&e, ESQ_SLOT_LAYER, &q);
    esq_unpack(bank + (p.split_prog % n_progs) * ESQ_PCB, &q);
    esq_set_prog(&e, ESQ_SLOT_SPLIT, &q);
    esq_unpack(bank + (p.sl_prog % n_progs) * ESQ_PCB, &q);
    esq_set_prog(&e, ESQ_SLOT_SPLIT_LAYER, &q);
}

static void part_prog(uint32_t part, uint32_t n, int alone)
{
    esq_prog_t p;
    if (!part && !alone) { load_prog(n); return; }
    esq_unpack(bank + (n % n_progs) * ESQ_PCB, &p);
    p.split_on = p.layer_on = p.sl_on = 0;
    esq_set_prog(&e, ESQ_SLOT_PART(part), &p);
}

static void put32(FILE *f, uint32_t v) { fputc(v & 255, f); fputc(v >> 8 & 255, f); fputc(v >> 16 & 255, f); fputc(v >> 24, f); }

int main(int argc, char **argv)
{
    FILE *f;
    int raw = getenv("ESQ_HOST_RAW") != 0, a;
    uint32_t frames = 0, total = 0, part = 0;
    static int32_t blk[2 * 256];
    uint32_t block = getenv("ESQ_HOST_BLOCK") ? (uint32_t)atoi(getenv("ESQ_HOST_BLOCK")) : 256u;
    if (argc == 4 && !strcmp(argv[1], "--repack")) {    /* every program through esq_unpack and esq_pack */
        esq_prog_t p;
        uint32_t i;
        load_bank(argv[2]);
        f = fopen(argv[3], "wb");
        if (!f) return 1;
        for (i = 0; i < n_progs; i++) {
            uint8_t b[ESQ_PCB];
            memset(b, 0, sizeof b);
            esq_unpack(bank + i * ESQ_PCB, &p);
            esq_pack(&p, b);
            fwrite(b, 1, ESQ_PCB, f);
        }
        fclose(f);
        return 0;
    }
    if (argc < 4) { fprintf(stderr, "esq_host BANK PROG OUT.wav EVENT...\n"); return 2; }
    for (a = 4; a < argc; a++)                      /* @FILE: its events in the arguments' place */
        if (argv[a][0] == '@') {
            static char *list[1 << 20];
            char *txt, *w;
            long n;
            int k = 0, i;
            f = fopen(argv[a] + 1, "rb");
            if (!f) { fprintf(stderr, "esq_host: no %s\n", argv[a] + 1); return 1; }
            fseek(f, 0, SEEK_END); n = ftell(f); fseek(f, 0, SEEK_SET);
            txt = malloc((size_t)n + 1);
            if (!txt || fread(txt, 1, (size_t)n, f) != (size_t)n) return 1;
            txt[n] = 0;
            fclose(f);
            for (i = 0; i < a; i++) list[k++] = argv[i];
            for (w = strtok(txt, " \t\r\n"); w && k < (1 << 20) - argc; w = strtok(0, " \t\r\n")) list[k++] = w;
            for (i = a + 1; i < argc; i++) list[k++] = argv[i];
            argv = list;
            argc = k;
            break;
        }
    if (block < 1u || block > 256u) block = 256u;
    load_bank(argv[1]);
    if (!n_progs) { fprintf(stderr, "esq_host: no programs in %s\n", argv[1]); return 1; }
    esq_init(&e, 0, 0);
    load_prog((uint32_t)atoi(argv[2]));
    f = fopen(argv[3], "wb");
    if (!f) return 1;
    if (!raw) for (a = 0; a < 44; a++) fputc(0, f);
    for (a = 4; a <= argc; a++) {
        char kind[16] = "end";
        long ms = 0, x = 0, y = 0;
        uint32_t until;
        if (a < argc) {
            if (sscanf(argv[a], "%ld:%15[a-z]:%ld:%ld", &ms, kind, &x, &y) < 2) { fprintf(stderr, "esq_host: %s?\n", argv[a]); return 2; }
            until = (uint32_t)((long long)ms * 44100 / 1000);
        } else
            until = frames + 2 * 44100;             /* no end given: two seconds more */
        while (frames < until) {
            uint32_t n = until - frames > block ? block : until - frames, i;
            memset(blk, 0, sizeof blk);
            esq_render(&e, blk, n);
            for (i = 0; i < 2 * n; i++) {
                int32_t v = blk[i] > 32767 ? 32767 : blk[i] < -32767 ? -32767 : blk[i];
                fputc(v & 255, f);
                fputc(v >> 8 & 255, f);
            }
            frames += n;
            total += n;
        }
        if (a == argc || !strcmp(kind, "end")) break;
        if (!strcmp(kind, "on")) esq_note_on(&e, part, (uint32_t)x, (uint32_t)y);
        else if (!strcmp(kind, "off")) esq_note_off(&e, part, (uint32_t)x);
        else if (!strcmp(kind, "bend")) esq_bend(&e, part, (int32_t)x);
        else if (!strcmp(kind, "press")) esq_pressure(&e, part, -1, (uint32_t)x);
        else if (!strcmp(kind, "kpress")) esq_pressure(&e, part, (int32_t)x, (uint32_t)y);
        else if (!strcmp(kind, "prog")) part_prog(part, (uint32_t)x, 0);
        else if (!strcmp(kind, "tprog")) part_prog(part, (uint32_t)x, 1);
        else if (!strcmp(kind, "part")) part = (uint32_t)x & (ESQ_PARTS - 1u);
        else if (!strcmp(kind, "cc")) {
            if (x == 1) esq_ctrl(&e, part, ESQ_CTL_WHEEL, (uint32_t)y);
            else if (x == 4) esq_ctrl(&e, part, ESQ_CTL_PEDAL, (uint32_t)y);
            else if (x == 2) esq_ctrl(&e, part, ESQ_CTL_XCTRL, (uint32_t)y);
            else if (x == 7) esq_ctrl(&e, part, ESQ_CTL_VOLUME, (uint32_t)y);
            else if (x == 64) esq_ctrl(&e, part, ESQ_CTL_SUSTAIN, (uint32_t)y);
            else if (x == 123) esq_ctrl(&e, part, ESQ_CTL_NOTES_OFF, 0);
        } else { fprintf(stderr, "esq_host: %s?\n", argv[a]); return 2; }
        esq_render(&e, blk, 0);                     /* (taken in at once: a tick of a song has many events) */
    }
    if (!raw) {
        fseek(f, 0, SEEK_SET);
        fwrite("RIFF", 1, 4, f); put32(f, 36 + total * 4); fwrite("WAVEfmt ", 1, 8, f); put32(f, 16);
        put32(f, 1 | 2 << 16); put32(f, 44100); put32(f, 44100 * 4); put32(f, 4 | 16 << 16);
        fwrite("data", 1, 4, f); put32(f, total * 4);
    }
    fclose(f);
    return 0;
}
