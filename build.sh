#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Build and check the ESQ-1 (README.md).
#   ./build.sh            the tables, the waves, the programs, build/esq_host
#   ./build.sh test       that, and tests/check.py (the engine on this computer; needs uv, for numpy)
#   ./build.sh module     that, and the fm1-dock module: build/esq1.dock, and a dock image for fm1-emu
#   ./build.sh emu [N..]  tests/emu.py: the module on the emulated FM-1 (all forty programs, or the ones named)
#   ./build.sh site       the module for passing on: build/site/esq1.dock, with the stand-in waves whatever is in
#                         rom/, checked to hold none of the ROMs' bytes and to fit a deploy (272 KiB)
#   ./build.sh release    ./build.sh site, and build/release/esq1-VERSION.dock with its notes (site/RELEASE.md)
#   ./build.sh fm1        the module for your own FM-1: build/fm1/esq1.dock, with the ESQ-1's wave ROMs alone (with
#                         the SQ-80's four it is more than a deploy takes); not for passing on
#   ./build.sh fm1song [N [SONG] | waves | own | stop]   tools/fm1_song.py: a song with the waves it plays to the
#                         module on a real FM-1, over USB
#   ./build.sh pack [N [SONG]]   tests/emu_pack.py: the song packs there are; pack N into the running fm1-live, playing
# The module needs fm1-dock's source and its toolchain (Docker on a Mac):
#   DOCK              a fm1-dock checkout (default ~/work/fm1-harbor-proc); it is copied to build/dock and built
#                     there, so nothing is written into the checkout
#   JIELI_TOOLCHAIN   the JieLi toolchain (default ~/.jieli/toolchain)
#   PYTHON            a python3 with Pillow, for fm1-dock's build (default: DOCK/../fm1-harbor/.venv, else python3)
# With rom/esq1wavlo.bin and rom/esq1wavhi.bin (your own dumps of the ESQ-1's wave ROMs) everything is built
# with them; without, with the computed stand-in waves.
set -e
cd "$(dirname "$0")"
ROOT=$(pwd)
DOCK="${DOCK:-$HOME/work/fm1-harbor-proc}"
export JIELI_TOOLCHAIN="${JIELI_TOOLCHAIN:-$HOME/.jieli/toolchain}"
if [ -z "$PYTHON" ]; then
    PYTHON=python3
    [ -x "$DOCK/../fm1-harbor/.venv/bin/python3" ] && PYTHON="$DOCK/../fm1-harbor/.venv/bin/python3"
fi

if [ "${1:-}" = pack ]; then shift; exec uv run -q --with python-rtmidi tests/emu_pack.py "$@"; fi
if [ "${1:-}" = fm1song ]; then shift; exec uv run -q --with python-rtmidi tools/fm1_song.py "$@"; fi

mkdir -p build
python3 tools/gen_tables.py
python3 tools/gen_waves.py --stand-in               # engine/esq_waves.h, the one that is kept
if [ -f rom/esq1wavlo.bin ] && [ -f rom/esq1wavhi.bin ]; then python3 tools/gen_waves.py; else rm -f build/rom/esq_waves.h; fi
python3 tools/patches.py
python3 tools/make_demo.py
cc -std=c99 -O2 -Wall -Wextra -Iengine -o build/esq_host host/esq_host.c engine/esq_engine.c

build_module() {
    [ -d "$DOCK/tools" ] || { echo "build.sh: no fm1-dock checkout in $DOCK (set DOCK)"; exit 1; }
    mkdir -p build/dock
    rsync -a --delete --exclude build --exclude .git --exclude __pycache__ "$DOCK/" build/dock/
    (cd build/dock && HB_MOUNT="$ROOT" "$PYTHON" tools/build.py --no-package --only --modules "$ROOT/esq1")
}

