#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""What the SQ-80 build and the factory demos need, from Rainer Buchty's Ensoniq pages into rom/ and rec/sq80/:
the four wave ROMs, the three factory disks' dumps, and the disks' banks and sequencer files taken out of them.

    tools/fetch_sq80.py

It says what it is (a script) and waits between files. What it fetches is Ensoniq's and the songs' authors': both
directories are kept out of git, and a module built with them is for your own FM-1."""
import io, subprocess, sys, time, urllib.request, zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
BASE = "http://www.buchty.net/ensoniq/files/"
UA = {"User-Agent": "esq-demo-fetch/1.0 (a personal script; one file every 1.5 s)"}


def get(name):
    with urllib.request.urlopen(urllib.request.Request(BASE + name, headers=UA), timeout=120) as r:
        d = r.read()
    time.sleep(1.5)
    return d


def main():
    rom, rec = ROOT / "rom", ROOT / "rec/sq80"
    rec.mkdir(parents=True, exist_ok=True)
    for n in range(1, 5):
        out = rom / f"220{n + 1}.bin"
        if not out.exists():
            z = zipfile.ZipFile(io.BytesIO(get(f"sq80-waverom-{n}.zip")))
            out.write_bytes(z.read(out.name))
            print(f"{out.relative_to(ROOT)}: {out.stat().st_size} bytes")
    for d in ("vsd-2", "vsd-3", "vsd-99"):
        f = rec / f"{d}.gz"
        if not f.exists():
            f.write_bytes(get(f"{d}.gz"))
            print(f"{f.relative_to(ROOT)}: {f.stat().st_size} bytes")
        if not (rec / d).is_dir():
            subprocess.run([sys.executable, "-I", str(ROOT / "tools/sq80_disk.py"), str(f), "--out", str(rec / d)], check=True,
                           stdout=subprocess.DEVNULL)
        print(f"{(rec / d).relative_to(ROOT)}: " + " ".join(sorted(p.name for p in (rec / d).glob("*.sng"))))


if __name__ == "__main__":
    main()
