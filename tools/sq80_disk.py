#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""What is on an SQ-80 disk dump (Rainer Buchty's SQ80 Toolkit format: "!SQ80DISK!", then 80 tracks of two
sides, a side five sectors of 1024 bytes and one of 512).

    tools/sq80_disk.py DUMP[.gz]                 the directory
    tools/sq80_disk.py DUMP[.gz] --out DIR       the files: NAME.bnk (40 programs of 102 bytes), NAME.sng (the
                                                 sequencer's 64 KiB and its 512 bytes of header), and
                                                 NAME.sqpack: a .sng with the bank it plays after it (the
                                                 disk's n-th bank goes with its n-th sequencer file), one file
                                                 for the module's sequencer

The layout is the toolkit's sq80.c. The dumps are their owners': DIR belongs under rec/ (not kept in git)."""
import gzip, sys
from pathlib import Path

TYPES = {0: "---", 1: "SYS", 2: "BNK", 3: "SNG", 4: "SEQ", 5: "SYX", 6: "PRG"}
# where a sequencer file starts (track, side, sector, and whether the side has been changed on this track)
SEQ_START = [(0, 0, 0, 0), (6, 0, 4, 0), (12, 1, 3, 1), (19, 1, 2, 0), (25, 0, 1, 1), (32, 0, 0, 0), (38, 0, 4, 0),
             (44, 1, 3, 1), (51, 1, 2, 0), (57, 0, 1, 1)]
SEQ_END = [(6, 0), (12, 1), (19, 1), (25, 0), (31, 0), (38, 0), (44, 1), (51, 1), (57, 0), (63, 0)]


class Disk:
    def __init__(self, path):
        raw = Path(path).read_bytes()
        if raw[:2] == b"\x1f\x8b":
            raw = gzip.decompress(raw)
        if raw[:10] != b"!SQ80DISK!":
            raise SystemExit(f"{path}: not an SQ80 Toolkit disk dump")
        self.d = raw[10:]

    def sector(self, t, h, s):
        o = t * 11264 + h * 5632 + (5120 if s == 5 else s * 1024)
        return self.d[o:o + (512 if s == 5 else 1024)]

    def directory(self):
        """(sequencer files [(type, name, size)] * 10, banks [name] * 40, programs [name] * 128)"""
        b = b"".join(self.sector(t, h, 5) for t, h in ((0, 0), (0, 1), (1, 1), (1, 0)))
        ent = [(b[i * 13], b[i * 13 + 1:i * 13 + 11], b[i * 13 + 11] << 8 | b[i * 13 + 12]) for i in range(50)]
        txt = lambda x: x.decode("latin-1").rstrip("\0 ")
        return ([(e[0], txt(e[1]), e[2]) for e in ent[:10]], [txt(e[1]) for e in ent[10:]],
                [txt(b[650 + i * 6:656 + i * 6]) for i in range(128)])

    def bank(self, n):
        t, s = 64 + (n % 20) * 4 // 5, (n % 20) * 4 % 5
        h = n // 20
        return b"".join(self.sector(t + (s + i) // 5, h, (s + i) % 5) for i in range(4))[:4080]

    def seq(self, n):
        """the sequencer's memory (64 sectors of 1024) and the 512 bytes kept with it"""
        t, h, s, hc = SEQ_START[n]
        out = []
        for _ in range(64):
            out.append(self.sector(t, h, s))
            if s < 4:
                s += 1
            else:
                s = 0
                if hc:
                    t, hc = t + 1, 0
                else:
                    h, hc = h ^ 1, 1
        return b"".join(out), self.sector(*SEQ_END[n], 5)

    def program(self, n):
        t, h = 2 + n // 2 // 5 * 0, 0   # (not needed for the demos; the toolkit's get_prog_pos has it)
        raise NotImplementedError


def main():
    a = sys.argv[1:]
    if not a:
        raise SystemExit(__doc__)
    dk = Disk(a[0])
    seqs, banks, progs = dk.directory()
    out = Path(a[a.index("--out") + 1]) if "--out" in a else None
    safe = lambda s: "".join(c if c.isalnum() or c in "-_." else "_" for c in s).strip("_") or "unnamed"
    for i, (ty, name, size) in enumerate(seqs):
        if ty:
            print(f"seq {i + 1:2}: {name:10} .{TYPES.get(ty, '?')} {size} bytes")
            if out:
                out.mkdir(parents=True, exist_ok=True)
                mem, hdr = dk.seq(i)
                (out / f"{safe(name)}.sng").write_bytes(mem + hdr)
                if banks[i]:
                    (out / f"{safe(name)}.sqpack").write_bytes(mem + hdr + dk.bank(i))
    for i, name in enumerate(banks):
        if name:
            b = dk.bank(i)
            print(f"bank {i + 1:2}: {name:10} " + " ".join(b[k * 102:k * 102 + 6].decode("latin-1") for k in range(40)))
            if out:
                out.mkdir(parents=True, exist_ok=True)
                (out / f"{safe(name)}.bnk").write_bytes(b)
    n = sum(1 for p in progs if p)
    if n:
        print(f"{n} single programs: " + " ".join(p for p in progs if p))


if __name__ == "__main__":
    main()
