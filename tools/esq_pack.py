#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""A pack for the module (esq1/esq_module.c, "ESQP"): the wave tables a song plays, and the song.

    tools/esq_pack.py OUT.esqp [--rom DIR] [SONGS.sqpack | SONGS.sng --bank BANK.bnk] [--song N] [--play]
                      [--waves song|rom1|all|none]
    tools/esq_pack.py --list SONGS.sqpack        its songs, and the wave bytes each wants

The module on an FM-1 has 220 KiB for the waves and the sequencer together, and the SQ-80's ROMs are 256: a
pack holds the pages of the ROMs that the song's programs read (every table of every wave its tracks' programs
name), and of the sequencer's memory the song's own sequences. --waves: song (the default: the ESQ-1's ROM whole
when there is room beside what the song wants, so that the keys play any program), rom1 (the ESQ-1's ROM alone,
no song needed: real waves for the keys), all (what fits is not checked), none (the song alone).
The ROMs are rom/'s (tools/fetch_sq80.py; 2202.bin is the ESQ-1's, as are esq1wavlo.bin + esq1wavhi.bin).

    0  "ESQP", 1
    5  flags: 1 a song follows the waves, 2 it plays at once
    6  what plays: a song 0..19, a sequence 20..79
    7  n, the runs of pages
    8  the sequencer's memory's bytes (4, little endian)
   12  n times: the ROM 0..3, its first page, the pages (2)
       the runs' bytes as the ROMs have them; the memory, its 512 bytes, the bank's 4080

docs/esq1pack.js in fm1-dock is this file in JavaScript: tests/check.py holds the two to the same bytes."""
import struct, sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import esq_data as D

ROOT = Path(__file__).resolve().parent.parent
POOL = 220 * 1024                                   # esq_module.c's
OWN_SONG = 4096                                     # (its own song has to fit beside the waves too)
RAW = [(pg, wsr) for pg, wsr, _n in D.RAW] + [(r[0], r[1]) for r in D.SQ80_RAW]
ZONES = D.ZONES + D.SQ80_ZONES
SNG, BANK, PCB = 65536 + 512, 4080, 102


def roms(d):
    """the four ROMs' bytes (None where there is none)"""
    d = Path(d)
    out = [(d / f"{2202 + i}.bin").read_bytes() if (d / f"{2202 + i}.bin").is_file() else None for i in range(4)]
    if out[0] is None and (d / "esq1wavlo.bin").is_file() and (d / "esq1wavhi.bin").is_file():
        out[0] = (d / "esq1wavlo.bin").read_bytes() + (d / "esq1wavhi.bin").read_bytes()
    return out


def raw_pages(i):
    """(ROM, first page, pages) of raw table i"""
    pg, wsr = RAW[i]
    return wsr >> 6, pg, 1 << ((wsr >> 3) & 7)


def program_pages(pcb):
    """the (ROM, page) a program's three oscillators can read: every zone of their waves"""
    out = set()
    for o in range(3):
        w = pcb[58 + 10 * o + 5]
        for r in set(ZONES[w] if w < len(ZONES) else ZONES[0]):
            rom, pg, n = raw_pages(r)
            out.update((rom, p) for p in range(pg, pg + n))
    return out


def ptr(sng, i):
    return sng[65536 + 0x39 + 2 * i] << 8 | sng[65536 + 0x3A + 2 * i]


def length(sng, p):
    return sng[p] << 8 | sng[p + 1] if p + 1 < 65536 else 0


def songs(sng):
    return [n for n in range(20) if sng[65536 + 0x115 + n] != 0xFF and length(sng, ptr(sng, 60 + n)) >= 10]


def sequences(sng):
    return [n for n in range(60) if sng[65536 + 0xD9 + n] != 0xFF and length(sng, ptr(sng, n)) > 34]


def song_name(sng, n):
    return sng[65536 + 0x129 + 6 * n:65536 + 0x12F + 6 * n].decode("latin-1").strip()


def song_sequences(sng, what):
    """the sequences song `what` plays (what 20..79: that sequence alone)"""
    if what >= 20:
        return [what - 20]
    p = ptr(sng, 60 + what)
    ok = set(sequences(sng))
    return sorted({sng[q] for q in range(p + 6, min(p + length(sng, p) - 1, 65533), 3)} & ok)


def song_programs(sng, what):
    """the programs its tracks name"""
    out = set()
    for s in song_sequences(sng, what):
        p = ptr(sng, s)
        out.update(sng[p + 9 + 3 * t] for t in range(8) if sng[p + 9 + 3 * t] != 0xFF)
    return sorted(out)


def compact(sng, what):
    """(memory, the 512 bytes) with what `what` plays alone, from the memory's start"""
    keep = song_sequences(sng, what) + ([60 + what] if what < 20 else [])
    mem, hdr = bytearray(), bytearray(sng[65536:])
    for i in range(80):
        hdr[0xD9 + i] = 0xFF                        # (60 sequences' states, then 20 songs')
        hdr[0x39 + 2 * i] = hdr[0x3A + 2 * i] = 0
    for i in keep:
        p = ptr(sng, i)
        hdr[0x39 + 2 * i], hdr[0x3A + 2 * i] = len(mem) >> 8, len(mem) & 255
        hdr[0xD9 + i] = sng[65536 + 0xD9 + i]
        mem += sng[p:p + length(sng, p)]
    return bytes(mem), bytes(hdr)


