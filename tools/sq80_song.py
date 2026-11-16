#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""An SQ-80 / ESQ-1 sequencer file (tools/sq80_disk.py's NAME.sng: the sequencer's 64 KiB and the 512 bytes kept
with it) as a list of its songs, as events for build/esq_host, or as a Standard MIDI File.

    tools/sq80_song.py FILE.sng                         the songs and sequences in it
    tools/sq80_song.py FILE.sng SONG --events OUT.txt   for esq_host BANK 0 OUT.wav @OUT.txt
    tools/sq80_song.py FILE.sng SONG --mid OUT.mid      track n on MIDI channel n (the module's MULTI)

SONG: a song's number from 0, or sN for sequence N alone. Nothing documents the format: this is what the
factory disks' files show, and every sequence in them comes out at its header's count of bars.

  the 512 bytes   0x39: 60 sequences' and 20 songs' places in the memory, 16 bits each (high byte first)
                  0xD9: 60 sequences' state (0xFF: empty), 0x115: 20 songs' (0xFF: empty), 0x129: their names
  a sequence      length (2), 0, bars, its number, 2 bytes, the time signature's byte, the tempo in BPM;
                  eight tracks of program (0xFF: none), status, MIX * 2; then events to 0xF3
  an event        KEY VEL<<3|TRACK DUR [WAIT]     KEY 0..87 (A0 up), VEL five bits, DUR in clocks (0: the key's
                                                  end comes as its own event); DUR's top bit: no WAIT follows
                  KEY+0x58 0x80|TRACK VALUE       key pressure         KEY+0x58 TRACK    the key's end
                  0xB0|TRACK VALUE                the pitch wheel (64: the middle)
                  0xC0|TRACK VALUE                the mod wheel
                  0xF5 WAIT   clocks to the next event (24 a quarter note)      0xF1 a b    (skipped)
  a song          length (2), 0, 0, its number + 60, steps; a step: sequence, repeats, transpose (semitones)"""
import struct, sys
from pathlib import Path

PPQ = 24


class Song:
    def __init__(self, path):
        d = Path(path).read_bytes()
        if len(d) != 65536 + 512:
            raise SystemExit(f"{path}: not 64 KiB and 512 bytes (tools/sq80_disk.py --out writes them)")
        self.mem, self.hdr = d[:65536], d[65536:]
        self.ptr = [self.hdr[0x39 + 2 * i] << 8 | self.hdr[0x3A + 2 * i] for i in range(80)]
        self.seqs = [i for i in range(60) if self.hdr[0xD9 + i] != 0xFF]
        self.songs = [i for i in range(20) if self.hdr[0x115 + i] != 0xFF]

    def song_name(self, n):
        return self.hdr[0x129 + 6 * n:0x12F + 6 * n].decode("latin-1").strip()

    def steps(self, n):
        m, p = self.mem, self.ptr[60 + n]
        ln = m[p] << 8 | m[p + 1]
        return [(m[q], m[q + 1], m[q + 2] - 256 * (m[q + 2] > 127)) for q in range(p + 6, p + ln - 1, 3)]

    def seq(self, n):
        """(bars, tempo, tracks [(program or None, status, mix 0..63)], events [(tick, kind, track, a, b)], ticks)
        kinds: 'on' key vel(0..127), 'off' key, 'press' key value, 'bend' value(0..127), 'wheel' value"""
        m, p = self.mem, self.ptr[n]
        ln = m[p] << 8 | m[p + 1]
        tracks = [(None if m[p + 9 + 3 * t] == 0xFF else m[p + 9 + 3 * t], m[p + 10 + 3 * t], m[p + 11 + 3 * t] >> 1) for t in range(8)]
        ev, tick, q, end, held = [], 0, p + 33, p + ln, set()
        while q < end:
            b = m[q]
            if b < 0x58:
                trk, vel, dur = m[q + 1] & 7, (m[q + 1] >> 3) * 4 + 3, m[q + 2] & 0x7F
                ev.append((tick, "on", trk, b, vel))
                if dur:
                    ev.append((tick + dur, "off", trk, b, 0))
                else:
                    held.add((trk, b))
                q += 3
                if not m[q - 1] & 0x80:
                    tick += m[q]
                    q += 1
            elif b < 0xB0:
                if m[q + 1] & 0x80:
                    ev.append((tick, "press", m[q + 1] & 7, b - 0x58, m[q + 2]))
                    q += 3
                else:
                    ev.append((tick, "off", m[q + 1] & 7, b - 0x58, 0))
                    held.discard((m[q + 1] & 7, b - 0x58))
                    q += 2
            elif b < 0xD0:
                ev.append((tick, "bend" if b < 0xC0 else "wheel", b & 7, m[q + 1], 0))
                q += 2
            elif b == 0xF5:
                tick += m[q + 1]
                q += 2
            elif b == 0xF1:
                q += 3
            elif b == 0xF3:
                break
            else:
                raise SystemExit(f"sequence {n}: an event {b:#x} at {q:#x} this does not know")
        ev += [(tick, "off", t, k, 0) for t, k in held]         # (a key never ended: with the sequence)
        order = {"off": 0, "bend": 1, "wheel": 1, "press": 2, "on": 3}
        ev.sort(key=lambda e: (e[0], order[e[1]]))
        return m[p + 3], m[p + 8], tracks, ev, tick

    def play(self, what):
        """(events [(seconds, kind, track, a, b)], seconds); kinds as seq()'s and 'prog' number, 'mix' 0..63"""
        steps = [(int(what[1:]), 1, 0)] if str(what).startswith("s") else self.steps(int(what))
        out, t = [], 0.0
        for n, reps, tr in steps:
            if self.hdr[0xD9 + n] == 0xFF:
                continue
            bars, bpm, tracks, ev, ticks = self.seq(n)
            dt = 60.0 / (bpm * PPQ)
            for _ in range(max(reps, 1)):
                for k, (prog, _, mix) in enumerate(tracks):
                    if prog is not None:
                        out += [(t, "prog", k, prog, 0), (t, "mix", k, mix, 0)]
                for tick, kind, trk, a, b in ev:
                    if kind in ("on", "off", "press"):
                        a = min(max(a + tr, 0), 87)
                    out.append((t + min(tick, ticks) * dt, kind, trk, a, b))
                t += ticks * dt
        return out, t


def host_events(ev, total):
    """for build/esq_host: KEY 0 is A0 (MIDI 21)"""
    out, part = [], None
    for sec, kind, trk, a, b in ev:
        ms = round(sec * 1000)
        if trk != part:
            out.append(f"{ms}:part:{trk}")
            part = trk
        out.append({"on": f"{ms}:on:{a + 21}:{b}", "off": f"{ms}:off:{a + 21}", "press": f"{ms}:kpress:{a + 21}:{b}",
                    "bend": f"{ms}:bend:{(a - 64) * 128 if a < 127 else 8191}", "wheel": f"{ms}:cc:1:{a}",
                    "prog": f"{ms}:tprog:{a}", "mix": f"{ms}:cc:7:{min(a * 2 + 1, 127)}"}[kind])
    return out + [f"{round(total * 1000) + 3000}:end"]


def midi_file(ev, total):
    """one track, 480 ticks a quarter note at 120 BPM (a millisecond is 0.96 tick); track n on channel n"""
    msgs = []
    for sec, kind, trk, a, b in ev:
        d = {"on": [0x90 | trk, a + 21, b], "off": [0x80 | trk, a + 21, 0], "press": [0xA0 | trk, a + 21, b],
             "bend": [0xE0 | trk, 0, a], "wheel": [0xB0 | trk, 1, a], "prog": [0xC0 | trk, a],
             "mix": [0xB0 | trk, 7, min(a * 2 + 1, 127)]}[kind]
        msgs.append((round(sec * 960), bytes(d)))
    body, last = b"", 0
    for at, d in msgs:
        v, n = [], at - last
        last = at
        while True:
            v.insert(0, (n & 0x7F) | (0x80 if v else 0))
            n >>= 7
            if not n:
                break
        body += bytes(v) + d
    body += b"\x00\xff\x2f\x00"
    return b"MThd" + struct.pack(">IHHH", 6, 0, 1, 480) + b"MTrk" + struct.pack(">I", len(body)) + body


def main():
    a = sys.argv[1:]
    if not a:
        raise SystemExit(__doc__)
    s = Song(a[0])
    if len(a) == 1:
        for n in s.songs:
            ev, t = s.play(n)
            print(f"song {n}: {s.song_name(n):6}  {t:6.1f} s  steps (sequence, repeats, transpose): {s.steps(n)}")
        for n in s.seqs:
            bars, bpm, tracks, ev, ticks = s.seq(n)
            if ticks:
                print(f"sequence {n:2}: {bars:2} bars of {ticks / bars / PPQ:g} quarters at {bpm} BPM, programs "
                      + " ".join("--" if p is None else f"{p:2}" for p, _, _ in tracks) + f", {sum(e[1] == 'on' for e in ev)} notes")
        return
    ev, t = s.play(a[1])
    if "--events" in a:
        Path(a[a.index("--events") + 1]).write_text("\n".join(host_events(ev, t)) + "\n")
    if "--mid" in a:
        Path(a[a.index("--mid") + 1]).write_bytes(midi_file(ev, t))
    print(f"{len(ev)} events, {t:.1f} s")


if __name__ == "__main__":
    main()
