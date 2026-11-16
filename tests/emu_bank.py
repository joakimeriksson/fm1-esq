#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""A bank of forty programs into the emulated FM-1's INT, the way tools/dock.py send does it on a real one: the
file in fm1-dock's MODULE frames, here into the emulator's DIN jack, and the flash kept (build/emu_flash.bin,
the one fm1-live is started with).

    python3 tests/emu_bank.py BANK [--multi]

BANK: 40 programs of 102 bytes (tools/sq80_disk.py's .bnk) or an ESQ-1 All Program Dump (.syx). --multi also
sets MASTER's MIDI to MULTI. Stop fm1-live first: it writes the flash file when it ends."""
import re, struct, subprocess, sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
DOCK = ROOT / "build/dock"
sys.path.insert(0, str(DOCK / "tools"))
sys.path.insert(0, str(ROOT / "tools"))
import hbdeploy as hd
import esq_pcb


def main():
    a = sys.argv[1:]
    if not a:
        raise SystemExit(__doc__)
    progs = esq_pcb.from_sysex(Path(a[0]).read_bytes())[:40]
    blob = esq_pcb.sysex(progs)
    steps = [b"B" + struct.pack("<II", len(blob), 0)]
    steps += [b"D" + struct.pack("<I", at) + blob[at:at + hd.CHUNK] for at in range(0, len(blob), hd.CHUNK)]
    steps.append(b"E")
    k = ["700:8", "750:8^", "900:e6:1", "1100:8", "1150:8^", "1500:8", "1550:8^"]   # the picker's ESQ-1; its HOME page
    t = 2500
    for i, st in enumerate(steps):
        k.append(f"{t}:m{hd.frame(hd.MODULE, i, st).hex()}")
        t += 200
    if "--multi" in a:                              # GLO three times: MASTER; its fifth parameter; MULTI
        for j in range(3):
            k += [f"{t + 100 * j}:7", f"{t + 100 * j + 50}:7^"]
        k += [f"{t + 400}:e0:4", f"{t + 500}:e1:1", f"{t + 700}:8", f"{t + 750}:8^"]
        t += 800
    ms = t + 4500                                   # INT and the settings are written when nothing plays
    r = subprocess.run([sys.executable, str(DOCK / "tools/dock.py"), "emu", "--bin", str(DOCK / "build/fm1-dock_xip.bin"),
                        "--ms", str(ms), "--keys", ",".join(k), "--flash", str(ROOT / "build/emu_flash.bin"),
                        "--out", str(ROOT / "build/emu")], capture_output=True, text=True, cwd=DOCK)
    log = r.stdout + r.stderr
    got = re.search(r"esq1: programs in\D*(\d+)", log)
    print("\n".join(ln for ln in log.splitlines() if "esq1" in ln or "error" in ln.lower()))
    if r.returncode or not got:
        raise SystemExit(f"emu_bank: the bank did not arrive\n{log[-1500:]}")
    print(f"emu_bank: {got.group(1)} programs in INT: " + " ".join(p[:6].decode("latin-1").strip() for p in progs[:8]) + " ...")


if __name__ == "__main__":
    main()
