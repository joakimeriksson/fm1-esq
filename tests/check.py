#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""The engine against what it is meant to do, on this computer (build/esq_host).

    uv run --with numpy tests/check.py

Each check renders a program made for it and measures the WAV. What it checks is the engine's own design (the
DOC's pitch, the manual's envelope times, the filter's place and tracking, the voices' rules), not an ESQ-1."""
import math, os, subprocess, sys
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
import listen
from esq_pcb import env, lfo, osc, pack, prog, from_sysex

HOST = ROOT / "build/esq_host"
TMP = ROOT / "build/check"
fails = []


def render(progs, events, n=0, block=None):
    TMP.mkdir(parents=True, exist_ok=True)
    (TMP / "bank.bin").write_bytes(b"".join(pack(p) for p in progs))
    envv = dict(os.environ, **({"ESQ_HOST_BLOCK": str(block)} if block else {}))
    subprocess.run([str(HOST), str(TMP / "bank.bin"), str(n), str(TMP / "out.wav"), *events], check=True, env=envv)
    return listen.read(str(TMP / "out.wav"))


def seg(x, fs, t0, t1):
    return x[int(t0 * fs):int(t1 * fs)]


def rms_db(x):
    return listen.db(math.sqrt((x.mean(axis=1) ** 2).mean())) if len(x) else -180.0


def cents(f, ref):
    return 1200 * math.log2(f / ref) if f > 0 else 9999


def hz(k):
    return 440.0 * 2 ** ((k - 69) / 12)


def cutoff_hz(freq):
    """the filter's cutoff for FREQ units (two DAC steps each): tools/gen_tables.py's"""
    return 21.0 * math.exp(0.046823 * 5.0 * 2 * freq / 255.0 / 0.0285)


def check(name, ok, detail=""):
    print(f"{'ok  ' if ok else 'FAIL'} {name}{': ' + detail if detail else ''}")
    if not ok:
        fails.append(name)


def peak_near(x, fs, f0, width=0.06):
    """the frequency of the strongest partial within width (a ratio) of f0"""
    s, f = listen.spectrum(x.mean(axis=1), fs)
    lo, hi = np.searchsorted(f, f0 * (1 - width)), np.searchsorted(f, f0 * (1 + width))
    k = lo + int(s[lo:hi].argmax())
    return listen.peak_hz(s, f, k), s[k]


def bright(x, fs):
    """the centroid of the power spectrum (listen.py's is of the amplitudes: the WAV's 16-bit floor, spread over
    all the bins, pulls a quiet low tone's up)"""
    sp, f = listen.spectrum(x.mean(axis=1), fs)
    return float((sp * sp * f).sum() / (sp * sp).sum())


HOLD = env(63, 63, 63, 0, 0, 0, 8)


def main():
    # ---- the programs as bytes: C and Python agree, and both keep a bank as it is
    fac = (ROOT / "build/factory.bin").read_bytes()
    subprocess.run([str(HOST), "--repack", str(ROOT / "build/factory.bin"), str(TMP.parent / "repack.bin")], check=True)
    check("pack(unpack(program)) in C gives the bytes tools/esq_pcb.py wrote", (TMP.parent / "repack.bin").read_bytes() == fac)

    # ---- pitch: the DOC's 16-bit frequency register leaves a few cents at the bottom
    sine = prog("SINE", osc1=osc("SINE"), env4=HOLD)
    worst = 0
    for k in (24, 36, 48, 60, 69, 72, 84, 96, 108):
        x, fs = render([sine], [f"0:on:{k}:100", "1200:end"])
        f, _ = peak_near(seg(x, fs, 0.2, 1.1), fs, hz(k))
        worst = max(worst, abs(cents(f, hz(k))))
    check("a sine is in tune from C1 to C8", worst < 8, f"worst {worst:.1f} cents")
    bad = []
    for w in ("SAW", "SQUARE", "PULSE", "BASS", "PIANO", "EL PNO", "REED", "ORGAN", "SYNTH1", "SYNTH2", "SYNTH3",
              "PULSE2", "SQR 2", "4 OCTS", "BASS 2", "E PNO2", "OCTAVE", "OCT+5", "VOICE1", "BELL"):
        for k in (40, 60, 80):
            x, fs = render([prog("W", osc1=osc(w), env4=HOLD)], [f"0:on:{k}:100", "900:end"])
            f, a = peak_near(seg(x, fs, 0.2, 0.8), fs, hz(k))
            if abs(cents(f, hz(k))) > 12 or a < 1e-4:
                bad.append(f"{w}@{k} {cents(f, hz(k)):+.0f}c")
    check("every pitched wave has its fundamental on the key in three zones", not bad, " ".join(bad))
    x, fs = render([prog("TR", osc1=osc("SINE", oct=1, semi=7, fine=16), env4=HOLD)], ["0:on:60:100", "900:end"])
    f, _ = peak_near(seg(x, fs, 0.2, 0.8), fs, hz(60 + 19.5))
    check("OCT +1, SEMI 7, FINE 16 is 19.5 semitones up", abs(cents(f, hz(79.5))) < 6, f"{cents(f, hz(79.5)):+.1f} cents")
    x, fs = render([sine], ["0:on:60:100", "0:bend:8191", "900:end"])
    f, _ = peak_near(seg(x, fs, 0.2, 0.8), fs, hz(62))
    check("the bend's top is two semitones", abs(cents(f, hz(62))) < 6, f"{cents(f, hz(62)):+.1f} cents")
    x, fs = render([prog("KB", osc1=osc("SINE", fm=(("KBD2", -63), ("OFF", 0))), env4=HOLD)], ["0:on:52:100", "900:end"])
    f1, _ = peak_near(seg(x, fs, 0.2, 0.8), fs, hz(64), 0.2)
    x, fs = render([prog("KB", osc1=osc("SINE", fm=(("KBD2", -63), ("OFF", 0))), env4=HOLD)], ["0:on:76:100", "900:end"])
    f2, _ = peak_near(seg(x, fs, 0.2, 0.8), fs, hz(64), 0.2)
    check("KBD2 at -63 holds an oscillator's pitch as the keys go up", abs(cents(f2, f1)) < 40, f"{cents(f2, f1):+.0f} cents over two octaves")

    # ---- envelopes: the manual's chart (T 39: 1.28 s, T 33: 0.64 s), straight lines
    slow = prog("ENV", osc1=osc("SINE"), env4=env(63, 63, 63, 39, 0, 0, 33))
    x, fs = render([slow], ["0:on:60:127", "2000:off:60", "3200:end"])
    m = np.abs(x.mean(axis=1))
    lvl = lambda t: m[int((t - 0.02) * fs):int((t + 0.02) * fs)].max()
    full = lvl(1.8)
    # (the amplifier is not straight: a tenth of its gain is there as soon as it opens, the rest rises with the line)
    check("TIME 1 = 39 reaches the level in 1.28 s, half way up at half the time",
          0.45 < lvl(0.64) / full < 0.65 and lvl(1.33) / full > 0.97 and lvl(1.0) / full < 0.9,
          f"{lvl(0.64) / full:.2f} at 0.64 s, {lvl(1.0) / full:.2f} at 1.0 s, {lvl(1.33) / full:.2f} at 1.33 s")
    check("TIME 4 = 33 is silent 0.64 s after the key", lvl(2.3) / full > 0.3 and lvl(2.72) / full < 0.01,
          f"{lvl(2.3) / full:.2f} at 0.3 s, {lvl(2.72) / full:.4f} at 0.72 s")
    vel = prog("VEL", osc1=osc("SINE"), env4=env(63, 63, 63, 0, 0, 0, 8, lv=63))
    a = rms_db(seg(*render([vel], ["0:on:60:127", "600:end"]), 0.2, 0.5))
    b = rms_db(seg(*render([vel], ["0:on:60:40", "600:end"]), 0.2, 0.5))
    check("LV 63: a soft key is quieter", 6 < a - b < 30, f"{a - b:.1f} dB between velocity 127 and 40")
    cyc = prog("CYC", osc1=osc("SINE"), env4=env(63, 0, 0, 0, 20, 0, 0), cyc=1)
    x, fs = render([cyc], ["0:on:60:127", "10:off:60", "1000:end"])
    check("CYC: the envelope runs its course after a short key", rms_db(seg(x, fs, 0.03, 0.08)) > -40 and rms_db(seg(x, fs, 0.5, 0.9)) < -90)

    # ---- the filter: where it is, how it follows the keys, what resonance does
    # (a saw two octaves down as the source: partials every few Hz. The ROM's noise is a short loop with partials
    # of its own, which the peak would land on)
    res = lambda fc, kbd, q=31: prog("FLT", osc1=osc("SAW", oct=-2), env4=HOLD, fc=fc, q=q, kbd=kbd)
    x, fs = render([res(50, 0)], ["0:on:60:100", "2000:end"])
    f, _ = peak_near(seg(x, fs, 0.3, 1.9), fs, cutoff_hz(50), 0.5)
    check(f"FREQ 50 with resonance rings where the table puts it, {cutoff_hz(50):.0f} Hz", abs(cents(f, cutoff_hz(50))) < 80, f"{f:.0f} Hz")
    x, fs = render([res(10, 63)], ["0:on:48:100", "2000:end"])
    fa, _ = peak_near(seg(x, fs, 0.3, 1.9), fs, cutoff_hz(10 + 48 * 0.9), 0.5)
    x, fs = render([res(10, 63)], ["0:on:60:100", "2000:end"])
    fb, _ = peak_near(seg(x, fs, 0.3, 1.9), fs, 2 * fa, 0.3)
    check("KEYBD 63 moves the cutoff an octave an octave", abs(cents(fb, 2 * fa)) < 100, f"{fa:.0f} Hz at C3, {fb:.0f} Hz at C4")
    cs = []
    for fc in (0, 25, 50, 127):
        x, fs = render([prog("LP", osc1=osc("SAW", oct=-1), env4=HOLD, fc=fc)], ["0:on:48:100", "800:end"])
        cs.append(bright(seg(x, fs, 0.2, 0.7), fs))
    check("a higher FREQ is brighter", cs == sorted(cs) and cs[3] > 3 * cs[0], " ".join(f"{c:.0f}" for c in cs))
    swp = prog("SWP", osc1=osc("SAW", oct=-1), env3=env(63, 0, 0, 0, 30, 0, 0), env4=HOLD, fc=20, fmod=(("ENV3", 63), ("OFF", 0)))
    x, fs = render([swp], ["0:on:48:100", "1200:end"])
    c0 = bright(seg(x, fs, 0.0, 0.08), fs)
    c1 = bright(seg(x, fs, 0.8, 1.1), fs)
    check("an envelope on the cutoff opens and closes it", c0 > 2 * c1, f"{c0:.0f} Hz at the start, {c1:.0f} Hz after")

    # ---- sync and AM
    syn = lambda s: prog("SYN", osc1=osc("SAW", level=0), osc2=osc("SAW", semi=7), env4=HOLD, sync=s)
    x, fs = render([syn(1)], ["0:on:48:100", "900:end"])
    f, a = peak_near(seg(x, fs, 0.2, 0.8), fs, hz(48))
    x, fs = render([syn(0)], ["0:on:48:100", "900:end"])
    g, b = peak_near(seg(x, fs, 0.2, 0.8), fs, hz(48))
    check("a synced oscillator 2 repeats at oscillator 1's pitch", abs(cents(f, hz(48))) < 6 and a > 20 * b)
    am = lambda a_: prog("AM", osc1=osc("SINE", oct=1, semi=7), osc2=osc("SINE"), env4=HOLD, am=a_)
    x, fs = render([am(1)], ["0:on:60:100", "900:end"])
    _, lo = peak_near(seg(x, fs, 0.2, 0.8), fs, hz(79) - hz(60))
    _, up = peak_near(seg(x, fs, 0.2, 0.8), fs, hz(79) + hz(60))
    _, o1 = peak_near(seg(x, fs, 0.2, 0.8), fs, hz(79))
    check("AM: the sum and the difference of the two pitches, oscillator 1 itself silent", lo > 0.005 and up > 0.005 and o1 < lo / 20)

    # ---- voices
    pad = prog("PAD", osc1=osc("SINE"), env4=env(63, 63, 63, 0, 0, 0, 30))
    x, fs = render([pad], [f"{20 * i}:on:{48 + i}:100" for i in range(12)] + ["1000:cc:123:0", "3000:end"])
    check("twelve keys on eight voices, then all notes off", rms_db(seg(x, fs, 0.5, 0.9)) > -30 and rms_db(seg(x, fs, 2.5, 2.9)) < -90)
    x, fs = render([pad], ["0:on:60:100", "0:cc:64:127", "100:off:60", "1000:cc:64:0", "2500:end"])
    check("the sustain pedal holds a released key", rms_db(seg(x, fs, 0.6, 0.9)) > -30 and rms_db(seg(x, fs, 2.0, 2.4)) < -90)
    mono = prog("MONO", osc1=osc("SINE"), env4=HOLD, mono=1, glide=30)
    x, fs = render([mono], ["0:on:48:100", "500:on:60:100", "1500:off:60", "2500:off:48", "2700:end"])
    fa, _ = peak_near(seg(x, fs, 0.2, 0.45), fs, hz(48))
    fb, _ = peak_near(seg(x, fs, 1.2, 1.45), fs, hz(60))
    fc_, _ = peak_near(seg(x, fs, 2.2, 2.45), fs, hz(48))
    mid = listen.describe(seg(x, fs, 0.55, 0.65), fs)["pitch"]
    check("mono: the second key glides up, its release glides back", abs(cents(fa, hz(48))) < 8 and abs(cents(fb, hz(60))) < 8
          and abs(cents(fc_, hz(48))) < 8 and hz(48) * 1.03 < mid < hz(60) * 0.97, f"{mid:.0f} Hz on the way")
    lay = [prog("A", osc1=osc("SINE"), env4=HOLD, layer=1), prog("B", osc1=osc("SINE", oct=1, semi=7), env4=HOLD)]
    x, fs = render(lay, ["0:on:60:100", "900:end"])
    _, a = peak_near(seg(x, fs, 0.2, 0.8), fs, hz(60))
    _, b = peak_near(seg(x, fs, 0.2, 0.8), fs, hz(79))
    check("a layer plays both programs", a > 0.01 and b > 0.01)
    spl = [prog("A", osc1=osc("SINE"), env4=HOLD, split=(1, 60, 1)), prog("B", osc1=osc("SINE", oct=1), env4=HOLD)]
    x, fs = render(spl, ["0:on:55:100", "0:on:64:100", "900:end"])
    _, a = peak_near(seg(x, fs, 0.2, 0.8), fs, hz(55))
    _, b = peak_near(seg(x, fs, 0.2, 0.8), fs, hz(76))
    _, c = peak_near(seg(x, fs, 0.2, 0.8), fs, hz(64))
    check("a split plays the other program above its point", a > 0.01 and b > 0.01 and c < a / 30)
    # ---- the eight parts (the ESQ-1's tracks): a program each, their own controllers, the voices shared
    two = [prog("A", osc1=osc("SINE"), env4=HOLD), prog("B", osc1=osc("SINE", oct=1, semi=7), env4=HOLD)]
    x, fs = render(two, ["0:part:3", "0:prog:1", "0:on:60:100", "0:part:0", "0:on:60:100", "500:part:3", "500:off:60", "1400:end"])
    _, a = peak_near(seg(x, fs, 0.2, 0.45), fs, hz(60))
    _, b = peak_near(seg(x, fs, 0.2, 0.45), fs, hz(79))
    _, a2 = peak_near(seg(x, fs, 0.9, 1.3), fs, hz(60))
    _, b2 = peak_near(seg(x, fs, 0.9, 1.3), fs, hz(79))
    check("two parts play the same key with their own programs, and a key's end is its part's", a > 0.01 and b > 0.01
          and a2 > 0.01 and b2 < a2 / 100)
    x, fs = render(two, ["0:part:1", "0:prog:1", "0:bend:8191", "0:cc:7:32", "0:on:60:100", "0:part:0", "0:on:60:100", "900:end"])
    fa, a = peak_near(seg(x, fs, 0.2, 0.8), fs, hz(60))
    fb, b = peak_near(seg(x, fs, 0.2, 0.8), fs, hz(81))
    check("a part's bend and level are its own", abs(cents(fa, hz(60))) < 6 and abs(cents(fb, hz(81))) < 8 and 0.15 < b / a < 0.4,
          f"{fb:.0f} Hz, level {b / a:.2f}")
    x, fs = render([pad], ["0:part:2", "0:prog:0", "0:cc:64:127", "0:on:60:100", "100:off:60", "0:part:0", "100:on:72:100", "200:off:72",
                           "200:cc:123:0", "2500:end"])
    _, a = peak_near(seg(x, fs, 2.0, 2.4), fs, hz(60))
    _, b = peak_near(seg(x, fs, 2.0, 2.4), fs, hz(72))
    check("a part's pedal holds its notes; another part's all notes off leaves them", a > 0.01 and b < a / 100)
    x, fs = render([pad], [f"{10 * i}:{w}" for i in range(12) for w in (f"part:{i % 8}", "prog:0", f"on:{48 + i}:100")] + ["1000:end"])
    n = sum(peak_near(seg(x, fs, 0.4, 0.9), fs, hz(48 + i), 0.02)[1] > 0.003 for i in range(12))   # (a semitone is 6 %)
    check("twelve keys over eight parts share the eight voices", n == 8, f"{n} sound")

    pan = lambda p: prog("PAN", osc1=osc("SINE"), env4=HOLD, pan=p)
    r = [listen.describe(seg(*render([pan(p)], ["0:on:60:100", "600:end"]), 0.2, 0.5), 44100)["right"] for p in (0, 8, 15)]
    check("PAN 0, 8, 15 is left, centre, right", r[0] < 0.02 and abs(r[1] - 0.5) < 0.02 and r[2] > 0.98, " ".join(f"{v:.2f}" for v in r))
    vib = prog("VIB", osc1=osc("SINE", fm=(("LFO1", 5), ("OFF", 0))), env4=HOLD, lfo1=lfo(20, "TRI", 0, 0, 0, "WHEEL"))
    x, fs = render([vib], ["0:on:69:100", "0:cc:1:127", "2000:end"])
    m = x.mean(axis=1)
    z = np.nonzero((m[:-1] < 0) & (m[1:] >= 0))[0]
    inst = fs / np.diff(z)
    dev = max(abs(cents(inst[50:].max(), 440)), abs(cents(inst[50:].min(), 440)))
    check("the wheel's vibrato at depth 5 is about 60 cents either way", 40 < dev < 85, f"{dev:.0f} cents")

    # ---- the same samples whatever the size of the blocks it is asked for
    ev = ["0:on:48:100", "128:on:55:90", "256:on:64:80", "768:off:48", "1024:off:55", "1280:off:64", "2000:end"]
    bank = from_sysex(fac)
    TMP.mkdir(parents=True, exist_ok=True)
    outs = []
    for blk in (256, 64, 1):
        envv = dict(os.environ, ESQ_HOST_BLOCK=str(blk))
        subprocess.run([str(HOST), str(ROOT / "build/factory.bin"), "10", str(TMP / f"b{blk}.wav"), *ev], check=True, env=envv)
        outs.append((TMP / f"b{blk}.wav").read_bytes())
    check("blocks of 256, 64 and 1 frame give the same samples (events on block borders)", outs[0] == outs[1] == outs[2])
    check(f"the bank has {len(bank)} programs", len(bank) == 40)

    # ---- a data cassette: forty programs to a tape's recording and back (tools/esq_tape.py)
    r = subprocess.run([sys.executable, str(ROOT / "tools/esq_tape.py"), "--encode", str(ROOT / "build/factory.bin"), str(TMP / "tape.wav")], capture_output=True, text=True)
    r2 = subprocess.run([sys.executable, str(ROOT / "tools/esq_tape.py"), str(TMP / "tape.wav"), str(TMP / "tape.bnk")], capture_output=True, text=True)
    check("forty programs as a data cassette's recording come back as they were", r.returncode == 0 and r2.returncode == 0
          and (TMP / "tape.bnk").read_bytes() == (ROOT / "build/factory.bin").read_bytes()[:4080], (r.stderr + r2.stderr).strip()[:200])

    # ---- the page's pack builder (site/esq1pack.js, under Node) makes tools/esq_pack.py's bytes: from made-up
    # ROMs and songs, and from the SQ-80's own where rec/ and rom/ have them
    import random, shutil
    if shutil.which("node") is None:
        print("skip the page's pack builder: no node")
    else:
        import esq_pack as P
        subprocess.run([sys.executable, str(ROOT / "tools/site_files.py")], check=True, capture_output=True)
        js = lambda *a: subprocess.run(["node", str(ROOT / "tests/pack_js.mjs"), str(ROOT / "build/site/esq1pack.js"), *map(str, a)],
                                       capture_output=True, text=True)
        rnd = random.Random(1986)
        d = TMP / "jsrom"
        d.mkdir(exist_ok=True)
        for i in range(3):                              # (no ROM 4: its waves are left out, and said so)
            (d / f"{2202 + i}.bin").write_bytes(bytes(rnd.randrange(256) for _ in range(65536)))
        sng = bytearray(65536 + 512)
        for i in range(80):
            sng[65536 + 0xD9 + i] = 0xFF
        at = 300
        for n, progs in ((0, [3, 0xFF, 17, 39, 0xFF, 0xFF, 0xFF, 8]), (5, [1, 2, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF])):
            body = bytes([0, 2, n, 0, 0, 0x8A, 120]) + b"".join(bytes([pr, 0x70, 0x7E]) for pr in progs) + bytes([39, 0xF8, 12, 0xF5, 84, 0xF3])
            sng[at:at + 2 + len(body)] = bytes([(len(body) + 2) >> 8, (len(body) + 2) & 255]) + body
            sng[65536 + 0x39 + 2 * n], sng[65536 + 0x3A + 2 * n], sng[65536 + 0xD9 + n] = at >> 8, at & 255, 0
            at += 2 + len(body) + 7
        song = bytes([0, 16, 0, 0, 62, 3, 0, 1, 0, 5, 2, 0xFE, 0, 1, 0, 0xF3])   # song 2: sequences 0, 5, 0
        sng[at:at + len(song)] = song
        sng[65536 + 0x39 + 124], sng[65536 + 0x3A + 124], sng[65536 + 0x115 + 2] = at >> 8, at & 255, 0
        sng[65536 + 0x129 + 12:65536 + 0x129 + 18] = b"MADEUP"
        bank = bytearray(rnd.randrange(256) for _ in range(4080))
        for pr in range(40):
            for o in range(3):
                bank[pr * 102 + 58 + 10 * o + 5] = rnd.randrange(75)
        (TMP / "js.sqpack").write_bytes(bytes(sng) + bytes(bank))
        same, said = [], ""
        for what, waves in ((2, "song"), (25, "song"), (2, "none"), (0, "rom1")):
            song_file = "-" if waves == "rom1" else TMP / "js.sqpack"
            want, notes = P.build(P.roms(d), None if waves == "rom1" else bytes(sng), bytes(bank), what, True, waves)
            r = js("pack", d, song_file, what, 1, waves, TMP / "js.esqp")
            same.append(r.returncode == 0 and (TMP / "js.esqp").read_bytes() == want and r.stdout.strip().splitlines() == notes)
            said = said or r.stderr.strip()[:200]
        check("the page's pack builder and tools/esq_pack.py make the same packs (made-up ROMs and songs)", all(same), f"{same} {said}")
        real = sorted((ROOT / "rec/sq80").glob("*/*.sqpack"))
        if real and all((ROOT / "rom" / f"{2202 + i}.bin").exists() for i in range(4)):
            same = []
            for f in real:
                s_, b_ = P.read_song(f)
                for what in (P.songs(s_)[0], P.songs(s_)[-1]):
                    want, _n = P.build(P.roms(ROOT / "rom"), s_, b_, what, True)
                    r = js("pack", ROOT / "rom", f, what, 1, "song", TMP / "js.esqp")
                    same.append(r.returncode == 0 and (TMP / "js.esqp").read_bytes() == want)
                    ok_fit = len(want) - 12 - 4 * want[7] - 512 - 4080 <= P.POOL - 512
                    same.append(ok_fit)
            check(f"and for the SQ-80's own songs with its ROMs ({len(real)} files): the same, and each fits the module", all(same))
            dumps = sorted((ROOT / "rec/sq80").glob("vsd-*.gz"))
            same = []
            for g in dumps:
                out = TMP / "jsdisk" / g.stem
                shutil.rmtree(out, ignore_errors=True)
                r = js("files", g, out)
                same.append(r.returncode == 0 and {q.read_bytes() for q in out.glob("*.sqpack")}
                            == {q.read_bytes() for q in (ROOT / "rec/sq80" / g.stem).glob("*.sqpack")})
            if dumps:
                check("the page reads a disk's dump as tools/sq80_disk.py does", all(same))

    # ---- the module's own logic, with a host of stubs (tests/module_test.c), under the sanitizers
    dock = next((d for d in (ROOT / "build/dock/firmware/dock", Path.home() / "work/fm1-harbor-proc/firmware/dock",
                             Path(os.environ.get("DOCK", "/nonexistent")) / "firmware/dock") if (d / "hb_module.h").exists()), None)
    if dock is None:
        print("skip the module's test: no fm1-dock checkout for hb_module.h (./build.sh module, or DOCK)")
    else:
        # (natively: a Rosetta-translated python would start the x86-64 slice of Apple's cc, without its sanitizers)
        tr = subprocess.run(["sysctl", "-n", "sysctl.proc_translated"], capture_output=True, text=True).stdout.strip()
        subprocess.run([*(["arch", "-arm64"] if tr == "1" else []), "cc", "-std=c99", "-O1", "-g", "-fsanitize=address,undefined", "-Wall", "-Wextra", "-Wno-unused-function",
                        "-Wno-unused-parameter", "-Wno-constant-logical-operand", f"-I{ROOT / 'engine'}", f"-I{dock}",
                        "-o", str(TMP / "module_test"), str(ROOT / "tests/module_test.c"), str(ROOT / "engine/esq_engine.c")], check=True)
        r = subprocess.run([str(TMP / "module_test"), str(ROOT / "build/factory.syx")], capture_output=True, text=True)
        print(r.stdout.rstrip().replace("\n\nall passed", "") + r.stderr.rstrip())
        check("the module: panel, MIDI, SysEx in, SAVE and a restart (tests/module_test.c)", r.returncode == 0)

    print(f"\n{len(fails)} failed" if fails else "\nall passed")
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
