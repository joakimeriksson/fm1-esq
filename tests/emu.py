#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""The module on the emulated FM-1 (fm1-emu, on fm1-dock's image: ./build.sh module first).

    python3 tests/emu.py [PROG ...] [--page BUTTON] [--ms N]

For each program (its number from 0; all forty without any): the dock's picker to ESQ-1, PRESETS to the program,
eight keys held for two seconds. Prints the render's worst block as a share of the 5.8 ms it has, and fails on an
overrun, a silent program or a block over 70 %. The last run's sound and panel stay in build/emu/ (audio.wav,
panel.png, log.txt). --page: a button's id pressed first (6 EDIT, 3 SCL, 2 FX, 4 ENV, 5 LFO, 7 GLO), for a
picture of that page."""
import re, subprocess, sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
DOCK = ROOT / "build/dock"
PY = sys.executable
KEYS = [14, 18, 21, 26, 30, 33, 38, 40]            # eight of the FM-1's keys, a wide chord


def run(prog, ms, page=None):
    k = ["700:8", "750:8^", "900:e6:1", "1100:8", "1150:8^"]          # HOME, the picker's second entry, HOME
    if prog:
        k.append(f"1500:e6:{prog}")
    if page is not None:
        k += [f"1700:{page}", f"1750:{page}^"]
    k += [f"{2000 + 40 * i}:{key}" for i, key in enumerate(KEYS)]
    k += [f"{ms - 1500}:{key}^" for key in KEYS]
    out = ROOT / "build/emu"
    r = subprocess.run([PY, str(DOCK / "tools/dock.py"), "emu", "--bin", str(DOCK / "build/fm1-dock_xip.bin"), "--ms", str(ms),
                        "--keys", ",".join(k), "--out", str(out)], capture_output=True, text=True, cwd=DOCK)
    if r.returncode:
        raise SystemExit(r.stdout + r.stderr)
    m = re.search(r"worst (\d+) \(([\d.]+) %\), (\d+) overruns", r.stdout)
    peaks = [int(v) for v in re.search(r"peak per 0.25 s: ([\d ]+)", r.stdout).group(1).split()]
    return float(m.group(2)), int(m.group(3)), max(peaks), "esq1: ESQ-1" in r.stdout


def main():
    a = sys.argv[1:]
    ms, page, progs = 5500, None, []
    while a:
        v = a.pop(0)
        if v == "--ms":
            ms = int(a.pop(0))
        elif v == "--page":
            page = int(a.pop(0))
        else:
            progs.append(int(v))
    progs = progs or list(range(40))
    bad = 0
    for p in progs:
        worst, over, peak, started = run(p, ms, page)
        ok = started and not over and peak > 300 and worst < 70
        bad += not ok
        print(f"{'ok  ' if ok else 'FAIL'} program {p:2}: worst block {worst:5.1f} %, {over} overruns, peak {peak}")
    print(f"{bad} failed" if bad else "all passed")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
