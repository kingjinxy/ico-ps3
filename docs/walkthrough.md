# Walkthrough log

## DATE: 2026-12-22 20:31:43 | SESSION: 282971db-cfc9-45f4-bd10-467a6f34c794
### Walkthrough: Plans, first PS3 compile, first recompiler reading

All for ICO PAL (SCES-50760), on branch `ps3-plan`.

Done:
- `PLAN.md` revised (practice for SH2, graphics a firm goal, recompiler side track, lessons file) and `PS3-PORT.md`
  written (`9d9e8a162`, `f58f408a8`).
- Disc image and its files put in `baserom/` (not in git); the boot ELF's SHA-1 matches.
- `ps3/Makefile` and source fixes (`10e98b04f`). `GOBJ_SUB` read an 8-byte pointer as a 4-byte integer; fixed.
- `tools/setup.sh` run (period tools in `tools/cc/`, git hooks installed). The PAL byte-match check passes with the fixes.
  The first version of the cast rewrites did not: it changed the code in `debug.c` and `RegistPacket.c`.
- Recompiled the ELF with PS2Recomp and compared two functions with the source (`docs/lessons.md`).
- `CLAUDE.md` and the Ponytail skill added, taken from the SH2 repository and adapted.

Results: 188 of 224 game files compile for the PPU. The other 36 stop on inline PS2 assembly.

Left:
- Inline assembly: the shared header `sugiCommon.h`, then `Matrix.c`.
- Other integer views of pointers (`dobj` in `box.c`, `act-game.c` and others): they compile and would fail when run.
- Stubs for the Sony libraries and `debug_exception.c`, then linking.
- `docs/lessons.md` is not committed.
