#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""The module's own demo song, in the ESQ-1's sequencer format (tools/sq80_song.py has it): Scott Joplin's
"The Entertainer" (1902, in the public domain), its introduction and first strain, arranged here for the
sequencer's tracks and the built-in programs: piano, bass, a second voice the second time round, and drums.

    tools/make_demo.py        writes esq1/esq_demo.h (the module starts with it) and build/demo/entertainer.sng

The notes are written out below as the piece goes; the arrangement (the bass line, the drums, the doubling) is
this port's."""
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
S = 6                                               # clocks a sixteenth (24 a quarter note)
BAR = 8 * S                                         # the piece's 2/4 bar; the sequencer counts 4/4 ones
BPM = 84
ROM = 40                                            # program numbers from 40 are the built-in ones
PIANO, MARIMB, BASS, KICK, SNARE, HIHAT = ROM + 1, ROM + 5, ROM + 20, ROM + 36, ROM + 37, ROM + 38
T_MEL, T_CHD, T_BAS, T_KIK, T_SNR, T_HAT, T_TWO = range(7)
TRACKS = {T_MEL: (PIANO, 63), T_CHD: (PIANO, 46), T_BAS: (BASS, 58), T_KIK: (KICK, 60), T_SNR: (SNARE, 40),
          T_HAT: (HIHAT, 26), T_TWO: (MARIMB, 44)}
NOTE = {"C": 0, "D": 2, "E": 4, "F": 5, "G": 7, "A": 9, "B": 11}


def key(n):
    """'C4' is MIDI 60"""
    return NOTE[n[0]] + (1 if "#" in n else 0) + 12 * (int(n[-1]) + 1)