def runs(pages):
    """a set of (ROM, page) as runs (ROM, first page, pages), in order"""
    out = []
    for rom, pg in sorted(pages):
        if out and out[-1][0] == rom and out[-1][1] + out[-1][2] == pg:
            out[-1][2] += 1
        else:
            out.append([rom, pg, 1])
    return [tuple(r) for r in out]


def song_pages(sng, bank, what):
    """((ROM, page) the song wants, 1 if a track names a program outside the bank: one of the module's own)"""
    pages, other = set(), 0
    for prog in song_programs(sng, what):
        if prog < 40:
            pages |= program_pages(bank[prog * PCB:(prog + 1) * PCB])
        else:
            other = 1
    return pages, other


def build(rom, sng=None, bank=None, what=0, play=False, waves="song"):
    """-> (the pack, notes for whoever reads). rom: roms()'s; sng: 66048 bytes, bank: 4080"""
    notes, pages, mem, hdr = [], set(), b"", b""
    if sng is not None:
        mem, hdr = compact(sng, what)
    room = (POOL - 512 - max(len(mem), OWN_SONG)) // 256
    whole = {(0, p) for p in range(256)}
    if waves == "rom1":
        pages = whole
    elif waves == "all":
        pages = {(r, p) for r in range(4) for p in range(256)}
    elif waves == "song" and sng is not None:
        pages, other = song_pages(sng, bank, what)
        if other or len(pages | whole) <= room:
            pages |= whole                          # the ESQ-1's ROM whole: the keys play any program
        if len(pages) > room:                       # more than there is room for: the last tables stay out
            left = sorted(pages)[room:]
            pages -= set(left)
            notes.append(f"{len(left) * 256} bytes of waves do not fit: ROM {left[0][0] + 1} from page {left[0][1]} on is left out")
    missing = sorted({r for r, _p in pages if rom[r] is None})
    if missing:
        notes.append("no ROM " + ", ".join(str(r + 1) for r in missing) + ": its waves are silent")
        pages = {(r, p) for r, p in pages if rom[r] is not None}
    rr = runs(pages)
    if len(rr) > 60:
        raise SystemExit(f"esq_pack: {len(rr)} runs of pages, the module takes 60")
    flags = (1 if sng is not None else 0) | (2 if play and sng is not None else 0)
    out = bytearray(b"ESQP" + bytes([1, flags, what, len(rr)]) + struct.pack("<I", len(mem)))
    for r, pg, n in rr:
        out += bytes([r, pg]) + struct.pack("<H", n)
    for r, pg, n in rr:
        out += rom[r][pg * 256:(pg + n) * 256]
    if sng is not None:
        out += mem + hdr + bytes(bank)
    return bytes(out), notes


def read_song(path, bank=None):
    d = Path(path).read_bytes()
    if len(d) == SNG + BANK:
        return d[:SNG], d[SNG:]
    if len(d) != SNG:
        raise SystemExit(f"esq_pack: {path} is {len(d)} bytes, not a .sng's {SNG} or a .sqpack's {SNG + BANK}")
    if bank is None:
        raise SystemExit("esq_pack: a .sng wants its bank (--bank FILE.bnk)")
    b = Path(bank).read_bytes()
    if len(b) != BANK:
        raise SystemExit(f"esq_pack: {bank} is {len(b)} bytes, not a bank's {BANK}")
    return d, b


def main():
    a = sys.argv[1:]
    opt = lambda k, d=None: a[a.index(k) + 1] if k in a else d
    files = [v for i, v in enumerate(a) if not v.startswith("--") and (i == 0 or a[i - 1] not in ("--rom", "--bank", "--song", "--waves"))]
    rom = roms(opt("--rom", ROOT / "rom"))
    if "--list" in a:
        sng, bank = read_song(files[0], opt("--bank"))
        for n in songs(sng):
            pages, _o = song_pages(sng, bank, n)
            mem, _h = compact(sng, n)
            print(f"{n:2d} {song_name(sng, n):6s}  waves {len(pages) * 256 // 1024:3d} KiB "
                  f"({len({p for p in pages if p[0]}) * 256 // 1024} of them the SQ-80's), its sequences {len(mem)} bytes")
        return
    if not files:
        raise SystemExit(__doc__)
    sng = bank = None
    if len(files) > 1:
        sng, bank = read_song(files[1], opt("--bank"))
    what = int(opt("--song", songs(sng)[0] if sng is not None and songs(sng) else 0))
    d, notes = build(rom, sng, bank, what, "--play" in a, opt("--waves", "song" if sng is not None else "rom1"))
    Path(files[0]).write_bytes(d)
    print(f"{files[0]}: {len(d)} bytes" + (f", song {what} {song_name(sng, what)}" if sng is not None and what < 20 else ""))
    for n in notes:
        print("  " + n)


if __name__ == "__main__":
    main()
