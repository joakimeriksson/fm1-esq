#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""The built-in programs: engine/esq_patches.h, build/factory.bin (102 bytes each) and build/factory.syx
(what an ESQ-1 takes as an All Program Dump). Written for this port in the ESQ-1's own format; they are not
Ensoniq's factory programs."""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from esq_pcb import env, lfo, osc, pack, prog, sysex

ROOT = Path(__file__).resolve().parent.parent
WHEEL = lfo(22, "TRI", 0, 0, 0, "WHEEL", human=1)   # LFO 1 as the wheel's vibrato, as the ESQ-1's own programs
VIB = (("LFO1", 4), ("OFF", 0))

# shorthands
def fm(a=("OFF", 0), b=("OFF", 0)):
    return (a, b)


VEL_AMP = dict(lv=30)                               # an amplifier that follows the velocity a little
HOLD = env(63, 63, 63, 0, 0, 0, 12)                 # an organ's on / off


def adsr(a, d, s, r, peak=63, **kw):                # the ESQ-1's two-stage decay as one
    mid = (peak + s) // 2 if s < peak else peak
    return env(peak, mid if d else s, s, a, max(d - 6, 0), d, r, **kw)


PROGS = [
    # ---- bank 1: keys
    prog("EPIANO", osc1=osc("EL PNO", level=0, am=fm(("ENV2", 60))), osc2=osc("E PNO2", oct=1, fine=3, level=0, am=fm(("ENV1", 40))),
         osc3=osc("SINE", oct=-1, level=30, fm=VIB),
         env1=env(63, 10, 0, 0, 22, 30, 15, lv=50, tk=20), env2=env(63, 45, 0, 0, 30, 54, 20, lv=30, tk=15),
         env3=env(63, 20, 0, 0, 25, 45, 20, lv=55), env4=env(63, 50, 0, 0, 38, 56, 24, lv=35, tk=25), lfo1=WHEEL,
         lfo2=lfo(9, "TRI", 30, 30), fc=34, kbd=22, fmod=(("ENV3", 40), ("OFF", 0)), panmod=("LFO2", 28), vc=1),
    prog("PIANO", osc1=osc("PIANO", level=58), osc2=osc("PIANO", fine=2, level=54),
         osc3=osc("SYNTH3", oct=-2, semi=3, level=0, fm=fm(("KBD2", -63)), am=fm(("ENV2", 55))),
         env2=env(63, 0, 0, 0, 12, 0, 0, lv=30), env3=env(63, 34, 6, 0, 44, 60, 26, lv=60, tk=40),
         env4=env(63, 42, 0, 0, 44, 61, 24, lv=45, tk=40), lfo1=WHEEL, fc=38, kbd=12, fmod=(("ENV3", 58), ("OFF", 0)),
         panmod=("KBD2", 30), vc=1, wave_rst=1),
    prog("ORGAN", osc1=osc("ORGAN", oct=-1, level=50, am=fm(("LFO2", 10))), osc2=osc("4 OCTS", level=40, fine=2, am=fm(("LFO2", -10))),
         osc3=osc("OCT+5", oct=1, level=0, am=fm(("ENV1", 40))), env1=env(63, 0, 0, 0, 14, 0, 0), env4=HOLD,
         lfo1=WHEEL, lfo2=lfo(38, "TRI", 0, 40, 0, "WHEEL"), fc=70, kbd=30, panmod=("LFO2", 20), env_rst=0),
    prog("CLAV", osc1=osc("PULSE", oct=-1, level=56), osc2=osc("PULSE2", fine=2, level=40), osc3=osc("REED", oct=-1, level=30),
         env3=env(63, 50, 18, 0, 20, 40, 8, lv=30), env4=env(63, 50, 0, 0, 30, 50, 6, lv=30, tk=20), lfo1=WHEEL,
         fc=18, q=8, kbd=24, fmod=(("ENV3", 58), ("VEL", 12)), vc=1),
    prog("HARPSI", osc1=osc("PULSE2", level=56), osc2=osc("PULSE2", oct=1, fine=2, level=44), osc3=osc("SQR 2", oct=-1, level=30),
         env3=env(63, 30, 10, 0, 30, 48, 8), env4=env(63, 45, 0, 0, 34, 54, 8, tk=25), fc=40, q=2, kbd=30,
         fmod=(("ENV3", 45), ("OFF", 0)), vc=1),
    prog("MARIMB", osc1=osc("SINE", level=0, am=fm(("ENV4", 63))), osc2=osc("SINE", oct=2, level=0, am=fm(("ENV2", 50))),
         osc3=osc("SQR 2", oct=3, level=0, am=fm(("ENV1", 20))), env1=env(63, 0, 0, 0, 6, 0, 0), env2=env(63, 0, 0, 0, 16, 0, 0, lv=40),
         env4=env(63, 20, 0, 0, 24, 36, 20, lv=30, tk=30), fc=30, kbd=56, fmod=(("ENV2", 20), ("OFF", 0)), cyc=1, vc=1),
    prog("VIBES", osc1=osc("SINE", level=58, am=fm(("LFO2", 14))), osc2=osc("BELL", oct=1, level=0, am=fm(("ENV2", 34))),
         osc3=osc("SINE", oct=2, level=0, am=fm(("ENV2", 24))), env2=env(63, 12, 0, 0, 20, 40, 20, lv=40),
         env4=env(63, 48, 0, 0, 40, 60, 34, lv=30, tk=20), lfo1=WHEEL, lfo2=lfo(21, "TRI", 0, 50, 8), fc=90, kbd=20,
         panmod=("LFO2", 30)),
    prog("TINES", osc1=osc("E PNO2", level=56), osc2=osc("BELL", oct=2, level=0, am=fm(("ENV1", 30))),
         osc3=osc("EL PNO", oct=-1, fine=3, level=44), env1=env(63, 0, 0, 0, 20, 0, 10, lv=50),
         env4=env(63, 40, 0, 0, 36, 58, 26, lv=40, tk=20), lfo1=WHEEL, fc=60, kbd=30, fmod=(("VEL", 30), ("OFF", 0)), vc=1),
    prog("STEELD", osc1=osc("SINE", level=63), osc2=osc("SINE", oct=1, semi=7, level=60), osc3=osc("BELL", oct=1, level=0, am=fm(("ENV2", 40))),
         env2=env(63, 10, 0, 0, 24, 40, 20, lv=30), env4=env(63, 30, 0, 0, 30, 50, 24, lv=30, tk=20), fc=100, am=1, vc=1),
    prog("KOTO", osc1=osc("PIANO", oct=-1, level=58, fm=fm(("ENV1", 3))), osc2=osc("SQR 2", level=30, fm=fm(("ENV1", 3))),
         osc3=osc("NOISE2", oct=2, level=0, am=fm(("ENV2", 30))), env1=env(20, 0, 0, 0, 14, 0, 0), env2=env(63, 0, 0, 0, 8, 0, 0),
         env3=env(63, 22, 0, 0, 30, 50, 20, lv=50), env4=env(63, 30, 0, 0, 34, 54, 22, lv=30, tk=25), fc=10, q=3, kbd=40,
         fmod=(("ENV3", 60), ("VEL", 10)), vc=1),
    # ---- bank 2: strings, brass, voices
    prog("STRING", osc1=osc("SAW", level=52, fm=fm(("LFO1", 3), ("LFO2", 2))), osc2=osc("SAW", fine=5, level=52, fm=fm(("LFO1", 3), ("LFO2", -2))),
         osc3=osc("SAW", oct=1, fine=3, level=40, fm=fm(("LFO1", 3), ("LFO3", 2))), env3=env(50, 30, 30, 30, 40, 50, 34),
         env4=env(50, 63, 55, 30, 30, 50, 34, lv=20, t1v=20), lfo1=WHEEL, lfo2=lfo(20, "TRI", 0, 18, 18, human=1),
         lfo3=lfo(7, "TRI", 40, 40, human=1), fc=52, q=1, kbd=24, fmod=(("ENV3", 12), ("VEL", 10)), panmod=("LFO3", 30), env_rst=0),
    prog("SLOSTR", osc1=osc("SAW", oct=-1, level=54, fm=fm(("LFO2", 2))), osc2=osc("PIANO", fine=5, level=50, fm=fm(("LFO2", 1))),
         osc3=osc("SAW", fine=3, level=52, fm=fm(("LFO2", 2))), env3=env(60, 20, 20, 44, 44, 60, 38),
         env4=env(45, 63, 50, 40, 30, 60, 38, lv=20), lfo2=lfo(22, "TRI", 0, 20, 20, human=1), lfo3=lfo(6, "TRI", 63, 63, human=1),
         fc=50, q=1, kbd=22, fmod=(("ENV3", 14), ("OFF", 0)), panmod=("LFO3", 50), env_rst=0),
    prog("BRASS", osc1=osc("SAW", oct=-1, level=0, fm=VIB, am=fm(("ENV2", 63))), osc2=osc("REED", oct=-1, fine=1, level=0, fm=VIB, am=fm(("ENV2", 63))),
         osc3=osc("SAW", oct=-1, fine=4, level=0, fm=fm(("LFO1", 4), ("ENV1", 3)), am=fm(("ENV2", 63))),
         env1=env(-30, 0, 0, 0, 12, 0, 0, lv=40), env2=env(63, 50, 45, 0, 50, 63, 30), env3=env(63, 46, 30, 9, 22, 36, 24, lv=33),
         env4=env(63, 63, 63, 2, 24, 63, 22), lfo1=WHEEL, fc=36, q=2, fmod=(("ENV3", 63), ("OFF", 0)), vc=1),
    prog("HORNS", osc1=osc("SAW", level=54, fm=VIB), osc2=osc("SAW", fine=6, level=54, fm=VIB), osc3=osc("PULSE", oct=-1, level=44, fm=VIB),
         env3=env(63, 22, 40, 12, 30, 40, 22, lv=20), env4=env(63, 60, 58, 6, 30, 63, 20, lv=20), lfo1=WHEEL, fc=10, q=5, kbd=36,
         fmod=(("ENV3", 60), ("OFF", 0))),
    prog("SAX", osc1=osc("REED", oct=-1, level=60, fm=fm(("LFO1", 4), ("ENV1", 2))), osc2=osc("REED", oct=-1, fine=2, level=40, fm=VIB),
         osc3=osc("NOISE3", oct=2, level=0, am=fm(("ENV2", 20))), env1=env(-40, 0, 0, 0, 14, 0, 0), env2=env(63, 10, 6, 0, 16, 30, 10),
         env3=env(40, 36, 32, 6, 20, 40, 16, lv=30), env4=env(63, 60, 58, 5, 20, 63, 14, lv=25),
         lfo1=lfo(21, "TRI", 0, 16, 14, "WHEEL", human=1), fc=38, q=3, kbd=10, fmod=(("ENV3", 63), ("PRESS", 20)), mono=1, glide=4),
    prog("FLUTE", osc1=osc("SINE", level=60, fm=VIB), osc2=osc("OCTAVE", level=30, fm=VIB), osc3=osc("NOISE1", oct=1, level=0, am=fm(("ENV2", 34))),
         env2=env(63, 14, 8, 2, 20, 30, 12, lv=30), env4=env(63, 58, 56, 12, 20, 40, 18, lv=30),
         lfo1=lfo(20, "TRI", 0, 14, 12, "WHEEL", human=1), fc=62, kbd=30, fmod=(("ENV2", 20), ("OFF", 0))),
    prog("VOICES", osc1=osc("VOICE1", level=56, fm=fm(("LFO2", 2))), osc2=osc("VOICE2", fine=4, level=50, fm=fm(("LFO2", -2))),
         osc3=osc("VOICE1", oct=1, fine=2, level=30, fm=fm(("LFO3", 2))), env4=env(50, 63, 55, 34, 30, 50, 36, lv=20),
         lfo2=lfo(19, "TRI", 0, 20, 16, human=1), lfo3=lfo(23, "TRI", 0, 16, 12, human=1), fc=74, kbd=20, panmod=("KBD2", 20), env_rst=0),
    prog("CHOIR", osc1=osc("VOICE2", oct=-1, level=56, fm=fm(("LFO2", 2))), osc2=osc("FORMT2", fine=3, level=40, fm=fm(("LFO2", 2))),
         osc3=osc("VOICE1", fine=6, level=50, fm=fm(("LFO3", 3))), env3=env(40, 63, 50, 36, 40, 50, 36),
         env4=env(40, 63, 58, 38, 36, 50, 40, r2=1), lfo2=lfo(20, "TRI", 0, 22, 14, human=1), lfo3=lfo(5, "TRI", 50, 50, human=1),
         fc=44, q=2, kbd=24, fmod=(("ENV3", 20), ("OFF", 0)), panmod=("LFO3", 40), env_rst=0),
    prog("REED", osc1=osc("REED", level=60, fm=VIB), osc2=osc("REED", oct=1, fine=2, level=24, fm=VIB),
         env3=env(50, 40, 36, 4, 20, 30, 12, lv=30), env4=env(63, 60, 58, 3, 20, 63, 12, lv=25), lfo1=lfo(21, "TRI", 0, 12, 10, "WHEEL", human=1),
         fc=44, q=4, kbd=20, fmod=(("ENV3", 40), ("OFF", 0)), mono=1, glide=3),
    prog("ACCORD", osc1=osc("REED", level=50, am=fm(("LFO2", 6))), osc2=osc("REED", fine=7, level=50), osc3=osc("REED", oct=1, fine=3, level=36),
         env4=env(63, 63, 63, 6, 0, 0, 10, lv=20), lfo1=WHEEL, lfo2=lfo(24, "TRI", 30, 30, human=1), fc=72, kbd=20, env_rst=0),
    # ---- bank 3: basses and leads
    prog("BASS", osc1=osc("BASS", oct=-1, level=60), osc2=osc("BASS 2", oct=-1, fine=2, level=50), osc3=osc("PULSE", oct=-2, level=30),
         env3=env(63, 20, 0, 0, 28, 46, 10, lv=50), env4=env(63, 56, 40, 0, 30, 56, 10, lv=30), fc=34, kbd=10,
         fmod=(("ENV3", 50), ("OFF", 0)), vc=1),
    prog("SYNBAS", osc1=osc("SAW", oct=-1, fine=4, level=50), osc2=osc("SAW", oct=-1, level=50), osc3=osc("SQUARE", oct=-2, level=56),
         env2=env(63, 37, 16, 0, 24, 48, 16, t1v=30), env4=env(63, 63, 63, 0, 0, 63, 12, lv=20), fc=16, q=8, kbd=30,
         fmod=(("ENV2", 60), ("VEL", 14))),
    prog("RESBAS", osc1=osc("SAW", oct=-2, level=60), osc2=osc("PULSE", oct=-1, fine=3, level=44),
         env2=env(63, 20, 6, 0, 22, 40, 10), env4=env(63, 60, 50, 0, 20, 50, 8, lv=25), fc=8, q=24, kbd=24,
         fmod=(("ENV2", 63), ("VEL", 20)), mono=1, glide=6),
    prog("SUBBAS", osc1=osc("SINE", oct=-2, level=63), osc2=osc("OCTAVE", oct=-2, level=40), osc3=osc("KICK", oct=-2, level=0, am=fm(("ENV2", 40))),
         env2=env(63, 0, 0, 0, 14, 0, 0), env4=env(63, 60, 56, 0, 20, 40, 10, lv=20), fc=50, kbd=20, mono=1, glide=4),
    prog("SYNC", osc1=osc("SAW", oct=-1, level=30), osc2=osc("SAW", oct=0, level=63, fm=fm(("ENV1", 40), ("WHEEL", 40))), 
         env1=env(63, 20, 10, 0, 30, 50, 10, lv=30), env4=env(63, 63, 63, 0, 0, 0, 12, lv=20),
         lfo1=lfo(22, "TRI", 0, 0, 0, "PRESS"), fc=110, kbd=10, sync=1, mono=1, glide=5, wave_rst=1),
    prog("LEAD", osc1=osc("SAW", oct=-1, level=58, fm=VIB), osc2=osc("SAW", oct=-1, fine=3, level=58, fm=VIB), osc3=osc("SAW", oct=-1, fine=6, level=58, fm=VIB),
         env3=env(63, 63, 63, 0, 12, 63, 30, lv=36, t1v=63), env4=env(63, 63, 63, 0, 18, 63, 8, lv=10), lfo1=WHEEL, fc=40, q=4, kbd=24,
         fmod=(("ENV3", 40), ("OFF", 0)), mono=1, glide=8),
    prog("SQLEAD", osc1=osc("SQUARE", level=60, fm=VIB), osc2=osc("SQUARE", oct=1, fine=3, level=24, fm=VIB),
         env4=env(63, 63, 63, 2, 0, 0, 10, lv=15), lfo1=lfo(21, "TRI", 0, 10, 8, "WHEEL", human=1), fc=64, q=6, kbd=30,
         fmod=(("PRESS", 30), ("VEL", 12)), mono=1, glide=6),
    prog("PLUCK", osc1=osc("SAW", oct=-1, level=56), osc2=osc("PULSE", oct=-1, fine=3, level=50), osc3=osc("SAW", fine=5, level=36),
         env2=env(63, 37, 16, 0, 18, 44, 20, lv=30), env4=env(63, 60, 30, 0, 30, 56, 20, lv=20), fc=4, q=6, kbd=24,
         fmod=(("ENV2", 63), ("KBD", 20))),
    prog("5THS", osc1=osc("OCT+5", oct=-1, level=56, fm=VIB), osc2=osc("SAW", fine=4, level=44, fm=VIB), osc3=osc("SAW", semi=7, fine=2, level=40, fm=VIB),
         env3=env(63, 40, 30, 4, 30, 50, 20), env4=env(63, 63, 60, 3, 20, 50, 18, lv=20), lfo1=WHEEL, fc=30, q=6, kbd=28,
         fmod=(("ENV3", 50), ("OFF", 0))),
    prog("PRIME", osc1=osc("PRIME", level=56), osc2=osc("SYNTH2", fine=4, level=50), osc3=osc("SYNTH3", oct=-1, fine=2, level=44),
         env3=env(63, 30, 44, 10, 36, 50, 30), env4=env(63, 60, 56, 8, 30, 50, 30, lv=20), lfo1=WHEEL, lfo3=lfo(4, "TRI", 50, 50),
         fc=34, q=4, kbd=24, fmod=(("ENV3", 40), ("LFO3", 10)), panmod=("LFO3", 30)),
    # ---- bank 4: pads, bells, drums and noises
    prog("PAD", osc1=osc("SYNTH1", oct=-1, level=52, fm=fm(("LFO2", 2))), osc2=osc("SYNTH3", fine=5, level=48, fm=fm(("LFO2", -2))),
         osc3=osc("SAW", oct=-1, fine=7, level=48), env3=env(30, 63, 40, 40, 50, 60, 40), env4=env(40, 63, 56, 40, 40, 56, 42, r2=1),
         lfo2=lfo(18, "TRI", 0, 20, 10, human=1), lfo3=lfo(3, "TRI", 63, 63), fc=30, q=5, kbd=20, fmod=(("ENV3", 30), ("LFO3", 12)),
         panmod=("LFO3", 40), env_rst=0),
    prog("SWEEP", osc1=osc("PULSE", oct=-1, level=54), osc2=osc("PULSE2", oct=-1, fine=6, level=54), osc3=osc("SAW", fine=3, level=40),
         env3=env(63, 10, 40, 46, 50, 50, 44), env4=env(63, 63, 60, 30, 0, 50, 44), lfo2=lfo(5, "TRI", 50, 50), fc=10, q=18, kbd=20,
         fmod=(("ENV3", 55), ("LFO2", 14)), panmod=("LFO2", -40), env_rst=0),
    prog("FORMNT", osc1=osc("FORMT1", level=0, am=fm(("ENV1", 63))), osc2=osc("FORMT3", level=0, am=fm(("ENV2", 63))),
         osc3=osc("FORMT5", fine=3, level=0, am=fm(("ENV3", 63))), env1=env(63, 0, 0, 0, 40, 0, 20), env2=env(0, 63, 0, 30, 30, 44, 20),
         env3=env(0, 0, 63, 30, 40, 44, 30), env4=env(63, 63, 63, 10, 0, 0, 30, lv=20), lfo1=WHEEL, fc=100, kbd=20),
    prog("BELLS", osc1=osc("BELL", level=60), osc2=osc("BELL", oct=1, fine=4, level=44), osc3=osc("SINE", oct=2, semi=7, level=0, am=fm(("ENV2", 30))),
         env2=env(63, 0, 0, 0, 30, 0, 20), env4=env(63, 46, 0, 0, 44, 62, 44, lv=30, tk=20), lfo1=WHEEL, fc=40, kbd=30,
         fmod=(("ENV4", 50), ("OFF", 0)), panmod=("KBD2", 24)),
    prog("AMBELL", osc1=osc("SINE", oct=1, semi=6, level=63, fm=fm(("ENV1", 2))), osc2=osc("SINE", level=63), osc3=osc("SINE", oct=-1, level=30),
         env1=env(63, 0, 0, 0, 20, 0, 0), env4=env(63, 40, 0, 0, 40, 62, 46, lv=30, tk=20), fc=110, am=1, panmod=("KBD2", 20)),
    prog("GLASS", osc1=osc("BELL", oct=1, level=50, am=fm(("LFO2", 20))), osc2=osc("SINE", oct=2, fine=5, level=40, am=fm(("LFO3", 20))),
         osc3=osc("4 OCTS", level=30), env4=env(40, 63, 40, 20, 40, 60, 46, r2=1), lfo2=lfo(30, "NOISE", 63, 63), lfo3=lfo(26, "NOISE", 63, 63),
         fc=90, kbd=20, panmod=("LFO2", 30), env_rst=0),
    prog("KICK", osc1=osc("KICK", oct=-3, level=63, fm=fm(("ENV1", 30), ("KBD2", -40))), osc2=osc("KICK", oct=-2, level=0, fm=fm(("ENV1", 30), ("KBD2", -40)), am=fm(("ENV2", 50))),
         osc3=osc("NOISE2", oct=1, level=0, am=fm(("ENV2", 30))), env1=env(63, 10, 0, 0, 14, 20, 0), env2=env(63, 0, 0, 0, 8, 0, 0),
         env4=env(63, 30, 0, 0, 18, 28, 0, lv=20), fc=70, fmod=(("ENV4", 30), ("OFF", 0)), cyc=1, vc=1, wave_rst=1),
    prog("SNARE", osc1=osc("NOISE1", oct=-1, level=60), osc2=osc("SINE", oct=-1, level=0, fm=fm(("ENV1", 12), ("KBD2", -50)), am=fm(("ENV2", 60))),
         osc3=osc("NOISE2", oct=2, level=40), env1=env(63, 0, 0, 0, 12, 0, 0), env2=env(63, 10, 0, 0, 14, 20, 0),
         env4=env(63, 24, 0, 0, 16, 28, 0, lv=30), fc=96, q=6, cyc=1, vc=1, wave_rst=1),
    prog("HIHAT", osc1=osc("NOISE2", oct=3, level=60), osc2=osc("NOISE1", oct=2, level=50), osc3=osc("BELL", oct=4, semi=5, level=30),
         env4=env(63, 12, 0, 0, 8, 18, 0, lv=40), fc=127, cyc=1, vc=1),
    prog("WIND", osc1=osc("NOISE1", level=60), osc2=osc("NOISE3", oct=1, level=40), env4=env(63, 63, 63, 40, 0, 0, 44),
         lfo2=lfo(3, "NOISE", 63, 63, human=1), lfo3=lfo(6, "TRI", 40, 40, human=1), fc=50, q=24, kbd=30,
         fmod=(("LFO2", 14), ("WHEEL", 40)), panmod=("LFO3", 40), env_rst=0),
]
assert len(PROGS) == 40 and all(len(p["name"]) <= 6 for p in PROGS)