class Seq:
    def __init__(self, bars):
        self.ev, self.total = [], bars * BAR

    def note(self, trk, at, name, length, vel=96, up=0):
        """a note of `length` sixteenths at sixteenth `at` (it ends a little before the next)"""
        self.ev.append((at * S, trk, key(name) + up, vel, max(1, min(127, length * S - 1))))

    def line(self, trk, at, notes, vel=96, up=0):
        """notes one after another from sixteenth `at`: 'E4:1 C5:2 -:1' (a - rests)"""
        for w in notes.split():
            n, ln = w.split(":")
            if n != "-":
                self.note(trk, at, n, int(ln), vel, up)
            at += int(ln)
        return at

    def data(self):
        out, t = bytearray(), 0
        for tick in sorted({e[0] for e in self.ev}):
            while tick > t:
                w = min(tick - t, 255)
                out += bytes([0xF5, w])
                t += w
            for _, trk, k, vel, dur in sorted(e for e in self.ev if e[0] == tick):
                out += bytes([k - 21, (vel // 4) << 3 | trk, 0x80 | dur])
        while self.total > t:
            w = min(self.total - t, 255)
            out += bytes([0xF5, w])
            t += w
        return bytes(out) + b"\xF3"


# ---- the piece. A bar is eight sixteenths; the right hand as Joplin has it (the upper notes of his octaves)
INTRO = ["D6:1 E6:1 C6:1 A5:2 B5:1 G5:2", "D5:1 E5:1 C5:1 A4:2 B4:1 G4:2", "D4:1 E4:1 C4:1 A3:2 B3:1 A3:1 G#3:1"]
A = ["E4:1 C5:2 E4:1 C5:2 E4:1 C5:5",                # 1 (its last note goes on into the next bar)
     "-:1 C5:1 D5:1 D#5:1",                          # 2 (the rest of it)
     "E5:1 C5:1 D5:1 E5:2 B4:1 D5:2",                # 3
     "C5:6 D4:1 D#4:1",                              # 4
     "E4:1 C5:2 E4:1 C5:2 E4:1 C5:5",                # 5
     "-:2 A4:1 G4:1",                                # 6
     "F#4:1 A4:1 C5:1 E5:2 D5:1 C5:1 A4:1",          # 7
     "D5:6 D4:1 D#4:1",                              # 8
     "E4:1 C5:2 E4:1 C5:2 E4:1 C5:5",                # 9
     "-:1 C5:1 D5:1 D#5:1",                          # 10
     "E5:1 C5:1 D5:1 E5:2 B4:1 D5:2",                # 11
     "C5:6 C5:1 D5:1",                               # 12
     "E5:1 C5:1 D5:1 E5:2 C5:1 D5:1 C5:1",           # 13
     "E5:1 C5:1 D5:1 E5:2 C5:1 D5:1 C5:1",           # 14
     "E5:1 C5:1 D5:1 E5:2 B4:1 D5:2",                # 15
     "C5:6 D4:1 D#4:1"]                              # 16 (the first time: the way back in)
# the left hand: a bass note and a chord on each of the bar's two beats (this port's voicings)
CHORD = {"C": ("G3", "C4", "E4"), "G7": ("F3", "G3", "B3"), "D7": ("F#3", "A3", "C4"), "F": ("A3", "C4", "F4"),
         "C7": ("G3", "A#3", "E4")}
HARM = [("C", "C"), ("C", "C"), ("C", "G7"), ("C", "C"), ("C", "C"), ("C", "C"), ("D7", "D7"), ("G7", "G7"),
        ("C", "C"), ("C", "C"), ("C", "G7"), ("C", "C7"), ("F", "F"), ("C", "C"), ("C", "G7"), ("C", "C")]
BASSES = [("C3", "G2"), ("C3", "G2"), ("C3", "G2"), ("C3", "G2"), ("C3", "G2"), ("C3", "E3"), ("D3", "A2"), ("G2", "D3"),
          ("C3", "G2"), ("C3", "G2"), ("C3", "G2"), ("C3", "A#2"), ("F2", "C3"), ("G2", "G2"), ("G2", "G2"), ("C3", "G2")]


def intro():
    s = Seq(4)
    for b, notes in enumerate(INTRO):
        s.line(T_MEL, 8 * b, notes, 104)
        s.line(T_CHD, 8 * b, notes, 84, -12)        # the left hand an octave under it
    s.note(T_MEL, 24, "G3", 2, 104)
    s.note(T_CHD, 24, "G2", 2, 90)
    for n in ("G4", "B4", "D5", "F5"):              # the chord that waits for the tune
        s.note(T_MEL, 28, n, 2, 92)
    s.note(T_BAS, 28, "G2", 2, 100)
    s.note(T_SNR, 28, "C3", 1, 90)
    s.line(T_MEL, 30, "D4:1 D#4:1", 100)
    s.line(T_SNR, 30, "C3:1 C3:1", 70)
    return s


def strain(second):
    s = Seq(18 if second else 16)
    at = 0
    for b, notes in enumerate(A):
        if second and b == 15:
            notes = "C5:4"
        at2 = s.line(T_MEL, at, notes, 108 if second else 100)
        if second:
            s.line(T_TWO, at, notes, 84, 12)        # the marimba an octave above, the second time
        at = at2
    for b in range(16):
        last = second and b == 15
        for h in range(2):
            p = 8 * b + 4 * h
            if last and h:
                break
            s.note(T_BAS, p, BASSES[b][h], 2, 104 if h == 0 else 92)
            for n in CHORD[HARM[b][h]][0 if not second else 1:]:   # (two notes of it when the marimba plays)
                s.note(T_CHD, p + 2, n, 1, 74)
            s.note(T_KIK, p, "C2", 1, 112 if h == 0 else 96)
            s.note(T_SNR, p + 2, "C3", 1, 84)
            fill = b in (7, 15) and h == 1 and not last
            for q in range(4):                      # hi-hat: eighths, sixteenths the second time
                if second or q % 2 == 0:
                    s.note(T_HAT, p + q, "C4", 1, 76 if q % 2 == 0 else 44)
            if fill:                                # the snare into the next phrase
                for q in (1, 3):
                    s.note(T_SNR, p + q, "C3", 1, 64 + 16 * (q == 3))
    if second:                                      # the end: one chord, everybody
        for n in ("E5", "G5", "C6"):
            s.note(T_MEL, 124, n, 8, 112)
        for n in ("C4", "E4", "G4"):
            s.note(T_CHD, 124, n, 8, 96)
        s.note(T_TWO, 124, "C6", 6, 96)
        s.note(T_BAS, 124, "C2", 8, 112)
        s.note(T_KIK, 124, "C2", 1, 120)
        s.note(T_SNR, 124, "C3", 1, 108)
        s.note(T_HAT, 124, "C4", 1, 100)
    return s


def image():
    """the sequencer's 64 KiB and its 512 bytes: three sequences and a song of them"""
    mem, hdr = bytearray(65536), bytearray(512)
    hdr[0xD9:0xD9 + 80] = b"\xFF" * 80
    at, places = 0, []
    for n, s in enumerate((intro(), strain(False), strain(True))):
        trk = bytearray()
        for t in range(8):
            prog, mix = TRACKS.get(t, (0xFF, 63))
            trk += bytes([prog, 0x70 if t in TRACKS else 0x40, mix * 2])
        d = s.data()
        ln = 9 + len(trk) + len(d)
        mem[at:at + ln] = bytes([ln >> 8, ln & 255, 0, s.total // 96, n, 0, 0, 0x8A, BPM]) + trk + d
        places.append((n, at))
        at += ln
    song = bytes([0, 16, 0, 0, 60, 3, 0, 1, 0, 1, 1, 0, 2, 1, 0, 0xF3])
    mem[at:at + len(song)] = song
    places.append((60, at))
    at += len(song)
    for slot, p in places:
        hdr[0x39 + 2 * slot:0x3B + 2 * slot] = bytes([p >> 8, p & 255])
        hdr[0xD9 + slot] = 0
    hdr[0x129:0x12F] = b"ENTRTN"
    return bytes(mem), bytes(hdr), at, places


def main():
    mem, hdr, used, places = image()
    out = ROOT / "build/demo"
    out.mkdir(parents=True, exist_ok=True)
    (out / "entertainer.sng").write_bytes(mem + hdr)
    L = ["/* SPDX-License-Identifier: GPL-3.0-only */",
         "/* Generated by tools/make_demo.py: the module's own demo song, Scott Joplin's \"The Entertainer\" (1902, public",
         " * domain), its introduction and first strain in this port's arrangement, as the sequencer's memory. */",
         "#ifndef ESQ_DEMO_H", "#define ESQ_DEMO_H", "#include <stdint.h>", "",
         "#define ESQ_DEMO_NAME \"ENTRTN\"",
         "/* where its sequences and its song are: {the place's number (60: song 0), the offset in the memory} */",
         "static const uint16_t ESQ_DEMO_AT[][2] = {" + ", ".join(f"{{{s}, {p}}}" for s, p in places) + "};",
         f"static const uint8_t ESQ_DEMO_MEM[{used}] = {{"]
    for k in range(0, used, 24):
        L.append("    " + ",".join(str(v) for v in mem[k:min(k + 24, used)]) + ",")
    L += ["};", "", "#endif", ""]
    (ROOT / "esq1/esq_demo.h").write_text("\n".join(L))
    print(f"make_demo: esq1/esq_demo.h ({used} bytes of sequences), build/demo/entertainer.sng")


if __name__ == "__main__":
    main()
