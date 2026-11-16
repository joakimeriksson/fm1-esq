# SPDX-License-Identifier: GPL-3.0-only
"""An ESQ-1 program in Python: the 102 bytes the ESQ-1 keeps and sends (the manual's "Program Control Block"),
the same layout engine/esq_engine.c's esq_unpack / esq_pack read and write, and the SysEx around them."""

SRC = ["LFO1", "LFO2", "LFO3", "ENV1", "ENV2", "ENV3", "ENV4", "VEL", "VEL2", "KBD", "KBD2", "WHEEL", "PEDAL",
       "XCTRL", "PRESS", "OFF"]
LFO_WAVE = ["TRI", "SAW", "SQR", "NOISE"]
WAVES = ["SAW", "BELL", "SINE", "SQUARE", "PULSE", "NOISE1", "NOISE2", "NOISE3", "BASS", "PIANO", "EL PNO",
         "VOICE1", "VOICE2", "KICK", "REED", "ORGAN", "SYNTH1", "SYNTH2", "SYNTH3", "FORMT1", "FORMT2", "FORMT3",
         "FORMT4", "FORMT5", "PULSE2", "SQR 2", "4 OCTS", "PRIME", "BASS 2", "E PNO2", "OCTAVE", "OCT+5"]


def src(s):
    return SRC.index(s) if isinstance(s, str) else s


def env(l1=0, l2=0, l3=0, t1=0, t2=0, t3=0, t4=0, lv=0, t1v=0, tk=0, lx=0, r2=0):
    return dict(l=[l1, l2, l3], t=[t1, t2, t3, t4], lv=lv, t1v=t1v, tk=tk, lx=lx, r2=r2)


def lfo(freq=20, wave="TRI", l1=0, l2=0, delay=0, mod="OFF", reset=0, human=0):
    return dict(freq=freq, wave=LFO_WAVE.index(wave), l1=l1, l2=l2, delay=delay, mod=src(mod), reset=reset,
                human=human)


def osc(wave="SAW", oct=0, semi=0, fine=0, level=63, on=1, fm=(("OFF", 0), ("OFF", 0)), am=(("OFF", 0), ("OFF", 0))):
    return dict(semi=(oct + 3) * 12 + semi, fine=fine, wave=WAVES.index(wave) if isinstance(wave, str) else wave,
                fm_src=[src(fm[0][0]), src(fm[1][0])], fm_amt=[fm[0][1], fm[1][1]], level=level, on=on,
                am_src=[src(am[0][0]), src(am[1][0])], am_amt=[am[0][1], am[1][1]])


OFF = osc(level=0, on=0)


def prog(name, osc1=None, osc2=None, osc3=None, env1=None, env2=None, env3=None, env4=None, lfo1=None, lfo2=None,
         lfo3=None, fc=127, q=0, kbd=0, fmod=(("OFF", 0), ("OFF", 0)), dca4=63, pan=8, panmod=("OFF", 0), glide=0,
         am=0, sync=0, mono=0, vc=0, env_rst=1, wave_rst=0, cyc=0, split=None, layer=None, split_layer=None):
    """split: (program number, point, upper?) ; layer / split_layer: a program number"""
    return dict(name=name, osc=[osc1 or osc(), osc2 or OFF, osc3 or OFF],
                env=[env1 or env(), env2 or env(), env3 or env(), env4 or env(63, 63, 63, 0, 0, 0, 12)],
                lfo=[lfo1 or lfo(), lfo2 or lfo(), lfo3 or lfo()], fc=fc, q=q, kbd=kbd,
                fc_src=[src(fmod[0][0]), src(fmod[1][0])], fc_amt=[fmod[0][1], fmod[1][1]], dca4=dca4, pan=pan,
                pan_src=src(panmod[0]), pan_amt=panmod[1], glide=glide, am=am, sync=sync, mono=mono, vc=vc,
                env_rst=env_rst, wave_rst=wave_rst, cyc=cyc,
                split_on=1 if split else 0, split_prog=split[0] if split else 0, split_point=split[1] if split else 60,
                split_dir=split[2] if split else 0, layer_on=1 if layer is not None else 0, layer_prog=layer or 0,
                sl_on=1 if split_layer is not None else 0, sl_prog=split_layer or 0)


