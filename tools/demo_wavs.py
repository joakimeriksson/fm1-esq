#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Every song of a sequencer file as a WAV, the engine playing it with the bank it was made for.

    tools/demo_wavs.py FILE.sng BANK.bnk OUTDIR

Prints each song's length and the programs it plays (a * after one with a wave the ESQ-1 does not have)."""
import subprocess, sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
from sq80_song import Song, host_events


def main():
    sng, bank, out = Path(sys.argv[1]), Path(sys.argv[2]), Path(sys.argv[3])
    out.mkdir(parents=True, exist_ok=True)
    b = bank.read_bytes()
    name = lambda n: b[n * 102:n * 102 + 6].decode("latin-1").strip() if n < 40 else f"#{n}"
    # the three oscillators' waves: the low six bits... of bytes the same in every program (tools/esq_pcb.py)
    import esq_pcb
    sq80 = lambda n: n < 40 and any(o["wave"] >= 32 for o in esq_pcb.unpack(b[n * 102:n * 102 + 102])["osc"])
    s = Song(sng)
    for n in s.songs:
        ev, t = s.play(n)
        progs = sorted({e[3] for e in ev if e[1] == "prog"})
        tag = f"{sng.stem}_{n:02}_{s.song_name(n).replace(' ', '_').replace('/', '-')}"
        (out / "ev.txt").write_text("\n".join(host_events(ev, t)) + "\n")
        subprocess.run([str(ROOT / "build/esq_host"), str(bank), "0", str(out / f"{tag}.wav"), "@" + str(out / "ev.txt")], check=True)
        print(f"{tag}.wav  {t:5.0f} s  " + " ".join(name(p) + ("*" if sq80(p) else "") for p in progs))
    (out / "ev.txt").unlink(missing_ok=True)


if __name__ == "__main__":
    main()
