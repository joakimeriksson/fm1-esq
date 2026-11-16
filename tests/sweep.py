#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Every program of a bank, one note each, in numbers (tools/listen.py's): is it there, in tune, how loud, how
bright, does it end.

    uv run --with numpy tests/sweep.py [BANK] [--key N] [--vel N] [--chord]

A row: the level and pitch while the key is held (0.2 .. 1.4 s), the level 0.1 s and 2.5 s after the release."""
import subprocess, sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
import listen
from esq_pcb import from_sysex


def main():
    a = sys.argv[1:]
    bank = Path(a[0]) if a and not a[0].startswith("--") else ROOT / "build/factory.bin"
    key = int(a[a.index("--key") + 1]) if "--key" in a else 60
    vel = int(a[a.index("--vel") + 1]) if "--vel" in a else 100
    keys = [key, key + 4, key + 7, key + 12] if "--chord" in a else [key]
    progs = from_sysex(bank.read_bytes())
    out = ROOT / "build/sweep.wav"
    for i, p in enumerate(progs):
        ev = [f"0:on:{k}:{vel}" for k in keys] + [f"1500:off:{k}" for k in keys] + ["4200:end"]
        subprocess.run([str(ROOT / "build/esq_host"), str(bank), str(i), str(out), *ev], check=True)
        x, fs = listen.read(str(out))
        d = listen.describe(x[int(0.2 * fs):int(1.4 * fs)], fs)
        att = listen.describe(x[:int(0.2 * fs)], fs)
        r1 = listen.describe(x[int(1.6 * fs):int(1.7 * fs)], fs)
        r2 = listen.describe(x[int(4.0 * fs):int(4.2 * fs)], fs)
        print(f"{i:2} {bytes(p[:6]).decode():6}  attack pk {att['peak']:6.1f}  held pk {d['peak']:6.1f} rms {d['rms']:6.1f}  "
              f"right {d['right']:.2f}  pitch {d['pitch']:7.1f} {listen.note(d['pitch']):8} centroid {d['centroid']:6.0f}  "
              f"rel {r1['rms']:6.1f}  end {r2['rms']:6.1f}")


if __name__ == "__main__":
    main()
