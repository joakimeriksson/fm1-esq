# The ESQ-1's wave ROMs go here

`esq1wavlo.bin` and `esq1wavhi.bin`, 32768 bytes each: dumps of the two wave ROMs of your own ESQ-1 (the names
and checksums MAME uses: CRC32 `4d04ac87` and `94c554a3`). They are Ensoniq's, so they are not in this
repository and `.gitignore` keeps them out.

With them here, `./build.sh` builds everything with the ESQ-1's own waves (the module's log line says
`esq1: ESQ-1, the wave ROMs`). Without them it uses the computed stand-in waves in `engine/esq_waves.h`.
A module built with the ROMs holds their bytes: it is for your own FM-1, not for passing on.

## The SQ-80's

`2202.bin`, `2203.bin`, `2204.bin`, `2205.bin`, 65536 bytes each: the SQ-80's four wave ROMs (CRC32 `dffd538c`,
`9be8cceb`, `4937c6f7`, `0f917d40`; the first is the ESQ-1's two in one). With all four here the build has the
SQ-80's 75 waves (the log line: `esq1: SQ-80's wave ROMs, 75 waves`), and they take the ESQ-1's place.
