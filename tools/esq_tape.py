#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""An ESQ-1 / SQ-80 data cassette's recording (a WAV) back into its bytes.

    tools/esq_tape.py TAPE.wav [OUT]       OUT: the data as a file (a bank: 40 programs of 102 bytes, as
                                           tools/sq80_disk.py's .bnk; esq_host and tests/emu_bank.py take it)
    tools/esq_tape.py --encode BANK OUT.wav    the other way: forty programs as a tape's recording

The format, from Rainer Buchty's tapeparser.c (buchty.net/ensoniq) and a recording of the factory programs' tape:

  the signal   biphase mark, 1260 bits a second: a level change at every bit's start, and one more in the middle
               of a 1. A leader of 1s (10000 of them on the factory tape).
  a block      flags (01111110: four before a block, two after it), then 256 bytes and one more that makes the
               exclusive-or of all 257 zero
  a byte       eight bits, the high one first, then a parity bit (even over the nine); after five 1s in a row
               within the eight a 0 is put in, which is not data (not after the eighth bit: the factory tape
               has bytes ending in five 1s, and their parity bit follows at once)
  the tape     a first block of 0x12 0x34, the type (1: the forty programs), zeros; then the data in blocks, the
               last one filled up with zeros

Nothing here needs more than Python: the WAV is read with the wave module."""
import array, sys, wave
from pathlib import Path

FLAG = [0, 1, 1, 1, 1, 1, 1, 0]
TYPES = {1: "all programs", 2: "one program", 3: "one sequence", 4: "all sequences"}


def bits_of(path):
    """the tape's bits: the times between the signal's changes of side, a short pair a 1, a long one a 0"""
    w = wave.open(str(path), "rb")
    ch, width, n = w.getnchannels(), w.getsampwidth(), w.getnframes()
    raw = w.readframes(n)
    if width == 2:
        a = array.array("h", raw)
    elif width == 1:
        a = array.array("h", [(v - 128) * 256 for v in raw])
    else:
        raise SystemExit(f"{path}: {8 * width}-bit samples (16 or 8 wanted)")
    if sys.byteorder == "big":
        a.byteswap()
    m = a[::ch]                                         # the first channel
    thr = max(max(m), -min(m)) * 3 // 10                # a change of side counts when it passes 30 % of the peak
    t, side, last = [], 0, 0
    for i, v in enumerate(m):
        s = 1 if v > thr else -1 if v < -thr else 0
        if s and s != side:
            if side:
                t.append(i - last)
            side, last = s, i
    short = sorted(d for d in t if d < 60)
    if len(short) < 1000:
        raise SystemExit(f"{path}: no data tone in it")
    half = short[len(short) // 4]                       # (the leader is all short ones)
    near = [d for d in short if abs(d - half) <= 2]
    rate = w.getframerate() * len(near) / (2.0 * sum(near))
    bits, i = [], 0
    while i < len(t):
        if t[i] > 3 * half:                             # a gap: what follows is another recording
            bits.append(2)
            i += 1
        elif 2 * t[i] > 3 * half:
            bits.append(0)
            i += 1
        else:
            bits.append(1)
            i += 2
    return bits, rate


def blocks_of(bits):
    """[(256 bytes, parity errors, the checksum's rest)] for each block after its flags"""
    out, pos, n = [], 0, len(bits)

    def byte(pos):
        v, k, ones = 0, 0, 0
        while k < 8:
            b = bits[pos]
            pos += 1
            if b == 1:
                ones += 1
            else:
                if ones == 5:                           # (the 0 after five 1s)
                    ones = 0
                    continue
                ones = 0
            v = v << 1 | (b & 1)
            k += 1
        return v, (bin(v).count("1") + bits[pos]) & 1, pos + 1

    while pos + 8 <= n:
        if bits[pos:pos + 8] != FLAG:
            pos += 1
            continue
        while bits[pos:pos + 8] == FLAG:
            pos += 8
        if n - pos < 257 * 9:
            break
        data, bad, x = [], 0, 0
        for _ in range(257):
            v, e, pos = byte(pos)
            data.append(v)
            bad += e
            x ^= v
        out.append((bytes(data[:256]), bad, x))
    return out


def encode(data, kind=1):
    """the bits of a tape with data on it: the leader, the first block, the data in blocks of 256"""
    def block(d):
        d = bytes(d) + bytes(256 - len(d))
        x = 0
        for v in d:
            x ^= v
        out = FLAG * 4
        for v in d + bytes([x]):
            ones = 0
            for k in range(7, -1, -1):
                b = v >> k & 1
                out.append(b)
                ones = ones + 1 if b else 0
                if ones == 5 and k:                 # (not after the eighth bit: the parity bit follows it)
                    out.append(0)
                    ones = 0
            out.append(bin(v).count("1") & 1)
        return out + FLAG * 2
    bits = [1] * 10000 + block(bytes([0x12, 0x34, kind]))
    for at in range(0, len(data), 256):
        bits += block(data[at:at + 256])
    return bits + [1] * 200


def write_wav(path, bits, rate=44100, per=35):
    """biphase mark as a square wave: per frames a bit"""
    a, level = array.array("h"), 12000
    for b in bits:
        level = -level
        if b:
            a.extend([level] * (per // 2))
            level = -level
            a.extend([level] * (per - per // 2))
        else:
            a.extend([level] * per)
    if sys.byteorder == "big":
        a.byteswap()
    w = wave.open(str(path), "wb")
    w.setnchannels(1)
    w.setsampwidth(2)
    w.setframerate(rate)
    w.writeframes(bytes(rate // 2 * 2) + a.tobytes() + bytes(rate // 2 * 2))
    w.close()


def main():
    a = sys.argv[1:]
    if not a:
        raise SystemExit(__doc__)
    if a[0] == "--encode":
        data = Path(a[1]).read_bytes()[:4080]
        write_wav(a[2], encode(data))
        print(f"{a[2]}: {len(data) // 102} programs as a tape")
        return 0
    bits, baud = bits_of(a[0])
    blocks = blocks_of(bits)
    lead = next((i for i in range(len(bits) - 8) if bits[i:i + 8] == FLAG), len(bits))
    print(f"{a[0]}: {len(bits)} bits at {baud:.0f} a second, a leader of {lead}; {len(blocks)} blocks")
    bad = [(i, p, x) for i, (d, p, x) in enumerate(blocks) if p or x]
    for i, p, x in bad:
        print(f"  block {i}: {p} parity errors, checksum off by {x:#04x}")
    if not blocks:
        raise SystemExit("no block found")
    head = blocks[0][0]
    kind = head[2] if head[:2] == b"\x12\x34" else None
    data = b"".join(d for d, _, _ in blocks[1:] if True)
    print(f"  the first block: {head[:8].hex(' ')} ...: {TYPES.get(kind, 'not known')}; {len(data)} bytes of data follow"
          + ("" if bad else ", every parity bit and checksum right"))
    if kind == 1:
        data = data[:4080]
        print("  programs: " + " ".join(data[i * 102:i * 102 + 6].decode("latin-1").strip() for i in range(40)))
    if len(a) > 1:
        Path(a[1]).write_bytes(data)
        print(f"  {a[1]}: {len(data)} bytes")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