def main():
    data = [pack(p) for p in PROGS]
    (ROOT / "build").mkdir(exist_ok=True)
    (ROOT / "build/factory.bin").write_bytes(b"".join(data))
    (ROOT / "build/factory.syx").write_bytes(sysex((data + [data[0]] * 40)[:40]))
    L = ["/* SPDX-License-Identifier: GPL-3.0-only */",
         "/* Generated by tools/patches.py: the built-in programs, as the ESQ-1 stores them (102 bytes each). */",
         "#ifndef ESQ_PATCHES_H", "#define ESQ_PATCHES_H", "#include <stdint.h>", "",
         f"#define ESQ_N_FACTORY {len(data)}", "static const uint8_t ESQ_FACTORY[ESQ_N_FACTORY][102] = {"]
    for p, d in zip(PROGS, data):
        L.append(f"    {{ /* {p['name']} */")
        for k in range(0, 102, 24):
            L.append("        " + ",".join(f"0x{v:02x}" for v in d[k:k + 24]) + ",")
        L.append("    },")
    L += ["};", "", "#endif", ""]
    (ROOT / "engine/esq_patches.h").write_text("\n".join(L))
    print(f"patches: {len(data)} programs -> engine/esq_patches.h, build/factory.bin, build/factory.syx")


if __name__ == "__main__":
    main()
