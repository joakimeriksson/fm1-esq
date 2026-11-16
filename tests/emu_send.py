#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""A file to the module in the running fm1-live, as tools/dock.py send does it on an FM-1 but without waiting for
answers: fm1-dock's MODULE frames out of a MIDI port the emulator hears, at the pace a DIN jack takes them.

    uv run --with python-rtmidi tests/emu_send.py FILE [--port NAME]
    uv run --with python-rtmidi tests/emu_send.py --play [N] | --stop      the sequencer's PLAY (N: a song from 0,
                                                                           or 20 + a sequence's number)

FILE: a .sng for the sequencer (it stays in RAM), or a bank (.bnk / .syx) for INT. --port: a part of an output
port's name (default "IAC": never the real FM-1's own)."""
import struct, sys, time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "build/dock/tools"))
sys.path.insert(0, str(ROOT / "tools"))
import hbdeploy as hd
import esq_pcb


def main():
    import rtmidi
    a = sys.argv[1:]
    if not a:
        raise SystemExit(__doc__)
    cmd = None
    if a[0] == "--stop":
        cmd = b"S"
    elif a[0] == "--play":
        cmd = b"P" + (bytes([int(a[1])]) if len(a) > 1 and a[1].isdigit() else b"")
    else:
        blob = Path(a[0]).read_bytes()
        if a[0].endswith(".bnk"):
            blob = esq_pcb.sysex(esq_pcb.from_sysex(blob)[:40])
    out = rtmidi.MidiOut()
    ports = out.get_ports()
    want = a[a.index("--port") + 1] if "--port" in a else "IAC"
    which = [i for i, n in enumerate(ports) if want.lower() in n.lower()]
    if not which:
        raise SystemExit(f"emu_send: no output port with '{want}' in its name: {ports}")
    out.open_port(which[0])
    if cmd:
        out.send_message(list(hd.frame(hd.MODULE, 0, cmd)))
        time.sleep(0.1)
        return
    steps = [b"B" + struct.pack("<II", len(blob), 0)]
    steps += [b"D" + struct.pack("<I", at) + blob[at:at + hd.CHUNK] for at in range(0, len(blob), hd.CHUNK)]
    steps.append(b"E")
    t0 = time.monotonic()
    for i, st in enumerate(steps):
        f = hd.frame(hd.MODULE, i, st)
        out.send_message(list(f))
        time.sleep(len(f) * 0.00032 + 0.04)         # (31250 baud, and the module's turn)
        if i % 32 == 0:
            print(f"  {i}/{len(steps)} frames", flush=True)
    print(f"{a[0]}: {len(blob)} bytes in {len(steps)} frames to {ports[which[0]]}, {time.monotonic() - t0:.0f} s")


if __name__ == "__main__":
    main()
