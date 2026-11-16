#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""What recordings of a real ESQ-1's factory programs say, for the engine's tables (tools/gen_tables.py).

    tools/fetch_demos.py                           # the forty recordings into rec/ (synthmania.com/esq-1.htm)
    uv run --with numpy tests/recordings.py        # needs ffmpeg, and rec/esq1-factory-presets.syx (the factory
                                                   # bank as an All Program Dump: buchty.net/ensoniq)
Three things are read off them, each against the engine playing the same program:
  the filter's place   programs whose cutoff does not move (SHAKER, KALMBA, SNAPS1): the spectrum in bands
  LFO rates            programs that pan with a triangle LFO: how fast the stereo balance turns, and how far
  envelope times       KICK's decay, ECHO#'s echoes
The recordings are phrases, not single notes, and which notes is not known: the engine plays a phrase of its own,
so only what does not depend on the notes is compared."""
import math, subprocess, sys
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
import listen
import esq_pcb as P

REC, WAV, SYX = ROOT / "rec", ROOT / "build/rec", ROOT / "rec/esq1-factory-presets.syx"
BANDS = [63, 125, 250, 500, 1000, 1400, 2000, 2800, 4000, 5600, 8000, 11000, 14000, 16000]


def real(name):
    WAV.mkdir(parents=True, exist_ok=True)
    w = WAV / f"{name}_st.wav"
    if not w.exists():
        subprocess.run(["ffmpeg", "-v", "error", "-y", "-i", str(REC / f"{name}.mp3"), "-ar", "44100", str(w)], check=True)
    return listen.read(str(w))


def engine(idx, keys=(48, 55, 60, 64, 67, 72, 60, 52), vel=100, hold=350):
    ev, t = [], 0
    for k in keys:
        ev += [f"{t}:on:{k}:{vel}", f"{t + hold}:off:{k}"]
        t += hold + 50
    subprocess.run([str(ROOT / "build/esq_host"), str(SYX), str(idx), str(ROOT / "build/cmp.wav"), *ev, f"{t + 600}:end"], check=True)
    return listen.read(str(ROOT / "build/cmp.wav"))


def bands(m, fs, n=4096):
    acc, k = np.zeros(n // 2 + 1), 0
    for i in range(0, len(m) - n, n // 2):
        acc += np.abs(np.fft.rfft(m[i:i + n] * np.hanning(n))) ** 2
        k += 1
    f = np.fft.rfftfreq(n, 1 / fs)
    out = [10 * math.log10(acc[(f >= c / 1.19) & (f < c * 1.19)].mean() / max(k, 1) + 1e-12) for c in BANDS]
    return " ".join(f"{v - max(out):5.0f}" for v in out)


def level(m, fs, hz):
    h = int(fs / hz)
    return np.sqrt(np.convolve(m * m, np.ones(h) / h, mode="same"))[::h]


def balance(x, fs):
    l, r = level(x[:, 0], fs, 100), level(x[:, -1], fs, 100)
    return np.where(l + r > 0.01, (r - l) / (l + r + 1e-9), np.nan)


def turn_hz(bal):
    b = bal.copy()
    b[np.isnan(b)] = np.nanmean(b)
    b -= b.mean()
    b -= np.convolve(b, np.ones(400) / 400, mode="same")
    sp, f = np.abs(np.fft.rfft(b * np.hanning(len(b)))), np.fft.rfftfreq(len(b), 0.01)
    sel = (f > 0.2) & (f < 20)
    return float(f[sel][int(sp[sel].argmax())])


def main():
    if not SYX.exists() or not list(REC.glob("*.mp3")):
        raise SystemExit("recordings: nothing in rec/ (tools/fetch_demos.py, and the factory bank's .syx)")
    bank = P.from_sysex(SYX.read_bytes())
    names = [bytes(b[:6]).decode() for b in bank]
    print("the spectrum in bands, dB under the strongest      " + " ".join(f"{b:5}" for b in BANDS))
    for rec, nm in (("SHAKER", "SHAKER"), ("KALMBA", "KALMBA"), ("SNAPS1", "SNAPS1")):
        p = P.unpack(bank[names.index(nm)])
        x, fs = real(rec)
        y, fs2 = engine(names.index(nm))
        print(f"{rec:7} FREQ {p['fc']:3} RES {p['q']:2}  ESQ-1   {bands(x.mean(axis=1), fs)}")
        print(f"{'':24}engine  {bands(y.mean(axis=1), fs2)}")
    print("\npan LFOs (triangle): the balance's rate and reach         ESQ-1             engine")
    for rec, nm in (("SLOSTR", "SLOSTR"), ("SINPAD", "SINPAD"), ("HI-RES", "HI-RES"), ("MIXED", "MIXED "), ("BL PNO", "BL PNO"),
                    ("DIGPNO", "DIGPNO"), ("ORGAN1", "ORGAN1"), ("HARP2", " HARP%")):
        i = names.index(nm)
        p = P.unpack(bank[i])
        l = p["lfo"][p["pan_src"]]
        b = balance(*real(rec))
        e = balance(*engine(i, keys=(60, 64), hold=8000))   # (held: a new key restarts some of the LFOs)
        print(f"{rec:7} FREQ {l['freq']:2} depth {p['pan_amt']:2} level {l['l1']:2}   {turn_hz(b):5.2f} Hz  {np.nanpercentile(b, 5):+.2f} .. {np.nanpercentile(b, 95):+.2f}"
              f"   {turn_hz(e):5.2f} Hz  {np.nanpercentile(e, 5):+.2f} .. {np.nanpercentile(e, 95):+.2f}")
    x, fs = real("ECHO1")
    e = level(x.mean(axis=1), fs, 200)
    e = e - np.convolve(e, np.ones(100) / 100, mode="same")
    ac = np.correlate(e, e, mode="full")[len(e) - 1:]
    k = 20 + int(np.argmax(ac[20:200]))
    f15 = P.unpack(bank[names.index("ECHO# ")])["lfo"][0]["freq"]
    print(f"\nECHO# (a sawtooth LFO at FREQ {f15} on a DCA): the ESQ-1's echoes come every {k / 200:.3f} s, {200 / k:.2f} Hz")


if __name__ == "__main__":
    main()
