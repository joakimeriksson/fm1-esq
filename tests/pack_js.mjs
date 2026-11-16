// SPDX-License-Identifier: GPL-3.0-only
// site/esq1pack.js under Node, for tests/check.py to hold against tools/esq_pack.py and tools/sq80_disk.py:
//   node tests/pack_js.mjs LIB pack ROMDIR SONGS.sqpack WHAT PLAY WAVES OUT     a pack (SONGS "-": the waves alone)
//   node tests/pack_js.mjs LIB files FILE OUTDIR      what identify() finds in FILE: OUTDIR/NN.sqpack | .sng | .bnk |
//                                                     romN.bin, and a line each on stdout
// LIB: the built esq1pack.js (build/site/, with its tables next to it).
import { readFileSync, writeFileSync, existsSync, mkdirSync } from "node:fs";
import { pathToFileURL } from "node:url";
import { join } from "node:path";

const [lib, cmd, ...a] = process.argv.slice(2);
const P = await import(pathToFileURL(lib).href);
const rd = (f) => new Uint8Array(readFileSync(f));

if (cmd === "pack") {
  const [romDir, songs, what, play, waves, out] = a;
  const rom = [0, 1, 2, 3].map((i) => (existsSync(join(romDir, `${2202 + i}.bin`)) ? rd(join(romDir, `${2202 + i}.bin`)) : null));
  let sng = null, bank = null;
  if (songs !== "-") { const d = rd(songs); sng = d.slice(0, P.SNG); bank = d.slice(P.SNG); }
  const { bytes, notes } = P.build(rom, sng, bank, +what, play === "1", waves);
  writeFileSync(out, bytes);
  for (const n of notes) console.log(n);
} else if (cmd === "files") {
  const [file, outDir] = a;
  mkdirSync(outDir, { recursive: true });
  const found = await P.identify(file, rd(file));
  found.forEach((f, i) => {
    const nn = String(i).padStart(2, "0");
    if (f.kind === "songs") writeFileSync(join(outDir, f.bank ? `${nn}.sqpack` : `${nn}.sng`), f.bank ? Buffer.concat([f.sng, f.bank]) : f.sng);
    else if (f.kind === "bank") writeFileSync(join(outDir, `${nn}.bnk`), f.bank);
    else if (f.kind === "rom") writeFileSync(join(outDir, `rom${f.rom}.bin`), f.bytes);
    console.log(f.kind, f.name ?? f.rom ?? "", f.kind === "songs" ? P.songs(f.sng).map((n) => P.songName(f.sng, n)).join("|") : "");
  });
} else {
  console.error("pack_js.mjs LIB pack|files ...");
  process.exit(2);
}