def pack(p):
    b = bytearray(102)
    b[0:6] = p["name"].upper().ljust(6)[:6].encode("ascii")
    for i, e in enumerate(p["env"]):
        q = 6 + 10 * i
        for k in range(3):
            assert -63 <= e["l"][k] <= 63
            b[q + k] = (e["l"][k] * 2) & 0xFF
        for k in range(4):
            assert 0 <= e["t"][k] <= 63
            b[q + 3 + k] = e["t"][k]
        b[q + 6] |= e["r2"] << 7
        b[q + 7] = e["lv"] << 2 | e["lx"]
        b[q + 8] = e["t1v"]
        b[q + 9] = e["tk"]
    for i, l in enumerate(p["lfo"]):
        q = 46 + 4 * i
        b[q] = l["wave"] << 6 | l["freq"]
        b[q + 1] = (l["mod"] >> 2) << 6 | l["l1"]      # the source's high half is in L1's byte
        b[q + 2] = (l["mod"] & 3) << 6 | l["l2"]
        b[q + 3] = l["reset"] << 7 | l["human"] << 6 | l["delay"]
    for i, o in enumerate(p["osc"]):
        q = 58 + 10 * i
        assert 0 <= o["semi"] <= 107 and 0 <= o["fine"] <= 31 and 0 <= o["level"] <= 63
        b[q] = o["semi"]
        b[q + 1] = o["fine"] << 3
        b[q + 2] = o["fm_src"][1] << 4 | o["fm_src"][0]
        b[q + 3] = (o["fm_amt"][0] * 2) & 0xFF
        b[q + 4] = (o["fm_amt"][1] * 2) & 0xFF
        b[q + 5] = o["wave"]
        b[q + 6] = o["on"] << 7 | o["level"] << 1
        b[q + 7] = o["am_src"][1] << 4 | o["am_src"][0]
        b[q + 8] = (o["am_amt"][0] * 2) & 0xFF
        b[q + 9] = (o["am_amt"][1] * 2) & 0xFF
    m = 88
    b[m] = p["am"] << 7 | p["dca4"] << 1
    b[m + 1] = p["sync"] << 7 | p["fc"]
    b[m + 2] = p["q"]
    b[m + 3] = p["fc_src"][1] << 4 | p["fc_src"][0]
    b[m + 4] = p["vc"] << 7 | (p["fc_amt"][0] & 0x7F)
    b[m + 5] = p["mono"] << 7 | (p["fc_amt"][1] & 0x7F)
    b[m + 6] = p["env_rst"] << 7 | p["kbd"] << 1
    b[m + 7] = p["wave_rst"] << 7 | p["glide"]
    b[m + 8] = p["split_dir"] << 7 | p["split_point"]
    b[m + 9] = p["layer_on"] << 7 | p["layer_prog"]
    b[m + 10] = p["split_on"] << 7 | p["split_prog"]
    b[m + 11] = p["sl_on"] << 7 | p["sl_prog"]
    b[m + 12] = p["pan"] << 4 | p["pan_src"]
    b[m + 13] = p["cyc"] << 7 | (p["pan_amt"] & 0x7F)
    return bytes(b)


def s7(v):
    return ((v & 0x7F) ^ 0x40) - 0x40


def s8h(v):
    return (v - 256 if v & 0x80 else v) >> 1


def unpack(b):
    p = dict(name=bytes(b[0:6]).decode("ascii", "replace"), env=[], lfo=[], osc=[])
    for i in range(4):
        q = b[6 + 10 * i:16 + 10 * i]
        p["env"].append(dict(l=[s8h(q[0]), s8h(q[1]), s8h(q[2])], t=[q[3] & 63, q[4] & 63, q[5] & 63, q[6] & 63],
                             r2=q[6] >> 7, lv=q[7] >> 2, lx=q[7] & 1, t1v=q[8] & 63, tk=q[9] & 63))
    for i in range(3):
        q = b[46 + 4 * i:50 + 4 * i]
        p["lfo"].append(dict(wave=q[0] >> 6, freq=q[0] & 63, mod=(q[1] >> 6) << 2 | (q[2] >> 6), l1=q[1] & 63,
                             l2=q[2] & 63, reset=q[3] >> 7, human=(q[3] >> 6) & 1, delay=q[3] & 63))
    for i in range(3):
        q = b[58 + 10 * i:68 + 10 * i]
        p["osc"].append(dict(semi=q[0] & 127, fine=q[1] >> 3, fm_src=[q[2] & 15, q[2] >> 4],
                             fm_amt=[s8h(q[3]), s8h(q[4])], wave=q[5], on=q[6] >> 7, level=(q[6] >> 1) & 63,
                             am_src=[q[7] & 15, q[7] >> 4], am_amt=[s8h(q[8]), s8h(q[9])]))
    m = b[88:102]
    p.update(am=m[0] >> 7, dca4=(m[0] >> 1) & 63, sync=m[1] >> 7, fc=m[1] & 127, q=m[2] & 31,
             fc_src=[m[3] & 15, m[3] >> 4], vc=m[4] >> 7, fc_amt=[s7(m[4]), s7(m[5])], mono=m[5] >> 7,
             env_rst=m[6] >> 7, kbd=(m[6] >> 1) & 63, wave_rst=m[7] >> 7, glide=m[7] & 63, split_dir=m[8] >> 7,
             split_point=m[8] & 127, layer_on=m[9] >> 7, layer_prog=m[9] & 127, split_on=m[10] >> 7,
             split_prog=m[10] & 127, sl_on=m[11] >> 7, sl_prog=m[11] & 127, pan=m[12] >> 4, pan_src=m[12] & 15,
             cyc=m[13] >> 7, pan_amt=s7(m[13]))
    return p


