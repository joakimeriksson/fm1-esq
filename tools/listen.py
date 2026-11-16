#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""What a WAV sounds like, in numbers: level, pitch, brightness and their course in time.

    uv run --with numpy tools/listen.py FILE.wav [--t0 S] [--t1 S] [--env] [--png OUT.png]   (--png needs pillow)

One line: peak and RMS in dBFS, the right channel's share, the strongest partial and the pitch (the lowest
strong partial, as a note with its cents), the spectral centroid. --env adds the RMS every 50 ms."""
import math, sys, wave
import numpy as np

NAMES = ["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"]


def read(path):
    w = wave.open(path, "rb")
    x = np.frombuffer(w.readframes(w.getnframes()), dtype="<i2").reshape(-1, w.getnchannels()).astype(np.float64)
    return x / 32768.0, w.getframerate()


def note(f):
    if f <= 0:
        return "-"
    m = 69 + 12 * math.log2(f / 440.0)
    n = int(round(m))
    return f"{NAMES[n % 12]}{n // 12 - 1}{(m - n) * 100:+.0f}c"


def db(v):
    return 20 * math.log10(v) if v > 1e-9 else -180.0


def spectrum(m, fs):
    n = len(m)
    if n < 256:
        return None, None
    n2 = 1 << (n.bit_length() - 1)
    s = np.abs(np.fft.rfft(m[:n2] * np.hanning(n2))) * 4 / n2
    return s, np.fft.rfftfreq(n2, 1 / fs)


def peak_hz(s, f, k):
    if 0 < k < len(s) - 1 and s[k] > 0:              # a parabola through the bin and its neighbours
        a, b, c = np.log(s[k - 1] + 1e-12), np.log(s[k] + 1e-12), np.log(s[k + 1] + 1e-12)
        return (k + 0.5 * (a - c) / (a - 2 * b + c)) * (f[1] - f[0])
    return f[k]


def describe(x, fs):
    m = x.mean(axis=1)
    pk, rms = np.abs(x).max(), math.sqrt((m ** 2).mean())
    l, r = math.sqrt((x[:, 0] ** 2).mean()), math.sqrt((x[:, -1] ** 2).mean())
    s, f = spectrum(m, fs)
    if s is None or rms < 1e-6:
        return dict(peak=db(pk), rms=db(rms), right=0.5, top=0, pitch=0, centroid=0)
    k = int(s[1:].argmax()) + 1
    strong = np.nonzero(s >= s[k] * 0.1)[0]
    strong = strong[strong > 1]
    lo = int(strong[0])
    while lo + 1 < len(s) and s[lo + 1] > s[lo]:
        lo += 1
    return dict(peak=db(pk), rms=db(rms), right=r / (l + r + 1e-12), top=peak_hz(s, f, k), pitch=peak_hz(s, f, lo),
                centroid=float((s * f).sum() / s.sum()))


def main():
    a = sys.argv[1:]
    x, fs = read(a[0])
    t0 = float(a[a.index("--t0") + 1]) if "--t0" in a else 0.0
    t1 = float(a[a.index("--t1") + 1]) if "--t1" in a else len(x) / fs
    d = describe(x[int(t0 * fs):int(t1 * fs)], fs)
    print(f"peak {d['peak']:6.1f} dB  rms {d['rms']:6.1f} dB  right {d['right']:.2f}  top {d['top']:8.1f} Hz  "
          f"pitch {d['pitch']:8.1f} Hz {note(d['pitch']):8}  centroid {d['centroid']:7.0f} Hz")
    if "--env" in a:
        h = int(0.05 * fs)
        m = x.mean(axis=1)
        print(" ".join(f"{db(math.sqrt((m[k:k + h] ** 2).mean())):.0f}" for k in range(0, len(m) - h + 1, h)))
    if "--png" in a:
        from PIL import Image
        m = x.mean(axis=1)
        n, hop = 2048, 512
        cols = []
        for k in range(0, len(m) - n, hop):
            s = np.abs(np.fft.rfft(m[k:k + n] * np.hanning(n)))
            cols.append(20 * np.log10(s[:n // 2] / (n / 4) + 1e-7))
        g = np.clip((np.array(cols).T[::-1] + 100) / 100, 0, 1)
        Image.fromarray((g * 255).astype(np.uint8)).resize((max(600, len(cols)), 512)).save(a[a.index("--png") + 1])


if __name__ == "__main__":
    main()