case "${1:-}" in
site)
    rm -f build/rom/esq_waves.h                     # the stand-in, whatever is in rom/
    build_module
    mkdir -p build/site
    cp build/dock/build/modules/esq1.dock build/site/esq1.dock
    python3 tools/gen_waves.py >/dev/null           # (the ROMs' header back for the builds after this one)
    python3 - <<'PY'
import sys
from pathlib import Path
d = Path("build/site/esq1.dock").read_bytes()
bad = []
for f in sorted(Path("rom").glob("*.bin")):
    r = f.read_bytes()
    # (the sampled tables: a computed sine or saw may well come out as the ROM's)
    for at in (0x9800, 0xA600, 0xAA00, 0xD000, 0xE000, 0x0100, 0x4100, 0x8100, 0xC100):
        if at + 64 <= len(r) and len(set(r[at:at + 64])) > 8 and (r[at:at + 64] in d or bytes((v - 128) & 255 for v in r[at:at + 64]) in d):
            bad.append(f"{f.name} at {at:#x}")
if bad:
    sys.exit("build.sh site: the module holds bytes of " + ", ".join(bad))
if len(d) > 272 * 1024:
    sys.exit(f"build.sh site: {len(d)} bytes, more than a deploy takes (272 KiB)")
print(f"build/site/esq1.dock: {len(d)} bytes, the stand-in waves, none of rom/'s bytes in it")
PY
    python3 tools/site_files.py                     # the module's page, next to it
    ;;
fm1)
    [ -f rom/esq1wavlo.bin ] && [ -f rom/esq1wavhi.bin ] || { echo "build.sh fm1: no rom/esq1wavlo.bin, rom/esq1wavhi.bin"; exit 1; }
    mkdir -p build/rom-esq1 build/fm1
    cp rom/esq1wavlo.bin rom/esq1wavhi.bin build/rom-esq1/
    python3 tools/gen_waves.py --rom build/rom-esq1 # the ESQ-1's 32 waves, 64 KB
    build_module
    cp build/dock/build/modules/esq1.dock build/fm1/esq1.dock
    python3 tools/gen_waves.py >/dev/null           # (rom/'s header back for the builds after this one)
    SIZE=$(wc -c < build/fm1/esq1.dock)
    [ "$SIZE" -le 278528 ] || { echo "build.sh fm1: $SIZE bytes, more than a deploy takes (272 KiB)"; exit 1; }
    echo "build/fm1/esq1.dock: $SIZE bytes, the ESQ-1's waves (uv run --with python-rtmidi $DOCK/tools/dock.py deploy build/fm1/esq1.dock)"
    ;;
release)
    VER=$(sed -n 's/.*"version": "\(.*\)",/\1/p' site/esq1.json | head -1)
    [ -n "$VER" ] || { echo "build.sh release: no version in site/esq1.json"; exit 1; }
    [ -z "$(git status --porcelain 2>/dev/null)" ] || echo "build.sh release: the tree has changes that are not committed"
    "$0" site
    mkdir -p build/release
    cp build/site/esq1.dock "build/release/esq1-$VER.dock"
    awk -v v="## $VER" '$0 == v {on = 1; next} /^## / {on = 0} on' site/RELEASE.md > "build/release/esq1-$VER.md"
    [ -s "build/release/esq1-$VER.md" ] || { echo "build.sh release: site/RELEASE.md has no part for $VER"; exit 1; }
    echo "build/release/esq1-$VER.dock ($(wc -c < "build/release/esq1-$VER.dock" | tr -d ' ') bytes), its notes esq1-$VER.md; the tag: git tag -a v$VER"
    ;;
test)
    uv run -q --with numpy tests/check.py
    ;;
module|emu)
    build_module
    cp build/dock/build/modules/esq1.dock build/esq1.dock
    echo "build/esq1.dock (tools/dock.py deploy puts it on an FM-1 with fm1-dock); build/dock/build/fm1-dock_xip.bin for fm1-emu"
    if [ "$1" = emu ]; then shift; "$PYTHON" tests/emu.py "$@"; fi
    ;;
esac