def describe(p):
    L = [f"{p['name']!r}  FC {p['fc']} Q {p['q']} KBD {p['kbd']} mod {SRC[p['fc_src'][0]]}*{p['fc_amt'][0]} "
         f"{SRC[p['fc_src'][1]]}*{p['fc_amt'][1]}  DCA4 {p['dca4']} PAN {p['pan']} {SRC[p['pan_src']]}*{p['pan_amt']}",
         f"  AM {p['am']} SYNC {p['sync']} MONO {p['mono']} GLIDE {p['glide']} VC {p['vc']} ENV {p['env_rst']} "
         f"OSC {p['wave_rst']} CYC {p['cyc']}  split {p['split_on']}/{p['split_prog']}@{p['split_point']} "
         f"layer {p['layer_on']}/{p['layer_prog']}"]
    for i, o in enumerate(p["osc"]):
        w = WAVES[o["wave"]] if o["wave"] < 32 else f"WAV{o['wave']:03d}"
        L.append(f"  OSC{i + 1} {w:7} oct {o['semi'] // 12 - 3:+d} semi {o['semi'] % 12:2} fine {o['fine']:2} "
                 f"fm {SRC[o['fm_src'][0]]}*{o['fm_amt'][0]} {SRC[o['fm_src'][1]]}*{o['fm_amt'][1]}  "
                 f"LEVEL {o['level']:2} {'ON ' if o['on'] else 'OFF'} am {SRC[o['am_src'][0]]}*{o['am_amt'][0]} "
                 f"{SRC[o['am_src'][1]]}*{o['am_amt'][1]}")
    for i, e in enumerate(p["env"]):
        L.append(f"  ENV{i + 1} L {e['l'][0]:+3} {e['l'][1]:+3} {e['l'][2]:+3}  T {e['t'][0]:2} {e['t'][1]:2} "
                 f"{e['t'][2]:2} {e['t'][3]:2}{'R' if e['r2'] else ' '}  LV {e['lv']}{'X' if e['lx'] else 'L'} "
                 f"T1V {e['t1v']} TK {e['tk']}")
    for i, l in enumerate(p["lfo"]):
        L.append(f"  LFO{i + 1} FREQ {l['freq']:2} {LFO_WAVE[l['wave']]:5} L1 {l['l1']:2} DELAY {l['delay']:2} "
                 f"L2 {l['l2']:2} MOD {SRC[l['mod']]} reset {l['reset']} human {l['human']}")
    return "\n".join(L)


# ---- SysEx: F0 0F 02 0n, 01 one program / 02 all forty, each byte as two nybbles (low first), F7
def sysex(progs, channel=0):
    body = b"".join(progs)
    out = bytearray([0xF0, 0x0F, 0x02, channel & 15, 0x01 if len(progs) == 1 else 0x02])
    for v in body:
        out += bytes([v & 15, v >> 4])
    out.append(0xF7)
    return bytes(out)


def from_sysex(data):
    """the programs (102 bytes each) in a file of ESQ-1 SysEx messages, or in a raw file of them"""
    progs, i = [], 0
    if data[:1] != b"\xf0":
        return [bytes(data[k:k + 102]) for k in range(0, len(data) - 101, 102)]
    while i < len(data):
        if data[i] == 0xF0 and data[i + 1:i + 3] == b"\x0f\x02" and data[i + 4] in (1, 2):
            j = data.index(0xF7, i)
            nyb = data[i + 5:j]
            raw = bytes(nyb[k] | nyb[k + 1] << 4 for k in range(0, len(nyb) - 1, 2))
            progs += [raw[k:k + 102] for k in range(0, len(raw) - 101, 102)]
            i = j + 1
        else:
            i += 1
    return progs
