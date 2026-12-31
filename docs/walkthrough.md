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

## DATE: 2026-12-22 20:58:47 | SESSION: 282971db-cfc9-45f4-bd10-467a6f34c794
### Walkthrough: Recompiler tuning, first experiments

Done:
- Handover from the SH2 port saved as `docs/sh2-handover.md`.
- Five changes to the recompiler's output tried on 360 ICO (PAL) functions; numbers in `docs/lessons.md`. The SH2
  repository and its recompiler were only read.

Results: together 26% fewer PPU instructions on the normal path and about 10% fewer likely stalls. Behavior is identical
in 2,160 PC test runs. Nothing timed on the PS3.

Left:
- Time the changes on the PS3 (ask first, the console is off).
- Decide where the recompiler changes go, then make them there.
- Decide on float rounding for ICO; these tests use SH2's round-to-nearest.

## DATE: 2026-12-22 21:25:40 | SESSION: 282971db-cfc9-45f4-bd10-467a6f34c794
### Walkthrough: Recompiler branch for ICO, rounding toward zero, RPCS3

Decided by the user: a new recompiler branch, RPCS3 today and the PS3 tomorrow, ICO rounds toward zero.

Done (PS2Recomp fork, branch `ico-port`, folder `~/Documents/ps2recomp-ico`):
- `control_flow_emitter.cpp`, `function_emitter.cpp`, `codegen_helpers.h`: `pc` and the delay-slot fields only where
  something can read them, shorter calls, `ctx` as `__restrict`.
- `ps2_runtime_macros.h`: the rare path sets those fields, simpler RAM check, zero results skip the slow path, overflow
  check for truncated results, divide and square root to nearest.
- `ps2_guest.h`, `ps2_runtime.cpp`: `dispatchDirectCall`, `dispatchIndirectCall`. `ps2_memory.cpp`: 16 spare bytes after
  RAM. `EeScheduler.cpp`: the game thread rounds toward zero. CMake: `-frounding-math`. Tests updated.
- ICO recompiled with it; a test program for 360 functions built for the PC and the PPU.

Results: `docs/lessons.md`. 26% fewer instructions on the normal path. Fork tests: 512 of 530 pass, and the 18 failures are
the ones the unmodified commit has. Truncation is checked on the PC only, because RPCS3 ignores the rounding mode.

Left:
- PS3: run `ps3/build/recomp/tune/t2_base/old.self` and `t2_new/new.self`. They print to the RPCS3 log only, so they must
  write to a file or the network first.
- Time the exact add too (the user agreed), then decide on it.

## DATE: 2026-12-22 21:54:34 | SESSION: 282971db-cfc9-45f4-bd10-467a6f34c794
### Walkthrough: Exact add and the PS3 test program

Done:
- PS2Recomp fork, `ico-port`, not committed: `ps2_fadd_exact` in `ps2_runtime_macros.h` (switch `PS2X_EXACT_ADD`, off by
  default) and a test against the real PS2 results.
- `ps3/build/recomp/tune/bench/ico_bench.pkg` (app id ICOBENCH1, contains recompiled game code, never share): one program
  with the same 360 functions from the old recompiler, the new one, and the new one with exact adds. It checks the
  rounding mode, times single operations and every function (two passes, second in reverse order), then hashes the
  results of 6 runs per function. Results go to `/dev_hdd0/game/ICOBENCH1/USRDIR/results.txt` (or
  `/dev_hdd0/tmp/ico_results.txt`). It has no picture, exits by itself, and stops after 15 minutes at the latest unless a
  function hangs.
- Built by `bench_ppu.sh` and `bench_pc.sh` (reference `bench/pc.txt`); `bench_cmp.py results.txt` compares.

Results:
- Fork tests: 513 of 531 pass; the 18 failures are the ones the unmodified commit has.
- RPCS3 (46 s): runs to the end and writes the file. It ignores the rounding mode, so it was compared with a PC build that
  rounds to nearest: old and new differ in 2 of 2,160 runs (`ps2__GetLengthXY`, known), exact in 3. The third
  (`girlBrainRunawaySearchPoint`, seed 5) was traced to RPCS3 changing a NaN's bits when storing it.
- Not checked: truncation on a PPU, and any PS3 timing.

Left, on the PS3 (the user turns it on with HEN):
- Start it as SH2 did: install `ico_bench.pkg` once by hand (SH2's installed package only supplied the folder for its files
  and logs), then run the program from a separate disc folder: copy `ps3/build/recomp/tune/bench/ICOBENCH` to
  `/dev_hdd0/GAMES/`, then webMAN `/play.ps3/dev_hdd0/GAMES/ICOBENCH`. Results then go to
  `/dev_hdd0/game/ICOBENCH1/USRDIR/results.txt`, or without the package to `/dev_hdd0/tmp/ico_results.txt` (writing there from
  a disc launch is untested on the PS3). Compare the folder with SH2's `/dev_hdd0/GAMES/SH2TEST` on the console first. Runs to the end in RPCS3 with the same results; not tried on the PS3. The folder needs a
  `PS3_DISC.SFB`: RPCS3 would not start it without one.
- Fetch the results and compare. Wait a minute and run it again: SH2 saw up to 10% between runs. The second run
  overwrites the file.
- First line should be `M 4b800001`, and all three versions should match `bench/pc.txt`.
- Then decide on the exact add.

## DATE: 2026-12-22 22:21:47 | SESSION: 282971db-cfc9-45f4-bd10-467a6f34c794
### Walkthrough: Two more recompiler changes ("lean") for the PS3 run

Done (PS2Recomp fork, `ico-port`, not committed):
- `function_emitter.cpp`, `control_flow_emitter.cpp`: `pc` written only where something reads it.
- `ps2_runtime_macros.h`: on the PPU, writing the lower half of a register leaves the upper half alone.
- The PS3 test program (`ps3/build/recomp/tune/bench/ICOBENCH`) has a fourth version, `lean`, with both.

Results: 1.2% fewer instructions on the normal path, not the 10% estimated (`docs/lessons.md`).
- Whole game: the generated files differ from the previous ones in `pc` writes only.
- PC, lean against new: 0 of 2,160 runs differ, and 0 of 6,292 when entering at every function start and resume point.
- Fork tests: 513 of 531, same 18 failures.
- RPCS3 (62 s) against a PC build with the same rounding: lean differs in the same 2 of 2,160 runs as old and new
  (`ps2__GetLengthXY`). This is the only check of the register change, which exists only in the PPU build.

Left: the PS3 run, as described in the previous entry.

## DATE: 2026-12-22 22:44:03 | SESSION: 282971db-cfc9-45f4-bd10-467a6f34c794
### Walkthrough: C against recompiled code, and a profile of the main loop

Done:
- Ten functions compiled from ICO's C added to the PS3 test program (`ps3/build/recomp/tune/bench/ICOBENCH` and `ico_bench.pkg`
  rebuilt). `bench_cmp.py` prints cycles per call for old, lean and C.
- PAL game profiled in PCSX2 at 9 stages. The start stage was patched in a copy of the ELF; no input was sent.

Results (details in `docs/lessons.md`):
- C and recompiled results agree on the PC and in RPCS3, except one `gsb_ClipBox` case caused by a recompiler bug in `vclipw`.
- The full test program ran to the end in RPCS3 (62 s). Its earlier 2,160 runs per version give the same results as before.
  Afterwards one compared range changed (`clip_floor_1` without its unset `w`); that part was rerun on its own, not the full program.
- The PS2's EE was 11 to 31% busy, at 25 game frames a second.
- PCSX2's null renderer aborts on this game; the software renderer works. RPCS3 needs `rpcs3-test.yml` (AVX-512 crash without it).

Left:
- The PS3 run, as described two entries up. It now also answers question 1 of the plan.
- Fix `vclipw` in the recompiler (both branches), then regenerate.
- Profile a fight, which needs recorded input.

## DATE: 2026-12-23 07:15:45 | SESSION: 282971db-cfc9-45f4-bd10-467a6f34c794
### Walkthrough: C against recompiled code on the PS3

Done:
- `ps3/build/recomp/tune/ps3run.sh NAME [upload]` uploads ICOBENCH, starts it through webMAN and fetches the results. Two runs, both back on the
  XMB by themselves. Writing to `/dev_hdd0/tmp` from a disc launch works; the package is not needed.
- After run 1: C versions without store-to-load stalls, AltiVec versions, and PS2 instruction counts (`srcb/count.sh`). Run 2 has them.

Results (details in `docs/lessons.md`; raw: `bench/ps3.run1.txt`, `bench/ps3.run2.txt`):
- C is 9.4 times faster than the best recompiled code. Main loop estimate: 3 to 9 ms from C, 30 to 80 ms recompiled, of 40 ms.
- All recompiler versions match the PC on hardware.

Left:
- Decide: stop tuning the recompiler and replace hot functions natively for SH2; exact add on or off.
- Fix `vclipw` in the recompiler (both branches).
- `/dev_hdd0/GAMES/ICOBENCH` is still on the console.

## DATE: 2026-12-23 07:19:06 | SESSION: 282971db-cfc9-45f4-bd10-467a6f34c794
### Walkthrough: PS3 run script moved to tools

- `ps3/build/recomp/tune/ps3run.sh` is now `tools/ps3run.sh` and runs any disc folder. The console's address comes from `PS3_HOST`, not from the script.
  For ICOBENCH: `tools/ps3run.sh ps3/build/recomp/tune/bench/ICOBENCH /dev_hdd0/tmp/ico_results.txt OUT`.
- Dry run with a stand-in `curl` passed (upload, old results deleted, launch, fetch). Not run on the console yet in this form.
- `/dev_hdd0/tmp` is on the hard drive and keeps its files when the console is off.

## DATE: 2026-12-23 08:25:56 | SESSION: 282971db-cfc9-45f4-bd10-467a6f34c794
### Walkthrough: vclipw fixed in the recompiler

- SH2 had already fixed it on `sh2-port` (711cb57). The same change is now on `ico-port`.
- Regenerated ICO: only the 3 `vclipw` lines in `gsb_ClipBox` and `set_vertex` changed. `out_lean` has the new code; `out` and `out_new`
  keep the old code as measurement baselines.
- The generated code matches the rule of the runtime's VU1 interpreter in 6.1 million cases, with both SSE and the portable version.
- `gsb_ClipBox` agrees with the C in all 32 cases (31 before), on the PC and in RPCS3. Recompiler tests: 514 of 532 pass; the 18 failures
  are the same as before.

Left:
- The PS3 test program (ICOBENCH) still has the old code; not rerun on the console.

## DATE: 2026-12-23 08:32:17 | SESSION: 282971db-cfc9-45f4-bd10-467a6f34c794
### Walkthrough: frame rate targets and graphics start revised (user's decision)

- Target is the 60 Hz mode: 30 FPS (33.3 ms), then 60 FPS (16.7 ms) if there is time to spare. Was 40 ms, from the 50 Hz profile.
- Starting graphics from Silent Hill 2's code is no longer the plan. Decided: native RSX drawing from the game's own
  drawing functions, checked against PCSX2.
- From the source: frame step 2 in the 60 Hz mode is the original 30 FPS. 694 lines in 71 files scale with the frame step; some PAL code
  assumes step 2. Nothing was run.
- Rebuilt the PS3 objects: 188 of 224 files compile, unchanged.

## DATE: 2026-12-23 08:43:24 | SESSION: 282971db-cfc9-45f4-bd10-467a6f34c794
### Walkthrough: Matrix.c in C

- `ps3/src/Matrix.c` written; `ps3/Makefile` lets files in `ps3/src/` replace game files. 189 of 224 files compile (188 before).
  Nothing under `ico2/` or `sce/` changed.
- Four functions left out because nothing in the PAL executable calls them.
- Test in `ps3/build/recomp/tune/mtx/` (not in git): `run.sh` compares with the recompiled code, `sum.sh` the PS3 build in RPCS3 with the PC.
  Results in `docs/lessons.md`.
- Found two more recompiler bugs (`vsqi`/`vsqd` and the random number instructions). Not fixed.

Left:
- 35 files. Sony's math library (`sce/libvu0`) in C. Run `mtx.self` on the console with the next PS3 test; it should print `pc_ps3.txt`.

## DATE: 2026-12-23 08:49:02 | SESSION: 282971db-cfc9-45f4-bd10-467a6f34c794
### Walkthrough: Sony's math library in C

- `ps3/src/libvu0.c` (25 functions) and `ps3/include/vu0.h`; `Matrix.c` now uses the shared helpers and still passes its test.
- Tested against the PAL code (recompiled with the functions renamed, so that their real code is translated) and in RPCS3. Results in
  `docs/lessons.md`. Nothing under `ico2/` or `sce/` changed.
- Still 189 of 224 game files compile: the library is on top of those.

Left:
- 35 files. `sceVpu0Reset` and `memclr` from the same library go with the other stubs. `mtx.self` on the console: it should print `pc_ps3.txt`.

## DATE: 2026-12-23 08:58:39 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3
### Walkthrough: edge cases of the math code fixed

- `Matrix.c`, `libvu0.c`, `vu0.h`: sign of zeros and division by zero now match the PS2 code; `sceVu0ClampVector` compares bits like the VU.
- 77 functions, 20,000 inputs each, now with -0 and tiny numbers: 0 differ from the recompiled PAL code, apart from results above the largest
  IEEE float, which are clamped. The PS3 build in RPCS3 agrees with the PC on all 76 it covers. 1,000,000 random numbers right.
- Current matrix: checked all 2,225 animations on the disc; none can show the difference. Details in `docs/lessons.md`.
- Test reference corrected: tiny inputs count as 0, and max/min compare bits.
- Still 189 of 224 game files compile. Nothing under `ico2/` or `sce/` changed.

Left:
- Console: `ni.self` (does the PPU turn tiny numbers into 0 when told to?) and `mtx.self` (should print `pc_ps3.txt`). If the first says no,
  tiny numbers need handling in the C.

## DATE: 2026-12-23 09:18:51 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3
### Walkthrough: math tests on the console

- One program (`ps3/build/recomp/tune/con/`, not in git), run with `tools/ps3run.sh`: 74 of 76 functions right. The other two used AltiVec,
  added by the compiler; now turned off in `ps3/Makefile`. Rounding only that call to nearest on the PC gives the console's exact wrong value
  for `_TransCurrentMatrix`. No PS3 object has AltiVec float math now, and RPCS3 still agrees on all 76.
- The PPU keeps very small numbers even when told to flush them.
- `rp.sh` deleted the RPCS3 log of a Silent Hill 2 run in progress. Restored from the running process; the script now refuses to start then.

Left:
- Rerun on the console. Very small numbers: check in the code, with its cost measured.

## DATE: 2026-12-23 09:45:41 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3
### Walkthrough: very small numbers count as zero, as on the PS2

- `vu0.h`, `Matrix.c`, `libvu0.c`: inputs are checked once per function; a slow, exact path runs only when one is tiny.
- PC: 77 functions, 20,000 inputs, five seeds, no help from the CPU's flush modes: 0 differ, apart from results too large for an IEEE float
  (one case in one seed, `_SetCameraMatrix`). With the check disabled 50 functions fail, so the test sees it.
- Console, two runs: all 76 checksums match, which also confirms the AltiVec fix. Times in `docs/lessons.md`. After the first run a
  store-to-load stall was removed.
- RPCS3 and the PC (both rounding to nearest) differ in `sceVu0RotMatrixY` by one sign bit in the checksum. The console matches; not looked into.
- Still 189 of 224 game files compile. Nothing under `ico2/` or `sce/` changed.

Left:
- Count how often the slow path runs once the game does. `_RotTransPersCurrentMatrix` could be faster. Then `sugiCommon.h` and the other 35 files.

## DATE: 2026-12-23 10:09:54 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3
### Walkthrough: all game files compile for the PS3

- `sugiCommon.h` and the other files with inline assembly: the math is in `ps3/src/vu0game.c` and `ps3/src/sugiCommon.c`, called behind
  `TARGET_PS3`. 224 of 224 game files compile (189 before), 0 errors. The PAL build still matches byte for byte.
- New math against the assembly in the source: 30 tests, 20,000 inputs, four seeds, 0 differ. RPCS3 agrees with the PC on all 30.
  `Matrix.c` and `libvu0.c` rerun: 77 functions, 0 differ; RPCS3 agrees on all 76. Method and limits in `docs/lessons.md`.
- Not covered by those tests: `vu0SetRandom` (three lines, read only), and the game functions around the replaced blocks.
- The tests are in `ps3/build/recomp/tune/game/` (not in git: they contain game code).

Left:
- The new math on the console. Then stubs for Sony's libraries, with a list of them, until everything links.

## DATE: 2026-12-23 10:17:31 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3
### Walkthrough: the new math on the console

- One run with `tools/ps3run.sh` (`ps3/build/recomp/tune/game/con.sh` builds it, not in git): all 30 checksums match the PC rounding toward
  zero, with tiny and extreme numbers among the inputs. Speed not measured.

Left:
- Stubs for Sony's libraries, with a list of them, until everything links.

## DATE: 2026-12-23 10:20:58 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3
### Walkthrough: shared findings with the SH2 session

- `~/Documents/ps3-port-shared/findings.md` (local repository, set up by the SH2 session): ICO's row and first entry added. Rule added to
  `CLAUDE.md`. `docs/sh2-handover.md` marked as a snapshot.

## DATE: 2026-12-23 10:35:31 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3
### Walkthrough: the game links (step 1)

- Fixed a bug from commit 39461c175: `quaternion.c`, `darkVolume.c` and `GifPacket.c` called the new math functions undeclared.
- `ps3/Makefile` links `ps3/build/ico.elf`: game files, data tables from the PS2 build, the PS2's `qsort` and math library, `ps2libc.c` (random
  numbers), `stubs.c` (every Sony call). Undeclared functions are errors. `make clean` no longer deletes other work in `build/`.
- Divisions and double precision round to nearest (`ps3/nearest.awk`), constants as Sony's compiler did.
- RPCS3: starts, reaches `main`, stops at `GetThreadId` by name. Not run on the console.
- PAL build matches. Math tests rerun: 77 and 30 functions, 0 differ; RPCS3 agrees on 76 and 30. New test `tune/libc` (not in git).

Left:
- Step 2: threads, vertical blank, disc, pad. Casts between pointers and `int`. Division rounding on the console, with its cost.

## DATE: 2026-12-23 10:44:39 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3
### Walkthrough: threads (step 2, first part)

- `ps3/src/kernel.c`: the PS2 kernel's threads, semaphores and screen interrupt on one PS3 thread. The game's idle loop now moves on to the
  next screen; the main program runs as one of these threads. Game stacks are 4 times larger, at least 64 KB.
- Test (`ps3/build/recomp/tune/kern`, not in git): 16 cases on the PC, 17 in the PS3 build in RPCS3, 0 wrong: order, priorities, semaphores,
  sleep and wakeup, interrupt, registers kept. It found one bug: the screen interrupt could not wake the last thread to fall asleep.
  Expected orders come from the PS2 kernel's rules as PS2Recomp has them, not from a real PS2.
- No real-time pacing yet: a screen passes whenever every thread waits.
- PAL build matches.

Left:
- Console: switching, and rounding inside threads. Then the disc: the game now stops at its first call.

## DATE: 2026-12-23 11:04:01 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3
### Walkthrough: 4-byte pointers and the disc (step 2, second part)

- `ps3/ptr32.cc`: compiler plugin for 4-byte pointers, built and used by `ps3/Makefile`. The rounding mode is now set in `kernel.c`'s `main`.
- `ps3/src/disc.c`: the `sceCd*` calls, reading `/dev_hdd0/ico/DFDATAS/DATA.DF`. Heap, scratchpad, timers and the screen's odd/even bit are
  ordinary memory (`ios.c`, `ps3.h`, `ps3/include/eeregs.h`). Byte order of the archive's directory and pack headers in `cdvd.c`.
- `stubs.c`: `LATER`, for calls that do nothing for now and say so once in the log (36); stops print the return addresses.
- RPCS3: the game starts its threads, reaches `Main`, sets up graphics (without drawing), reads and unpacks the first pack and stops at the
  first texture, whose numbers are still in PS2 byte order. All 249 files of that pack match Python's unpacking.
- Rerun with 4-byte pointers: thread tests 16 on the PC and 17 in RPCS3, 0 wrong; math 30 and 76 checksums agree between PC and RPCS3.
- PAL build matches. Not run on the console.

Left:
- Byte order per file type, starting with `tm2`; overlapping fields. Then the pad. On the console: threads, disc, rounding.

## DATE: 2026-12-23 11:58:58 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3
### Walkthrough: byte order and the pad, up to the first room (step 2, third part)

- `ps3/src/swap.c` swaps the data files in memory; `ptr32.cc` keeps 8-byte numbers low word first; overlapping fields marked `LITTLE` or given
  a PS3 version in about 30 game files. How and why: `docs/lessons.md`.
- `ps3/src/controller.c`: pad, or the script `/dev_hdd0/ico/pad.txt` (lines "READS BUTTONS(hex) [X Y]"). `memmap.c` and `ico.ld`: memory
  map. `disc.c`: a read lasts until the next screen. Movies are skipped, sound calls answer "no free voice".
- `ps3/tests/`: `width.sh`, `width.c`, `width.py`, the detector for wrong byte order and null pointers.
- RPCS3: from the start through menus, title, new game and opening (stages 41, 42, 43, 45, 40, each skipped with Start) into stage 3, where the boy
  walks by script. No crash. The build with the detector gives the same position at the end.
- Tried and removed: an empty page for null pointers. It hid an error in `gamesys.c`.
- File swapping checked on the PC over all files of the archive by type: 0 problems. PAL build matches.

Left:
- Console: threads, disc, memory map, byte order, pad, and the time swapping takes. The real clock at 59.94 Hz. The opening unskipped.

## DATE: 2026-12-23 12:10:05 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3
### Walkthrough: 60 Hz only, and the movies

- Decided by the user: only the 60 Hz mode, and only the trailer's 60 Hz file (`advertise.pss`). See `PLAN.md` and "Screen output" in `PS3-PORT.md`.
- The disc has one trailer in three encodings. Both checked for it (`advertise.pss`, `pal_advertise.pss`) are truly interlaced, top field first.

Left:
- What a PAL console set to 576 allows.

## DATE: 2026-12-23 12:32:46 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3
### Walkthrough: the first run on the console, 60 Hz without asking

- `main.c`, `kanbanBoot.c`: on the PS3 always the 60 Hz mode, no question, the save data's setting ignored. PAL build matches.
- `tools/ps3_data.py`: `DATA.DF` without the two PAL trailers; all other files identical. Copied to the PS3 and compared.
- `ps3/tests/console.sh`, `console.c`: a build that logs to `/dev_hdd0/tmp/ico_log.txt` with times and always ends by itself.
- Fixed for the console: `.sys_proc_param` (`memmap.c`), flags of the program's parts (`ico.ld` in the Makefile).
- Console: menus, title, new game, opening (skipped with Start), first room; about 5.5 ms a frame. RPCS3 with the same build: the same run.

Left:
- The small difference in the boy's place between RPCS3 and the console. The real clock. The opening unskipped.

## DATE: 2026-12-23 12:46:05 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3
### Walkthrough: the clock at 59.94 Hz

- `kernel.c`: screens start by the PPU's time base. Checked at the kernel calls and, in `main.c`, before a frame counts as finished; when all
  threads wait, the program sleeps until the next screen. PAL build matches.
- Found by a test: with several screens overdue, the threads that a screen wakes took the next one themselves and lost wake-ups. They
  (priority 0x10 and above) no longer look at the clock.
- `kernelTimed = 0` turns the clock off; `ps3/tests/console.sh` does so unless `TIMED=1`. Without the clock the run in RPCS3 is the same as before.
- RPCS3 with the clock: 59.94 Hz from the start to the first room, two screens a frame.

Left:
- Whether rounding (RPCS3 cannot round toward zero) explains the small difference in the boy's place.

## DATE: 2026-12-23 13:29:21 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3
### Walkthrough: the clock on the console, and 60 FPS

- Console with the clock: 59.94 Hz; in the first room every frame takes two screens. Frames that load take longer and count as late.
- Console without the clock: two runs give the same positions throughout.
- The rounding test was wrong: `nearest.awk` sets the mode back to "toward zero" after each division, so changing it at the start did nothing. A
  build with all 879 places patched is ready; in RPCS3 it runs as before.
- `docs/60fps.md`: whether 60 FPS is possible. `STEP=1` in `ps3/tests/console.sh` builds the game at frame step 1; it reaches the first room in RPCS3.

Left:
- The rounding test and the frame step 1 build on the console.

## DATE: 2026-12-23 13:38:26 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3
### Walkthrough: rounding explains the boy's place; 60 FPS measured on the console

- The console, set to round to nearest everywhere, gives exactly RPCS3's positions (49 of 49 lines). So rounding is the whole difference, and
  the console's own result, rounded toward zero as on the PS2, is the one to trust.
- Frame step 1 on the console: first room 5.4 ms a frame on average, 7.3 ms at most; at frame step 2 it is 5.5 and 7.1.
- Direction by the user: real 60 FPS if the PS3 can handle it, otherwise a picture in between (`docs/60fps.md`).

Left:
- The opening unskipped. Step 3, the comparison with the PS2 game in PCSX2.

## DATE: 2026-12-23 13:56:30 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3
### Walkthrough: step 3 begun, a recorder for the PS2 game

- `tools/ps2_record/record.py NAME [--stage N]`: opens the PAL game in PCSX2 in 60 Hz mode and writes what is pressed and the game's state for each
  frame to `recordings/NAME/` (not in git). `--replay` plays a script without a window. Recording a replay and replaying that gave the same
  788 frames, random seed included.
- `tools/ps2_record/compare.py` compares two logs. `ps3/tests/console.sh` with `STAGE=N STATE=1` writes the same log on the PS3.
- `controller.c`: scripts can also move the right stick.
- Stage 4, PCSX2 against RPCS3: random seed the same for the first 208 frames, Yorda within 0.001 all along. The boy is the same until he walks,
  then up to 64 units off. RPCS3 rounds differently, so this has to be repeated on the console.
- The version that loads faster also reads the controller sooner: the script's first line has to be adjusted so that the input starts in the
  same frame (compare.py shows it).

Left:
- The same comparison on the console. Recordings by hand: a fight, a cutscene, a heavy room.

## DATE: 2026-12-23 14:04:58 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3
### Walkthrough: stage 4 on the console against the PS2 game

Same scripted walk, PCSX2 against the PS3, compared from the frame the room appears:

- Random seed and both motions the same for 208 frames; Yorda within 0.006 over all 391. The boy within 0.01 for the first 54 frames and 0.1 up to the
  wall. (RPCS3 is more than 1 off by frame 196, from its rounding.)
- **A real difference, not explained yet:** he runs into the wall at x = 1169 in the same frame (30 after the input starts). The PS2 game changes to motion 8
  one frame later, the PS3 keeps motion 14 for 17 more frames. From there on the positions are up to 67 apart.
- Not a matter of chance: starting the walk 1, 2 or 3 frames later, the PS2 game always changes one frame after the contact, although those runs differ
  more at the start than the PS3 does. RPCS3 changes as late as the PS3.
- `_wallHitReaction` gives the right position and previous position (checked by printing them in RPCS3). So the error is probably in what
  decides on the motion, which goes through the game's messages (`act-env.c`, `commonact.c`).
- Also unexplained: the slow drift while he stands still, about 0.0003 a frame.

Left:
- Find the wall difference: log the boy's record and his messages around the contact on the console, where the positions match.

## DATE: 2026-12-23 14:22:00 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3
### Walkthrough: the wall and the drift, both fixed

Three console runs, with every word of the boy's record written for 60 frames, against the same from PCSX2.

- **Wall:** a flag word was stored in the PS2's byte order (`EnvFlag` in `act-env.h`) but read as half of a normal 8-byte number. "Wall ahead" never
  arrived. Fixed behind `TARGET_PS3`; the PAL byte-match check passes. The other `LITTLE` types were checked for the same mistake: none.
- **Drift:** the sine table was one or two steps off in 11,477 of 16,385 entries, because the PS2 subtracts differently. `ps3/nearest.awk` now does that
  for `sce/libm`. The table on the console has the checksum of the PS2's.
- Same walk now, 391 frames: random seed and both motions never differ. Yorda within 0.001. The boy within 0.001 for the first 180 frames (before: 0.04), then at
  most 0.1.
- Details in `docs/lessons.md`.

Known differences left:
- When the walk starts, the boy's heading is about 0.1 degrees off; it nearly closes again within 30 frames. The stick's values are the same. Probably the
  camera, which has not been logged.
- The game's own additions and subtractions can still be one step off when the signs differ. Exact ones take about 7 times as long.

Left:
- Log the camera at the start of the walk. Other rooms, a fight, a cutscene.

## DATE: 2026-12-23 14:44:49 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3
### Walkthrough: graphics, stage 1: a screen, and pictures of the same frame from both games

- `PLAN.md`, step 5: six stages for the graphics. Shaders in assembly.
- `ps3/src/screen.c`: the RSX draws into a 512x448 picture; at the game's buffer swap it is scaled to 4:3 on the TV (720p, else 480, else 576). So far
  it only clears. Built with the PS3 library's own headers and 8-byte pointers, apart from the game's.
- `record.py --shot N` saves the PS2 game's picture, taken from the video memory in a PCSX2 save state. `SHOT=N` with `ps3/tests/console.sh` does the same
  on the PS3. `picture.py` turns both into PNG and compares them.
- Checked in RPCS3: with the frame's number as the background colour, the picture saved at frame 200 is that of frame 199, drawn just before; the
  PCSX2 save is made at the same point. The picture also shows on the TV output. Same walk as before: seed and motions still equal to the PS2's.
- RPCS3 has to draw for this, on a virtual display (`--headless` draws nothing). It ran into the 2 GB cap three times: here it draws on the CPU and compiles a
  large general shader first. With "Legacy Recompiler (single-threaded)" as shader mode it needs 1.1 GB.

Left:
- Run it on the console. Then stage 2: textures, text and 2D.

## DATE: 2026-12-23 14:59:23 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3
### Walkthrough: stage 1 on the console, and the PS2's last step to the TV, exact to the pixel

- The first console run stopped in `rsxInit`: the console does not let the RSX use memory of the program's data. It now comes from the system
  (`sysMemoryAllocate`). RPCS3 had accepted the other.
- The PS2 draws 512x448 and then shrinks to 512x224 (`gsb_Reduction`): 3/4 of a pixel and 1/4 of its right neighbour, the mean of two lines, times the stage's tint,
  each step rounded down, and 2 black pixels on each side. Found by comparing PCSX2 pictures of two frames in a row: 100% of the pixels.
- The port does the same in a pixel program (`ps3/src/shrink.fp`, called from `gsb_Reduction` behind `TARGET_PS3`). This is the default look (user's decision);
  each line is shown twice at 480, three times at 720p.
- **Checked on the console:** the PS2's drawn picture put in place of ours gives the PS2's shown picture, 0 of 114,688 pixels different (stage 4, neutral
  tint; another tint has not been tried). Output 720p. Seed and motions of the scripted walk still equal the PS2's. PAL check passes.
- The put-in picture does not work in RPCS3, which keeps its own copy of what the RSX drew. A colour drawn by the RSX comes through there.

Left:
- Stage 2: textures, text and 2D. The option to show all 448 lines. A stage with a tint.

## DATE: 2026-12-23 15:39:47 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3
### Walkthrough: graphics, stage 2: textures, text and 2D

- `ps3/src/gs.c` reads the game's own draw lists at `dl_Swap` (`sceDmaSend`) and does what they tell the PS2's graphics chip: registers become RSX state;
  points, lines, triangles and sprites become quads; pictures sent to video memory become RSX textures at first use. `ps3/src/gs.fp` works out each pixel
  with the PS2's rounding. What the vector unit (VU1) draws is left out until stages 3 and 4. `Texture.c` tells it when a new picture takes an old one's address.
- Compared with PCSX2 (software renderer), drawn picture 512x448:
  - "Sony Computer Entertainment Europe Presents": 0 of 229,376 pixels different. As shown on the TV, with the stage's tint (149 142 139): 0 different.
  - Language menu, text and logo: equal, but for 18 pixels in one column of the heading. There the exact place is on a whole texel, which the port draws;
    PCSX2 is 1/16 of a texel lower.
    Known difference, left as it is (user's decision). Cause, from PCSX2 2.8.2's code: its software renderer cuts off the fraction of each step and is
    1/65,536 of a texel short at the heading's middle. What a real PS2 does there is not known.
  - Noise behind the chosen item: the PS2's points could be worked out from its random seed. Points go to the nearest pixel, half up; blending rounds
    down. The port puts them in the same places. Where points overlap the port can be 1 brighter.
- The title shows its texts ("New Game", copyright) in the right place, by eye. The castle and logo are 3D and glow effects: stages 3 and 5.
- **Bug in PSL1GHT:** when the command buffer goes on to its next part, the library's functions go on writing at the old place, and the RSX stops.
  `screenRoom()` in `screen.c` makes room before each group of commands.
- PAL check passes.

Known differences:
- Blending in the RSX rounds to nearest, the PS2 down: up to 1 of 255 where something is drawn over a colour that is not black.
- Not done yet, each reported once in the log ("GS, not yet"): drawing to other places than the picture, copies in video memory, the test of the
  picture's alpha, textures that were drawn. The menus over a paused game need the last (`fbKeep`).

Four console runs:
- Run 1 and 2 stopped in the first list. Vertices of 28 bytes were copied 8 bytes at a time to the RSX's memory; the console stops the thread at such a write
  when the address is not a multiple of 8, RPCS3 does not. Vertices now have 32 bytes. (Run 2 had a report for a stuck RSX, `screenWait`, which stays.)
- Also fixed, seen in RPCS3: saving a test picture spoiled the number the game waits for.
- Run 3 went through menu and title to the end of the script. "Presents": 1,348 of 229,376 pixels 1 or 2 too dark (228,028 equal). Language menu text: the same
  kind of difference. Probably the console's texture colours are a little less exact, so that rounding down lands one lower. `gs.fp` now rounds them to whole
  numbers first, as `shrink.fp` does. 
- Run 4, with that: **"Presents" has 0 of 229,376 pixels different on the console**, as drawn and as shown on the TV. Language menu text and logo equal, but for the 18
  pixels above. The title frame is the same as in RPCS3, every pixel.
- 120 title frames in 2.0 s, 16.7 ms each: it waits for the TV, so this says nothing about time to spare. Single frames took up to 0.5 s when a screen loads;
  not looked into.
- `SHOT=N[,N...]` with `ps3/tests/console.sh` saves several frames in one run.

Left:
- Stage 3, when the user says so.

## DATE: 2026-12-23 16:51:00 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: Towards a real PS2 as the drawing reference

- **Parallel-GS, code read only, not built:** for sprites whose size isn't a power of two it shifts texture positions 1/64 pixel
  forward ("highly speculative" in its own comment). By calculation, column 256 of the language menu heading would match the port, but
  columns 189-255 would be 1/16 texel further along than both the port and PCSX2. It can't settle exact rounding, so it was skipped.
- **gs4ps2 (F0bes, v0.0.3) built outside the repository**, in `~/Documents/gs4ps2`. Three local changes: DHCP on (started from
  LaunchELF it can't read its `config.txt`), GIF timeout off, log port 18195.
- **`~/Documents/gs4ps2/gsreplay.py`** sends a PCSX2 GS dump to it and saves the picture after each frame, with the count of pixels that
  differ from PCSX2's picture at the start of the dump. Tested with a dump from the SH2 repository against a stand-in server that
  checks the commands but draws nothing.
- **Left:** a GS dump of ICO's language menu, then the first run on the real PS2. The program itself hasn't run anywhere yet.

## DATE: 2026-12-23 19:36:44 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: The language menu drawn by a real PS2

- **First replay on the user's PS2 (SCPH-30000 series):** the GS dump of the language menu, four frames, through gs4ps2.
- **Column 256 of the heading is 177 on the real PS2, as in PCSX2's software renderer; the port has 189.** So the 18 pixels are the port's
  error, not PCSX2's.
- **PCSX2 is not exact either:** the same dump through the same gs4ps2 in PCSX2 differs from the real PS2 in about 9,650 of 229,376
  pixels of the drawn picture, by up to 28 levels. The port's match with PCSX2 is therefore not a match with the PS2.
- **Why gs4ps2 was unreachable at first:** its source brings network drivers from 2022, and the installed ps2sdk's network library is from
  2026. Rebuilt with the installed drivers it worked. PCSX2 worked with either.
- **Also changed in the local copy:** fixed address, messages after each stage, RESET goes to the PS2 browser (the jump tested in PCSX2,
  the button itself not yet confirmed).
- **Left:** find the PS2's rule for texture positions from these pictures; then decide what the port should do.

## DATE: 2026-12-23 19:59:41 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: The PS2's rule for texture positions

- **How:** a small simulation of the seven visible sprites, first checked against PCSX2 (0 different but for the known 18 pixels and the noise item), then solved for
  each row's and column's texture position from the real PS2's picture.
- **The rule:** see `docs/lessons.md`, "Texture positions fall a hair short". It also explains column 256.
- **Result:** heading, four language names and logo: 0 pixels different from the real PS2 (1,600, 1,616, 1,595, 1,255, 1,586 and 914 without it).
  The shrink to 224 lines, which was not used to find it: 2 different instead of 6,042. Those 2 are not explained.
- **Known difference of the port, until changed:** it places textures as PCSX2 does and so differs from the real PS2 in about 4% of this screen's pixels.
- **RESET** in the local gs4ps2 goes to the PS2 browser: confirmed on the console.
- **Left:** put the rule into the port's drawing; test triangles, ST coordinates and flipped sprites on the PS2.

## DATE: 2026-12-23 20:11:54 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: Accuracy work put off

- **Decided by the user:** basic graphics first. The sprite rule and a GS accuracy test series are in `PLAN.md` as later work.
- **Left:** stage 3, rooms and fixed objects, when the user says so.

## DATE: 2026-12-23 21:01:00 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: graphics, stage 3: rooms and fixed objects, in RPCS3

- **Done:** models from the game's own lists (`gs.c`, `mesh.vp`, `mesh.fp`), light, fog (`fog.fp`), mipmaps, float depth. Details in `docs/lessons.md`.
- **First room, frame 300, against PCSX2:** easily recognized. Mean difference 2.7 of 255; 12% of the pixels differ by more than 4, 0.3% by more than 16. The port is a little
  brighter (mean 16.6 13.4 11.8, PS2 14.7 12.2 10.3) and most of the picture sits up to 1 pixel to the left. Likely from the blur and darkening passes of stage 5, not proven.
- **Title:** castle, clouds and fog as on the PS2, by eye.
- **2D checked again:** "Presents" 0 pixels different; language menu the known 18 pixels and the noise.
- **Two faults found on the way:** the game's `memset` over two variables (`itou_boss.c`), which set the camera's zoom to 0; and in the port, old textures were never
  thrown out (`gsForget` compared with an address 32 bytes too low).
- PAL check passes. About 1.3 GB in RPCS3 in the first room, up to 1.9 GB when it goes through the menus.
- **Left:** run on the console (speed, float depth as a texture, mipmaps). Stage 4: characters. Stage 5: drawing to other targets, glow, blur, shadows, the test of the picture's
  alpha, blending by pixel (PABE, seen in the title). `cluster`, `particle` and reflections are not checked against the PS2.

## DATE: 2026-12-23 21:56:18 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: graphics, stage 3, on the console

- **Two runs, against the same frames in RPCS3:** first room 97.4% of the pixels equal, 32 differ by more than 1. "Presents" equal, language menu 1 pixel off by 1.
  Title 84% equal, 1.5% differ by more than 1, 16 pixels by more than 8: on finely textured rock, by eye; nothing is missing or out of place. Probably the RSX smooths
  textures with other steps than the PC's graphics card; not proven.
- **Fog from the float depth buffer, mipmaps with `TXL`:** work on the console as in RPCS3.
- **Speed:** 17 ms for a game frame in the first room, 21 ms in the title, waits for the RSX included. The target now is 33.3 ms. Characters and effects are still to come.
- **Left:** stage 4, characters.

## DATE: 2026-12-23 22:13:58 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: graphics, stage 4: Ico, in RPCS3

- **Done:** bodies (`cluster`) and cloth (`mesh`) in `gs.c` and `body.vp`. Ico stands and runs in the first room as on the PS2: pose, cloth, horns and hair agree by eye,
  standing (port 207, PS2 300) and running (307 to 309, PS2 400 to 402).
- **Movement:** with the frames lined up (+93; the random seed equal in all 307 frames, Ico's place within 3.1 units while he runs), the room is still about 1 pixel off, and not
  always the same way: standing, the PS2's is 1 right and 1 up; running, 1 left. Not explained: perhaps the camera, perhaps the blur's copies (stage 5).
- **Brightness:** the PS2's picture is about 12% darker overall. Standing, Ico's right half is darker still on the PS2; probably his shadow (stage 5), not proven.
- **Unchanged:** language menu and title, 0 pixels different from before.
- **Not checked:** fading bodies, the extra shine pass, Yorda, enemies; particles are not done. No PS2 code was changed, so no PAL check was needed.
- **Left:** run on the console. Then stage 5: drawing to other targets, blur, glow, shadows, the test of the picture's alpha, blending by pixel.

## DATE: 2026-12-23 22:31:45 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: graphics, stage 4 on the console: first run compared wrongly, second not finished

- **Run 1:** Ico is drawn with body, cloth, horns and light, standing and running. Not a valid comparison: built with `TIMED=1`, where loading takes real time, so the room opened
  about 10 steps later than in RPCS3 (66 against 56 steps) and the scripted walk began at another moment of the room. Camera, arms and cloth differ; pictures 9% (running) to 47% (standing) equal.
  Two RPCS3 runs, one with `TIMED=1` and one without, differ from each other too. For pictures, build without `TIMED`.
- **Speed:** the last 120 steps, with no loading or saving, took 4.0 s: the intended 30 FPS. How much time is to spare with Ico drawn is not measured yet.
- **Run 2:** without `TIMED`, with `STATE=1`. No finished results after 60 s; a little later the console no longer answered on the network. Cause unknown; the log on its disk may tell.
- **Left:** read that log, then repeat the comparison.

## DATE: 2026-12-23 22:46:45 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: graphics, stage 4 on the console: closer to the PS2 than RPCS3 is

- **Run 2's freeze:** the game never started (no log was ever written). It was launched 30 s after run 1; the rule is a minute. Most likely the cause; run 3, the same program, went through.
- **Run 3** (without `TIMED`, with `STATE=1`), against the PS2 recording: random seed equal in all frames. Ico's place: within 0.001 units while standing (frames 62 to 239),
  within 0.1 while running and after. RPCS3: 0.025 and 3.0. So RPCS3 calculates something differently from the console; what is not known.
- **Pictures:** standing, 97.4% equal to RPCS3's, 123 pixels differ by more than 1. Running, only 13% equal, as the camera differs slightly; there the console's room has no shift
  against the PS2's, while RPCS3's is 1 pixel off. Standing, both are 1 pixel off (PS2's 1 right and 1 up): not explained.
- **For motion, compare the console with the PS2,** not with RPCS3.
- **Left:** commit when asked, then stage 5.

## DATE: 2026-12-23 22:54:09 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: the game's softening against 4x MSAA (a trial, nothing in the port changed)

- **What the game does** (`MotionBlur`, `gsb_antiAlias`), first room (`jail.ssb`): 25% of the previous 224-line picture, then 25% of a half-size copy of the result. Calculated on
  the port's pictures from RPCS3 with the PS2's rounding down.
- **Brightness explained:** the rounding alone makes the port's picture as dark as the PS2's: mean 12.46 against 12.48 standing, 11.42 against 11.45 running (14.02 and 13.02 without). So
  stage 5 must round down as the PS2 does. The calculated picture is a little softer than the PS2's (detail 0.105 against 0.116); not explained.
- **4x MSAA** (RSX, rotated grid, in RPCS3): changes 1% of the pixels, the blur 18 to 25%. It needs 4 times the memory for picture and depth, and the fog must read the larger depth picture.
- **FXAA 3.11 and SMAA 1x**, run with their original shaders at the highest settings on the port's picture (512x448): FXAA changes about 1% of the pixels, SMAA 0.15%. Both skip
  steps in brightness below a limit, and this room is dark. Neither resembles the PS2's picture.

## DATE: 2026-12-23 23:21:51 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: graphics, stage 5, first part, in RPCS3: other targets, motion blur, anti-aliasing, glow, Ico's shadow

- **Done:** in `gs.c` (targets, exact blending, shadow counting, the test of the picture's alpha, the texture mode "highlight"), with `exact.fp`, `nonzero.fp`, `plain.fp`.
- **First room:** nothing is left on the "not yet" list. Against the PS2, moved to fit (1 pixel): 6.2% of the pixels differ by more than 2 and 0.8% by more than 4 standing (PS2 300),
  4.3% and 0.5% running (401). Mean brightness 14.5/11.9/10.1 against 14.7/12.2/10.3. What is left is on Ico himself and fine grain elsewhere.
- **Title:** tone, glow and softness as on the PS2; the mist in front of the rocks is missing (blending by pixel, PABE, probably). "Presents": 0 pixels different from before.
- **Language menu:** black while the game looks for a memory card (165 frames), as there are no saves yet. It could not be compared again: the pictures from before were taken in that time.
- **One RPCS3 run stopped** ("RSX stuck", 2 seconds without progress) while the PC was very busy; the same program ran through later.
- **Known differences:** what shine draws write to the alpha is not seen by the next shine draw; alpha above 128 is kept as 128.
- **Not checked:** speed (RPCS3 is slower with this), anything on the console.
- **Left:** the mist, the 1-pixel shift, reflections, particles, fades, the console.

## DATE: 2026-12-23 23:26:47 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: stage 5 on the console: not run, the console froze at the launch

- The user: presumably because a video was playing. webMAN says "XMB" then too, so the script's check let it through. No results.
- From now on: ask the user whether the console is idle right before a launch.
- **Left:** put the console's own pad script back (`/dev_hdd0/ico/pad.txt`; the test script may still be there), then the runs.

## DATE: 2026-12-23 23:51:23 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: stage 5 on the console, two runs: shadow missing, 32.5 ms per step; cause of the first found, both changed, not yet run again

- **Run 1** (frames 207 and 308): running, against the PS2 (401): no shift, 0.35% of the pixels differ by more than 2, 0.13% by more than 4. Standing (300): moved by 1 pixel, 6.5% and 1.0%;
  95.9% equal to RPCS3. **Ico's shadow is missing**, and a game step takes 32.5 ms (17 in stage 3; the limit is 33.3).
- **Run 2** (times per kind of draw, the shadow's own pictures): the RSX needs 31 ms for frame 207: 9 exact blends 12.4 ms, shadow volume 2.6, 25 glow passes 4.9, models 4.4, the rest large sprites.
- **Shadow:** its pictures are as in RPCS3, but in the copy of the picture every alpha is 255. PSL1GHT's `rsxSetTransferImage()` copies with a format without alpha; the test of the picture's
  alpha then fails everywhere. Now copied with `GCM_TRANSFER_SCALE_FORMAT_A8R8G8B8`.
- **Time:** `gs.fp` and `exact.fp` with 6 registers in place of 11, and `flat.fp` and `flatexact.fp` for what has no texture (before: four texture reads for nothing).
- **RPCS3:** frames 207 and 308 equal to the version before, byte for byte.
- **Not checked:** both changes on the console (RPCS3 kept the alpha before too, and its times say nothing).
- **Left:** a console run, the title there, the mist, the 1-pixel shift, reflections, particles, fades.

## DATE: 2026-12-23 23:54:13 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: stage 5 on the console, run 3: Ico's shadow is there, 25.5 ms per step

- **Alpha:** in the copy as in RPCS3 now (2,560 values not zero, greatest 78; before, 255 everywhere).
- **Against the PS2:** running (401) no shift, 0.07% of the pixels differ by more than 2 and 0.02% by more than 4 (run 1: 0.35%, 0.13%). Standing (300) moved by 1 pixel, 6.2% and 0.8%, as in RPCS3.
- **Time:** the RSX needs 23.7 ms for frame 207 (31.3 before); a game step 25.5 ms on average over 120 steps (32.9 in run 2, with the same measuring in it). The 9 exact blends are still 10.7 ms of it.
- **Left:** the title on the console, the exact blends' time, the mist, the 1-pixel shift, reflections, particles, fades. Nothing committed.
- **Ideas for the exact blends' time** (rough guesses, 10.7 to 5 or 6 ms; after the mist, first time each blend alone): leave out the last one's colours (opacity 0, only its alpha counts); Ico's
  shadow in one pass in place of three, or only where the shadow is; one texture read where pixels map one to one; two pictures in turn in place of a copy. Not by default: the RSX's own blending.

## DATE: 2026-12-24 10:21:32 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: the title's mist: every second texture's settings were ignored; particles; SPU test in the plan

- **Plan:** stage 6 begins with the simple savings on the RSX, then one test of the full-screen effects on the SPUs against the RSX, on the console (user, 2026-12-24).
- **Mist, cause:** a texture record is 744 bytes, so every second record's packets (TEX1, TEST, texture offset) begin 8 bytes off a quadword. The PS2 allows for it (two empty words in front,
  two behind); `gs.c` skipped data that was not aligned, so the values of the texture before stayed in force. The mist's largest size is almost black and its smaller ones bright, so that it
  shows only in the distance; with another texture's TEX1 it got one size, the black one. Fixed: the condition is gone.
- **Particles:** `particles()` in `gs.c` draws what `particle.vsm` makes; `MSCNT` starts it and was ignored without a word. 12 sprites per effect at title frame 700; not compared with the PS2.
- **RPCS3:** the title has the mist, by eye as on the PS2. In numbers 1 to 3 levels brighter in some bands and about 7 in others; the bands move from one PS2 picture to the next, as those were read
  while being drawn. First room (207, 308): 0.010% and 0.006% of the pixels differ by more than 2 from before the fix, no further from the PS2.
- **Wrong guesses on the way:** PABE, particles, a scrolling palette, damaged data. A test of the first room with the wrong stage number (0, not 4) gave black pictures.
- **Not checked:** the console (picture and time); other rooms, where the fix changes textures too; whether PABE changes the title. No `ico2/` file changed, so no PAL check.
- **Left:** the title on the console, PABE, the 1-pixel shift, reflections, fades. Nothing committed.

## DATE: 2026-12-24 10:38:18 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: the title on the console, run 1: black screen before the program's first line

- **Launch:** idle console (confirmed by the user), first launch since it was switched on. After 70 s no log and no pictures; the TV showed a black screen, and the user restarts the console.
  webMAN said "XMB" the whole time, so the script's "back on the XMB" was wrong.
- **Cause unknown.** The log is opened first thing in `main`, so none of the drawing code had run. The disc files on the console were compared after the upload. Earlier freezes at a launch:
  one only 30 s after another launch, one while a video was playing.
- **Left:** the same run again after the restart. Nothing committed.

## DATE: 2026-12-24 10:49:06 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: the title on the console, run 2: the mist is there, 31.0 ms per step

- **Launch:** the same program as in run 1, after a restart. It ran and ended by itself, so run 1's black screen had nothing to do with the program; its cause stays unknown.
- **Against RPCS3:** frames 700, 850 and 951: 83 to 87% of the pixels equal, at most 0.31% differ by more than 2 and 0.025% by more than 4.
- **Against the PS2** (951 with 1000): as in RPCS3, 6.6 levels on average, mostly from the bands in the PS2's picture.
- **Time:** 31.0 ms per step on average with the menu standing (limit 33.3), slowest 32.5 without loading; 21 before blur, glow and mist. Little room: stage 6's savings matter for 30 FPS too.
- **Left:** PABE, the 1-pixel shift, reflections, fades, particles against the PS2, other rooms with the texture fix. The third console run was not needed.

## DATE: 2026-12-24 11:37:37 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: stage 6, simple savings in the exact blends: 4.7 ms at the title, 3.5 to 4.1 in the first room, same pixels

- **Measured on the console** in one program that changes between old and new every frame; the pictures (title 700 and 951, room 207 and 308) are equal to those before in every pixel.

| RSX per frame | Before | After | Exact blends before | After |
|---|---|---|---|---|
| Title, standing | 30.0 ms | 25.3 ms | 9.0 ms | 3.9 ms |
| First room | 23.3 to 24.5 | 19.2 to 20.9 | 10.7 to 10.9 | 7.0 to 7.2 |

- **Ico's shadow:** its three blends covered the whole picture. `gs.c` now notes how far the shadow volumes reach in Shadow.c's own picture (cleared each frame) and draws only there, with 32 pixels
  more for the blur, or not at all without a shadow (title). Anything else drawn into that picture: the whole picture again. 4.0 to 4.2 ms before, 0.9 to 1.5 now (room).
- **Fog:** one place read in place of four (`sharpexact.fp`), as its texture is not smoothed: 1.35 to 1.03 ms.
- **Black with alpha 0** (last blend): changes only the alpha, which the RSX does alone: 0.66 to 0.25 ms.
- **Tried and taken out:** drawing into a second picture in place of copying. It saves nothing: the copy is almost free, the time is the pixel program's length (1.35 ms for each smoothed full-screen
  blend). My guess before (10.7 to 5 or 6 ms, mostly from copies) was wrong in its reason. RPCS3 also mixed up a buffer used both for copies and for drawing.
- **RPCS3** ran into its 2 GB memory cap at the title several times (killed; the cap was not raised). Skipped for the rest of the day (user); the shadow change ran only on the console.
- **Mistakes on the way:** a comparison passed on old pictures because the build had failed; the script now deletes them first and stops.
- **Not checked:** other rooms and other characters' shadows; the first room's 1-pixel shift is as before. No `ico2/` file changed, so no PAL check.
- **Left:** motion blur, glow and softening (each about 1.35 ms) for the SPU test; the rest of stage 5. Nothing committed.

## DATE: 2026-12-24 11:46:00 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: recording a session on the console

- `RECORD=1 ps3/tests/console.sh` builds a game somebody plays on the PS3 at real speed. `/dev_hdd0/tmp/ico_record.txt` gets a line for each
  frame: tick, stage, layout, random number, places, controller, and the frame's milliseconds (all, without waiting, RSX). L3+R3 saves
  the picture and writes MARK; held for three seconds it ends the program. The log is on the disk within 0.3 s, so a crash keeps it.
- To be repeatable, screens start only where the game waits for one (`kernelTimed == 2`), as in the untimed tests. **Known difference** in
  these builds only: a frame that takes too long slows the game down. Buttons' pressure is recorded as all or nothing.
- `ps3/tests/replay.py LOG` makes the pad script, `replay.py LOG REPLAY` compares the two logs (a `STATE=1` build plays it). Pad scripts can
  now have any length.
- Built, not run yet. Left: a short recording and its replay on the console, then the long one.

## DATE: 2026-12-24 12:04:58 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: the first recording by the user; black language menu fixed; the RSX hangs in the third intro scene

- **Recorded on the console:** 11,370 frames from the title to the intro's third scene (`recordings/ps3-session1/`, not in git). Replay not run yet.
- **Speed:** stage 42 missed 33 ms in 767 of 1,522 frames; stages 41 and 43 in 8 of 1,320 and 9 of 509.
- **Hang:** after the last frame of the log (stage 43) the RSX made no progress for 2 seconds, just after the copy for an exact blend. The program ended itself but did
  not get back to the XMB; the console was shut down over the network. Cause open; the replay will show whether it is always the same frame.
- **Black language menu, fixed** (`kanbanBoot.c`): the card check sets `fbKeep` (keep the old picture), and on the PS2 the end of loading clears it again. The port loads faster
  (frame 45, PS2 152), so the check ended last and the kept picture was drawn over the menu. The earlier note that the menu was black only during the check was wrong.
  Checked: PCSX2 without a card shows the menu; the port in RPCS3 now too, the same by eye (PCSX2's picture has its known bands). PAL check passes.

## DATE: 2026-12-24 12:33:26 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: the intro's freeze found by replaying the recording: the lightning's packet header

- **The replay is exact:** all 11,370 frames of the user's recording equal (places, motions, random numbers), and it froze at the same frame, 11,377, without the
  RSX time stamps of the recording version.
- **`FROM=N`** (`console.sh`): draws nothing before frame N. The freeze came after about 2 minutes instead of 5 and a half, with the game's state the same.
  First room, frame 308 in RPCS3: 1,261 pixels differ from a full run, by 1.
- **Found by** waiting for the RSX after every draw of that frame, then by stopping at the first impossible register and printing the list before it.
- **Cause:** `lightning.c` writes the number of points through Sony's structure of bit fields for a GIF tag. The PS3's compiler puts the first field at the other end, so the
  count was 0 with the 14 beside it. The points were then read as registers, a picture 0 pixels wide was set, and the RSX stopped for good.
- **Fixed:** the tag is written as a number (`TARGET_PS3`). `gs.c` now stops with a message at a picture without width, instead of hanging the console. PAL check passes.
- **Recording version** beeps once at the start and twice at the end (the console accepts `sys_sm_ring_buzzer` from a normal program), also when quit with the PS button.
- **Left:** run the replay with the fix; `Packet.h`, `DisplayP2O.h` and others have bit fields too, not all checked for use as whole numbers.

## DATE: 2026-12-24 13:01:49 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: freeze fixed on the console; second recording, the whole intro up to the first playable room; missing backgrounds

- **Lightning fix on the console:** the replay went 600 frames past the old freeze and ended by itself; all 11,370 recorded frames equal. Lightning, statues and door look right by
  eye, not compared with the PS2. One launch before that ended in a black screen before the program's first line (as on the morning of the same day); it ran after a restart. Cause unknown.
- **Second recording:** `recordings/ps3-session2/` (not in git), 13,723 frames: title, stages 41, 42, 43, 45, 40, then stage 3, where the user plays. No freeze.
- **Late frames (over 34.5 ms):** stage 1 23%, 41 1%, 42 31%, 43 20%, 45 3%, 40 19%, 3 1%. From frame 4,740 on without part of the picture, so really more.
- **Missing backgrounds** in all three marked pictures: the table of 1,024 converted textures was full at frame 4,740 and new ones were left out. `gs.c` now throws out the texture
  not used for longest (and frees its memory). In RPCS3 with 1,400 forced replacements in the first room: at most 1 of 255 different.
- **Left:** replay the second recording on the console with this; then speed of stages 42, 43 and 40.

## DATE: 2026-12-24 15:10:05 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: the second recording replayed on the console, backgrounds back

- **Replay:** all 13,724 frames equal, about 5 and a half minutes (drawn from frame 4,600 on), ended by itself, nothing new on the "not yet" list. No freeze.
- **Pictures** at the three marks and frames 7,000 and 11,700: complete backgrounds, by eye. Not compared with the PS2.
- **Left:** speed of stages 42, 43 and 40, measured again now that everything is drawn; comparing the intro with the PS2.

## DATE: 2026-12-24 15:23:35 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: the picture on the TV was 7% too wide

- **The game** scales height by 448*4 / (512*3) = 1.167 (`gsb_SetVSMatrix`): it reckons with 4:3 for its 512x448. The port showed 960x672 in 720p, 1.43:1.
- **Now** 896x672 in 720p (4:3 exactly) and 640 wide in 480, as wide as the PS2's own signal (5 clocks of 54 MHz a pixel).
- **Known difference:** a real TV shows about 1.30:1 by calculation (4:3 is 704 of those pixels at 13.5 MHz wide, 480 lines high), 2.6% narrower than 896. Not measured.
- 576 also gets 640 now; its shape there is wrong, as the whole 576 question is open. Pictures for comparisons are taken before this step and do not change.
- Checked in RPCS3 (left edge moved by 32 pixels); not on the console yet, nor in 480.

## DATE: 2026-12-24 16:43:02 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: how fast the RSX would draw 960x720

- New test size: `BIG=1` with `ps3/tests/console.sh` draws 960x720 (`ps3/src/size.h`); the game and its lists still count in 512x448. The normal
  build stays at 512x448. `PART=N` draws only the first N of each 80 frames and logs the RSX's times.
- Both sizes ran on the console with the replay of session 2 (`PART=8`). All 13,724 frames are the same as in the earlier replay, both ended with
  DONE, three pictures of each look complete (by eye). Not run in RPCS3.
- The RSX's time for a frame's list, in ms, from 684 frames (the last 4 of each 8). Not in it: shrinking for the TV (0.3 and 1.8) and copying to it.

| Stage | 512x448 median | 95% under | over 33.3 | 960x720 median | 95% under | over 33.3 |
|---|---|---|---|---|---|---|
| 1 (title) | 26.4 | 43.2 | 24% | 63.0 | 117.1 | 97% |
| 41 | 24.0 | 26.9 | 0% | 48.0 | 51.8 | 100% |
| 42 | 31.8 | 39.5 | 42% | 79.7 | 97.4 | 94% |
| 43 | 25.3 | 32.6 | 0% | 50.4 | 76.0 | 100% |
| 45 | 23.4 | 32.4 | 4% | 51.5 | 92.4 | 97% |
| 40 | 27.8 | 47.9 | 25% | 73.9 | 138.3 | 95% |
| 3 (played) | 16.0 | 17.2 | 0% | 39.6 | 46.3 | 100% |
| all | 25.2 | | 15% | 58.5 | | 98% |

- 3 times the pixels take 2.4 times as long (median). Read as fixed + per pixel: about 6 and 17 ms at 512x448, so most of the time goes to pixels.
- Known limits of the 960x720 version: effects that read the picture do so in steps of the PS2's pixels, small targets keep their size, textures are
  0.8 levels finer everywhere (also the title's mist, which should be left alone).
- Left: 512x448 itself is too slow in stages 1, 40 and 42; cheaper pixel programs come before any higher resolution.

## DATE: 2026-12-24 17:27:22 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: full-screen effects on the SPUs, first two runs on the console: same pixels, not yet faster

- **Built:** `SPU=1` with `ps3/tests/console.sh`. `ps3/src/effects.h` (part of `gs.c`) collects sprites that read a drawn picture and need no depth; the RSX copies the
  pictures to main memory, waits for five SPUs (`ps3/spu/effects.c`, `pixels.h`) and copies the results back. Not in the normal build. Not run in RPCS3.
- **PC test of the pixel arithmetic** against exact.fp's steps: 41 million random pixels, all equal, except blends by the picture's own alpha: up to 0.4% differ by 1.
- **Console, 512x448 and 960x720:** both ended with DONE, game state the same in all 13,724 frames, three pictures each equal to the RSX's in every pixel (one with glow on the SPUs).
- **Time:** slower than the RSX alone: 25.2 to 27.2 ms (512x448) and 57.5 to 64.1 (960x720) with motion blur and softening on the SPUs, more with glow. One pass took the SPUs
  2.0 and 5.8 ms, the RSX 1.35 and 4.0.
- **Cause:** the SPUs' own loops, about 135 cycles a pixel. My first guess, that they waited for each other, was wrong (0.1 ms, measured in the second run).
- **Changed, not yet run:** a loop for each common case, 8 pixels at a time without jumps; same PC test passed.
- **RSX time by kind** (ms a frame, on average, 512x448 / 960x720):

| Stage | Rooms (with the title's mist) | Shadow volumes | Exact smoothed passes | Ico's shadow laid over | Glow's small targets |
|---|---|---|---|---|---|
| 1 (title) | 12.9 / 33.0 | 1.9 / 5.6 | 1.4 / 4.0 | - / 3.0 | 4.0 / 4.5 |
| 42 | 13.2 / 30.6 | 3.5 / 9.6 | 5.4 / 16.0 | 2.0 / 5.8 | 0.7 / 1.3 |
| 40 | 11.9 / 29.3 | 5.8 / 19.0 | 5.4 / 16.0 | 2.5 / 7.3 | 0.7 / 1.3 |
| 3 (played) | 4.0 / 7.6 | 0.6 / 1.6 | 5.4 / 16.0 | 1.1 / 3.3 | 0.7 / 1.3 |

## DATE: 2026-12-24 17:36:41 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: full-screen effects on the SPUs, runs 3 and 4 with faster loops: faster than the RSX, same pixels

- **Console, both sizes:** DONE, game state the same in all 13,724 frames, three pictures each equal to the RSX's in every pixel.
- **Saved per frame**, median of the same frames with all on the RSX, waiting and copying included; motion blur and softening on five SPUs:

| Stage | 512x448 | 960x720 | 960x720 now |
|---|---|---|---|
| 1 (title) | 0.2 ms | 0.6 ms | 62.8 ms |
| 41 | 0.2 | 0.7 | 49.1 |
| 42 | 2.5 | 8.2 | 72.0 |
| 43 | -0.4 | 5.4 | 42.8 |
| 45 | 1.7 | 5.5 | 45.7 |
| 40 | 2.5 | 8.2 | 66.1 |
| 3 (played) | 2.7 | 8.4 | 30.2 (20 frames, none over 33.3) |
| all | 1.5 | 5.5 | 52.4 |

- **One pass** takes the SPUs 0.4 to 0.7 ms (512x448) and 1.1 to 1.9 (960x720), before 2.0 and 5.8; the RSX 1.35 and 4.0.
- **Glow's small passes too:** saves less (0.8 and 4.0 ms over all). They are better left on the RSX.
- **Not in the times:** shrinking for the TV (0.3, 1.8) and the copy to it; the PPU's work to prepare the sprites.
- **Left:** a decision whether this goes into the normal build; cheaper rooms, mist and shadow volumes, which decide the title and stages 40 and 42. Nothing committed.

## DATE: 2026-12-24 17:44:06 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: motion blur and softening on the SPUs in the normal build

- **In the normal build now** (user). Back to the RSX: `make -C ps3 EXTRA=-DEFFECTS=0` after deleting `gs.o`, or `EFFECTS=0` with `ps3/tests/console.sh`.
- **Changed since the console runs:** glow's variant taken out; every way out of the program (quit, stop, time limit, stuck RSX) first ends the SPUs and lets the RSX go on.
- **Checked:** normal and console build; `ps3/tests/pixels.c` (new): 41 million random pixels equal, blends by the picture's own alpha up to 1 off (0.7%).
- **Not checked:** this final version has not run on the console, nor quitting while a handover is pending. No `ico2/` file changed, so no PAL check.

## DATE: 2026-12-24 17:54:36 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: the committed version on the console: same pixels, 1.5 ms less a frame

- **Replay of session 2 at 512x448** with the version of commit dedec7e65: DONE, game state the same in all 13,724 frames, three pictures equal to those drawn by the RSX alone.
- **RSX time**, the same 684 frames: 1.5 ms less (median); frames over 33.3 ms 15% before, 12% now. Stage 42: 42% to 26%; 40: 25% to 22%; title 24% to 23%.
- **Mistake:** a wrong file name in my command launched the 960x720 test version once more before it; it ran through and changed nothing. The user had agreed to one launch.
- **16:9 decided (user):** see PLAN.md, step 5.
- **Not checked:** quitting with the PS button; the picture's shape on the TV.
- **Left:** shadow volumes, then rooms and mist. Not committed: this entry and the plan's.

## DATE: 2026-12-27 09:08:21 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: one script for webMAN

`tools/webman.sh` shows the PS3's state, or sends webMAN one command; it refuses to delete files. It exists so that one
permission rule in the local settings covers it. The address comes from `PS3_HOST` or `git config ps3.host`.

## DATE: 2026-12-27 09:20:47 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: shadow volumes counted in the stencil

- **Before:** each side of a volume was drawn twice with colours, as the RSX's colours stop at 255 and 0. **Now** the stencil counts (`ps3/src/gs.c`, `counting`); `count.fp` makes the
  shadow picture of it in the pass that `nonzero.fp` did. Only used after Shadow.c has cleared its whole picture; otherwise the way before.
- **Two console runs** (user's OK), 512x448, replay of session 2, `PART=8`, old (`COUNT=0`) and new: both DONE, no new messages, game state the same in all 13,724 frames.
- **RSX time of a frame's list,** the same 684 frames, ms:

| Stage | Median before | now | Mean saved | Saved in the heaviest quarter | Over 33.3 ms |
|---|---|---|---|---|---|
| 40 | 25.6 | 22.5 | 4.3 | 14.2 | 22% to 1% |
| 42 | 29.3 | 27.9 | 2.2 | 5.7 | 32% to 21% |
| 43 | 27.2 | 26.8 | 1.9 | 3.4 | 1% to 0% |
| 45 | 21.8 | 18.7 | 2.0 | 2.2 | 2% to 0% |
| title | 26.2 | 26.2 | | | 23% to 10% |
| all | 25.3 | 24.2 | | | 13% to 5% |

- **Pictures:** 5044, 9526, 11686 and 13606 equal. 5526, 6806, 11046 and 12006 differ in 70, 52, 9 and 15 pixels by at most 2, all darker now, in one or two small patches. Probably counts below 0,
  which the old way lost and the PS2 keeps (252 is not 0). Concluded from the code and the shape; not compared with the PS2.
- **Mean saved** leaves out one frame just after a stage was loaded, whose time stamp is garbage.
- RPCS3 skipped (user). No change under `ico2/` or `sce/`, so no PAL check. Test helpers in the scratch folder were lost in a reboot and written anew.
- **Left:** 960x720 not measured; then rooms and mist.

## DATE: 2026-12-27 09:31:54 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: shadow volumes in the stencil at 960x720

- **Two more console runs** (user's OK), `BIG=1`, otherwise as before: both DONE, no new messages, game state the same in all 13,724 frames.
- **RSX time of a frame's list,** the same 684 frames, ms:

| Stage | Median before | now | Mean saved | Heaviest quarter before | now |
|---|---|---|---|---|---|
| title | 62.6 | 62.9 | 6.9 | 107.1 | 86.2 |
| 41 | 47.9 | 47.9 | 0.2 | 50.7 | 50.6 |
| 42 | 71.4 | 64.7 | 6.6 | 81.5 | 72.8 |
| 43 | 45.5 | 42.9 | 6.8 | 68.6 | 54.0 |
| 45 | 46.6 | 42.6 | 6.2 | 61.9 | 50.5 |
| 40 | 65.6 | 57.1 | 14.2 | 117.8 | 78.9 |
| 3 (played) | 31.2 | 30.7 | 0.4 | 33.2 | 33.3 |
| all | 53.6 | 49.0 | | | |

- Frames over 33.3 ms: still 89%. The mean leaves out frame 11044, which took 138 ms once in the new run and 75 in the old; cause not known.
- **Pictures:** 5044 equal; the others differ in 625 to 15,323 of 691,200 pixels by up to 20. Nearly all are within 40 pixels of the left and right edges and brighter now. Inside, only
  341 (5526) and 78 (9526) pixels, by 1.
- **Why the edges:** at 960 wide, sprites do not cover the picture's first column (`add()` moves by half a game pixel, there nearly one real pixel), so the shadow picture was never cleared there. The
  first column also shows leftovers in the black bars, in both versions, and not at 512 wide. The old way spread that column as shadow; the stencil is cleared whole. To be fixed with the 720p mode.

## DATE: 2026-12-27 09:45:39 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: what rooms and mist cost

- **Test:** `ROOMS=1` with `ps3/tests/console.sh` draws one frame of every 80 nine (since the second run ten) times, each time with one thing changed (`rooms` in `gs.c`), and logs the times. Two console
  runs (user's OK), replay of session 2, 171 frames each, both DONE; the game state is the same in all 13,724 frames in both. Drawing the same frame twice differs by 0.24 and 0.05 ms (median).
- **Saved by each change,** mean over all frames, ms (median frame 22.8 at 512x448, 49.8 at 960x720):

| Change | 512x448 | 960x720 | 960x720, heaviest quarter (75.7) |
|---|---|---|---|
| Hidden surfaces never worked on | 0.1 | 0.7 | 1.2 |
| No see-through models (mist and the like) | 4.2 | 12.7 | 26.0 |
| No models at all | 10.0 | 20.8 | 34.6 |
| Models without pixels | 4.1 | 14.9 | 28.4 |
| Models with an almost empty pixel program | 3.3 | 11.9 | 23.2 |
| Models with a short program, not rounded as on the PS2 | 1.1 | 3.8 | 6.0 |

- **Hidden surfaces:** nothing to gain. **See-through models:** 25 ms at the title, 21 in stage 40, 16 in 42 (960x720), next to nothing in 43, 45 and 3.
- **Vertices and commands** (no models, less one pixel): 3 to 12 ms, most in stage 43; about the same at both sizes. Not split further.
- **PPU:** the guess that the RSX waits for it was wrong at 960x720: with the whole list there first, 0 to 4 ms less, in some stages more. Not run at 512x448.
- **Everything but models** is over half: about 13 ms of 23 and 29 of 50. At 960x720 for each frame: Ico's shadow laid over 2 to 8, two exact single-colour layers 3 to 8, fog 3.7, glow 4 to 6, clears and
  other plain colours 2 to 4, title's large sprites 8.
- The pixel counter stopped partway through both runs (0 from then on), so no pixel numbers are used. Why the short program saves so little is open: probably reading the textures, not shown.
- **Not committed.**

## DATE: 2026-12-27 10:02:44 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: single-colour layers and Ico's shadow, the same pixels in less time

- **`color.fp`:** the fog's base colour, the fade and the brightness lay one colour with one alpha over the picture; 10 instructions, before 38 (`flatexact.fp`, still used for the rest).
- **`shadow.fp`:** Shadow.c's three sizes in one pass, 173 instructions, before 3 x 91 and three copies of the picture. `gs.c` collects the three; any other order or setting takes the way before.
- **PC:** `ps3/tests/programs.py` (needs numpy, the system's Python): old and new on 8.3 million random pixels each, none different; three planted faults caught.
- **Two console runs** (user's OK), replay of session 2, `PART=8`, against the runs of b688aa915: DONE, game state the same in all 13,724 frames, all eight pictures equal to the pixel at both sizes.
- **RSX time,** the same 684 frames, median, ms:

| Stage | 512x448 before | now | 960x720 before | now | saved (median of each frame's) |
|---|---|---|---|---|---|
| title | 26.2 | 25.5 | 62.9 | 60.5 | 0.7 / 2.9 |
| 41 | 24.2 | 23.5 | 47.9 | 45.2 | 0.7 / 2.1 |
| 42 | 27.9 | 27.4 | 64.7 | 60.7 | 1.1 / 3.2 |
| 43 | 26.8 | 26.9 | 42.9 | 39.3 | 0.0 / 3.9 |
| 45 | 18.7 | 18.0 | 42.6 | 40.5 | 0.6 / 2.1 |
| 40 | 22.5 | 21.8 | 57.1 | 55.0 | 0.9 / 2.8 |
| 3 (played) | 12.7 | 11.3 | 30.7 | 27.9 | 1.1 / 2.9 |
| all | 24.2 | 23.6 | 49.0 | 46.7 | 0.7 / 2.3 |

- Over 33.3 ms: 5% to 3%, and 89% to 87%. Less than my estimate for 960x720 (4 to 8 ms where both are used). Only two frames were over 8 ms slower: 7365, just after a stage was loaded (garbage time stamp, as before), and 11044, slow and
  uneven in every run; why is not known.
- No change under `ico2/` or `sce/`. **Not committed.** Idea: the other programs copy their inputs into registers first (`mesh.fp` 6 of 28 instructions, `gs.fp` 11 of 71); without that they may be faster.

## DATE: 2026-12-27 10:27:08 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: the models' pixel program in two registers, hardly faster

- **`mesh.fp`:** 2 registers and 24 instructions, before 9 and 28, the same arithmetic. `gs.c` hands over some numbers already divided.
- **First version wrong:** on the console all models were missing or wrong. Cause: `cgcomp -a` makes a wrong `MUL` when it reads a texcoord (see `docs/lessons.md`). RPCS3 showed the same.
  `ps3/tests/programs.py` had missed it, because it works from the program's text; it now refuses that form.
- **Fixed version:** PC, 2.8 million random pixels, none different. Two console runs (user's OK), replay of session 2, `PART=8`: DONE, game state the same in all 13,724 frames, all
  eight pictures equal to the pixel at both sizes.
- **RSX time saved,** the same 684 frames, median: **0.09 ms** at 512x448 (23.6 to 23.5) and **0.45 ms** at 960x720 (46.7 to 46.1; title 0.73, stage 40 0.88, 42 0.87). Over 33.3 ms: 3% and 87%, as before.
- **So the guess was wrong:** registers and program length are not what makes the mist slow. The nearly empty program, which reads no texture, had saved 3.3 and 11.9 ms, so reading the
  textures is the next suspect. Not shown yet.
- **Built, not run:** a new set of ways for `ROOMS` in `tests/console.sh`, for see-through models only: smallest texture size, no mixing of two sizes, no smoothing, no blending, no texture,
  the RSX's own choice of size, no colours written.
- No change under `ico2/` or `sce/`. **Not committed.**

## DATE: 2026-12-27 10:36:29 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: the mist's cost is not the textures; most likely pixels that nobody sees

- **One console run** (user's OK), 960x720, replay of session 2, 171 frames drawn ten times, only see-through models changed. RSX time saved, mean, ms:

| Change | all | title | stage 40 | stage 42 |
|---|---|---|---|---|
| texture's smallest size | -0.1 | 0.0 | 0.0 | 0.1 |
| not mixed from two sizes | 0.0 | 0.0 | 0.0 | 0.0 |
| nor smoothed | 0.1 | 0.5 | 0.2 | 0.1 |
| the RSX's choice of size | 0.3 | 0.5 | 0.2 | 0.1 |
| not blended | 0.5 | 0.9 | 1.6 | 0.2 |
| no colours written | 0.5 | 1.0 | 1.7 | 0.3 |
| a program that does nothing | 8.5 | 17.1 | 13.8 | 10.8 |

- **So** neither reading textures nor the memory costs much; working out the pixels does.
- **The time does not follow the visible pixels.** At the start of the title the mist takes 10.9 ms and none of its pixels passes the tests; later 0.37 million take 21.6 ms and 4.25 million
  27.4. So many are worked out and thrown away: hidden ones, or ones with alpha 0. Which, is not known yet.
- **Not set up in the port:** the RSX's Zcull memory, which rejects hidden pixels before the program runs, and tiled memory for the depth.
- **The pixel counter** did not break: it stops at 2^32. The test now sets it to 0 for each frame.
- **Built, not run:** `ROOMS` now counts the mist's transparent and hidden pixels, and times it with every pixel failing the depth test. `simple.fp` is gone, as nothing uses it.
- No change under `ico2/` or `sce/`. **Not committed.**

## DATE: 2026-12-27 10:48:44 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: the mist was drawn twice

- **One console run** (user's OK), 960x720, 171 frames drawn seven times, only see-through models changed. RSX time saved, mean, ms:

| Change | all | title | 40 | 41 | 42 | heaviest quarter |
|---|---|---|---|---|---|---|
| no alpha test (more pixels) | 5.8 | 11.2 | 9.2 | 5.9 | 8.9 | 12.2 |
| no depth test either (still more) | 6.3 | 12.2 | 10.7 | 6.4 | 9.0 | 13.3 |
| every pixel fails the depth test | 0.3 | 0.3 | 1.6 | 0.3 | 0.1 | 0.0 |
| a program that does nothing | 8.5 | 17.1 | 13.8 | 8.0 | 10.9 | 18.8 |

- **Cause:** without the alpha test the mist takes about half as long, with more pixels. The game's textures ask for: alpha 96 or more writes colour and depth, less writes colour only
  (`Texture.c`, `toolMakeRegs`). The RSX cannot do both at once, so `gs.c` drew each such model twice, solid rooms too.
- **Rejecting pixels by depth saves nothing here:** with all of them failing, the time is the same. So the RSX runs the program first; whether Zcull would change that is not tested.
- **Now `gs.c` draws once** where the second time changes nothing: all pixels pass, none can, or the depth is not written anyway. It knows the lowest and highest alpha of each texture and
  model (`evenAlpha()`), with one to spare for rounding; characters (`body.vp`) only in the last case. The rest is still drawn twice.
- **May change a few pixels** where the depth is not written: a model's see-through triangles now come in the game's order, as on the PS2, not first those that pass and then the others.
- Built for both sizes and the normal version. **Not run yet, not committed.** No change under `ico2/` or `sce/`.

## DATE: 2026-12-27 10:57:19 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: mist drawn once where that is the same, measured

- **Two console runs** (user's OK), replay of session 2, `PART=8`: DONE, game state the same in all 13,724 frames, all eight pictures equal to the pixel at both sizes (against the version with
  the shorter `mesh.fp`). The other order of see-through triangles does not show in these eight.
- **RSX time,** the same 684 frames, median, ms:

| Stage | 512x448 before | now | 960x720 before | now | saved (median of each frame's) |
|---|---|---|---|---|---|
| title | 25.5 | 23.0 | 60.1 | 52.9 | 2.0 / 4.1 |
| 41 | 23.2 | 22.5 | 44.8 | 42.0 | 1.3 / 3.9 |
| 42 | 27.1 | 25.0 | 59.8 | 55.8 | 1.1 / 3.7 |
| 43 | 26.8 | 27.1 | 39.2 | 39.5 | -0.3 / 0.1 |
| 45 | 17.8 | 17.6 | 40.4 | 40.2 | 0.0 / 0.1 |
| 40 | 21.9 | 18.5 | 53.8 | 44.9 | 3.5 / 8.2 |
| 3 (played) | 11.5 | 11.3 | 27.8 | 27.7 | 0.0 / 0.0 |
| all | 23.5 | 22.3 | 46.1 | 43.4 | 0.7 / 2.8 |

- Over 33.3 ms: 3% to 1%, and 87% as before.
- **Slower frames, not explained:** at 512x448, 9 of 684 are over 3 ms slower: 10805 (79 ms, a nearly empty picture that took 1.7 before), 8965 and 8966 (35 for 27), 11044 (uneven in every run). At
  960x720 only one (4324, 5 ms, and 48 in an older run). One run each, so they may be chance.
- **Left:** dropping the alpha test altogether had saved 5.8 ms on average at 960x720. The rest should be models with both kinds of pixels that write depth; those are still drawn twice.
- No change under `ico2/` or `sce/`. Committed together with the steps above (user's OK).

## DATE: 2026-12-27 11:06:00 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: what each full-screen draw costs, and clears without a pixel program

- **Correction:** commit 1b543b402 holds only the removal of `simple.fp`, by mistake, and does not build; b7cf9bb5e has the rest of what its message says.
- **`ROOMS` logs each sprite** with its settings, pixels and time (`ROOMS=3`: only three ways, faster). One console run (user's OK), 960x720, 172 frames, ms for each frame on average:

| Draw | ms | in % of frames |
|---|---|---|
| fog (depth read through a palette, laid over exactly) | 3.7 | 97 |
| Ico's shadow, three sizes in one pass | 3.1 | 77 |
| shadow volumes, counting | 2.7 | 81 |
| title: a 256x128 picture added over the whole screen | 1.9 | 33 |
| brightness, fade and the like in one colour (`color.fp`) | 2.8 | 99 |
| plain clears, and black layers that change only the picture's alpha | 2.6 | 97 |
| black band that is blended but only overwrites (ALPHA 0x64, FIX 128) | 0.7 | 85 |
| all sprites | 26.2 | |

- **Now:** clears and alpha-only layers use the RSX's own clearing with a scissor (`sweep()`), if they are one rectangle without depth, tests or masks and with alpha 0 or at least 128. The black band is drawn without
  blending, so it needs no copy of the picture. Expected: about 3 ms less at 960x720.
- **PC:** the rectangle's edges for all 108,800 places in steps of 1/16 pixel, both sizes, against exact fractions: none wrong.
- Built for both sizes and the normal version. Run and committed with the next step. No change under `ico2/` or `sce/`.

## DATE: 2026-12-27 11:15:08 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: clears without a pixel program, measured

- **Two console runs** (user's OK), replay of session 2, `PART=8`: DONE, game state the same in all 13,724 frames, all eight pictures equal to the pixel at both sizes.
- **RSX time,** the same 684 frames, median, ms:

| Stage | 512x448 before | now | 960x720 before | now | saved (median of each frame's) |
|---|---|---|---|---|---|
| title | 23.0 | 22.3 | 52.9 | 50.3 | 1.0 / 2.9 |
| 41 | 22.5 | 21.3 | 42.0 | 39.2 | 1.0 / 2.9 |
| 42 | 25.0 | 24.4 | 55.8 | 53.3 | 0.2 / 2.4 |
| 43 | 27.1 | 27.3 | 39.5 | 37.0 | -0.1 / 2.4 |
| 45 | 17.6 | 17.2 | 40.2 | 37.8 | 0.5 / 2.4 |
| 40 | 18.5 | 17.8 | 44.9 | 42.4 | 0.8 / 2.4 |
| 3 (played) | 11.3 | 10.7 | 27.7 | 25.9 | 0.8 / 1.9 |
| all | 22.3 | 21.6 | 43.4 | 41.2 | 0.8 / 2.4 |

- Over 33.3 ms at 512x448: 2 of 684 (84 with 34.9 ms, 11044 with 125.8); at 960x720 84%, before 87%.
- **The slower frames of the run before did not come back** (10805, 8965, 8966), so those were chance. 11044 is slow in every run (53 to 126 ms); why is still not known.
- No change under `ico2/` or `sce/`. Committed with the step above (user's OK).

## DATE: 2026-12-27 11:17:59 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: the fog in one pass

- **Before:** the depth became a picture of fog colours (`fog.fp`), which `sharpexact.fp` then laid over a copy of the game's picture. **Now** `fogged.fp` reads the depth, looks up the colour and blends, in one program.
  Only for ZFog.c's usual settings with each pixel in its own place; anything else goes the way before.
- **PC:** `programs.py` compares it with the two old programs: 4.1 million random pixels, none different.
- **At 960x720 the pictures will differ a little:** the way before chose the fog in the PS2's 512x448 steps, now each pixel gets it from its own depth. At 512x448 that is the same.
- Built for both sizes and the normal version. Run and committed with the next step. No change under `ico2/` or `sce/`.

## DATE: 2026-12-27 11:26:34 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: the fog in one pass, measured

- **Two console runs** (user's OK), replay of session 2, `PART=8`: DONE, game state the same in all 13,724 frames. **512x448:** all eight pictures equal to the pixel.
- **960x720:** 0.1 to 2.1% of the pixels differ, as expected, at most 35 of 255, over 8 in at most 551 pixels of a picture; mostly near edges. Each pixel now has the fog of its own depth.
- **RSX time,** the same 684 frames, median, ms:

| Stage | 512x448 before | now | 960x720 before | now | saved (median of each frame's) |
|---|---|---|---|---|---|
| title | 22.3 | 21.8 | 50.3 | 48.2 | 0.7 / 2.0 |
| 41 | 21.3 | 20.9 | 39.2 | 36.9 | 0.7 / 2.0 |
| 42 | 24.4 | 24.0 | 53.3 | 51.3 | 0.2 / 2.0 |
| 43 | 27.3 | 27.2 | 37.0 | 35.1 | 0.1 / 2.0 |
| 45 | 17.2 | 16.6 | 37.8 | 35.8 | 0.4 / 2.0 |
| 40 | 17.8 | 17.2 | 42.4 | 40.4 | 0.7 / 2.0 |
| 3 (played) | 10.7 | 10.5 | 25.9 | 23.9 | 0.7 / 2.1 |
| all | 21.6 | 21.0 | 41.2 | 39.0 | 0.6 / 2.0 |

- Over 33.3 ms at 512x448: 3 of 684 (84, 11044, and 6645 with 34.5 ms, 28 to 29 in the three runs before; not slower at 960x720, so probably chance). At 960x720 75%, before 84%.
- 11044 again slow in both runs (70 and 153 ms); why is not known.
- No change under `ico2/` or `sce/`. Committed with the step above (user's OK).

## DATE: 2026-12-27 11:30:44 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: looking for the cause of slow frame 11044

- **From the logs so far:** with `PART=8` the first frame of each group seems to take 300 to 1,200 ms. That is not real: its end mark only reaches the RSX after the skipped frames. Three jumps are left, in every run:
  3441 and 4801 (the first ones drawn in a new room; 52 to 96 ms) and 11044 (53 to 153 ms).
- **Guess, not shown:** the PPU converts textures or models that are new, while the RSX waits. The other draws of 11044's group take the usual 17 to 20 ms.
- **`WORK=1` in `tests/console.sh`** logs for each list what the PPU did: its time, the wait for the RSX, textures converted, thrown out for room, and models copied. With `PART=80` no frame is left out, so it shows
  the stutters of the whole recording as a player gets them.
- Built, with the normal version too. Run in the next step. No change under `ico2/` or `sce/`.

## DATE: 2026-12-27 11:38:23 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: the whole recording without leaving out frames

- **One console run** (user's OK), 512x448, `PART=80`, `WORK=1`: DONE, all 13,724 frames in 323 s. Median: 20.8 ms of RSX time, 21.8 ms for a frame. RSX time over 33.3 ms: 157 frames (1.1%).
- **The guess about 11044 was wrong:** no new textures or models there, and an ordinary list.
- **The RSX's time was measured wrongly for some frames.** The end mark waited for the PPU's next commands. If the PPU did something else first, that counted as RSX time. 11044 is such a frame: 68 ms, but the PPU
  waited only 5.6 ms for the RSX. It can matter where the PPU does not wait for the RSX: 3,766 of the 13,724 frames here. Perhaps that is why stage 43 showed no gains at 512x448; not checked. The test now sends the mark at once.
- **Next guess:** `sceCdRead` in `disc.c` stops the whole game until the hard disk is done; the PS2 reads while the game goes on. The next version logs each read.
- **Also seen:** new textures and models cost little on average (0.5 ms a list for models), up to about 40 ms of PPU time in one list just after a room is loaded. Frames 10339 to 10394 (stage 45), between the samples of all runs so far, take
  34 to 132 ms, and there the RSX really is the cause.
- Built, with the normal version too: `WORK=10380 FROM=10300`. Run in the next step. No change under `ico2/` or `sce/`.

## DATE: 2026-12-27 11:43:47 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: 11044 is a disc read, the slow stretch is dust drawn twice

- **One console run** (user's OK), 512x448, `WORK=10380 FROM=10300 PART=80`: DONE. 947 reads in the recording, 41 MB, 1.8 s together; nearly all take under 1 ms.
- **11044:** a read of 896 sectors (1.75 MB) stops the game for 126 ms; with the end mark sent at once, the RSX takes only 19.6 ms there. The seven large reads (125, 593, 3409, 4742, 7396, 11044, 12618; 43 to 144 ms) all are
  the next room, loaded ahead in the background (`StageManager.c`, `iosCdvdBackGroundRead`). On the PS2 the game goes on meanwhile. **Known difference until `disc.c` reads in the background.**
- **10339 to 10394 (stage 45):** four groups of sprites, 192 in all, take 92 to 110 ms: dust close to the camera, larger than the screen, with alpha 1 or 2 of 128, through `gs.fp` (71 instructions).
- **Again drawn twice** for the alpha test, though they write no depth. The rule for models (`evenAlpha()`) now holds for sprites too. They only add light, so the order does not matter: the same pictures expected, in half the time.
- Built, with a version without the change to compare pictures, and the normal version. Run in the next step. No change under `ico2/` or `sce/`.

## DATE: 2026-12-27 11:54:17 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: dust drawn once, measured

- **Two console runs** (user's OK), 512x448, every frame from 10300 on, without and with the change: DONE, game state the same in all 13,724 frames, pictures 10360, 10386 (both in the dust), 11046 and 13606 equal to the pixel.
- **RSX time in frames 10339 to 10394:** median 69.0 to 41.7 ms, slowest 132.8 to 71.7. Elsewhere 14.7 ms (median), as before.
- **Left:** 52 of the 56 frames over 33.3 ms after frame 10310 are still over it. The dust alone takes 54 ms in frame 10386: each pixel of its sprites runs the 71 instructions of `gs.fp`, which smooths the texture exactly.
- **Decided by the user:** large reads go to the background with the system's own `sysFsAioRead`, without a thread of our own, to keep the PPU free for 60 FPS. Unpacking files may move to an SPU later.
- No change under `ico2/` or `sce/`. **Not committed.**

## DATE: 2026-12-27 11:56:17 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: large reads in the background

- **`disc.c`:** reads of 1 MB or more go to the system's `sysFsAioRead` and the game goes on; `sceCdSync` says "still reading" until the system is done. In the recording only the next stage's preload is that large.
  Smaller reads stay as they were, so replays should stay the same. If the system refuses, it reads as before and says so in the log.
- **One read at a time:** another read, or a break, first waits for the one in the background, as its buffer is still being written.
- **To check on the console:** the same game state in all frames; no pause at 11044 and 12618; how much the game slows down while the system reads.
- Built, with the normal version too. **Not run yet, not committed.** No change under `ico2/` or `sce/`.

## DATE: 2026-12-27 12:15:06 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: large reads in the background, measured

- **First console run** (user's OK) stuck before the first disc read: `sysFsOpen` was called before the system's file module was loaded. Now `sysModuleLoad(14)` and `sysFsAioInit` come first (`ready()`).
- **Second run** (user's OK), 512x448, every frame from 10300 on: DONE, game state the same in all 13,724 frames, pictures 10360, 10386, 11046 and 13606 equal to the pixel.
- **The seven large reads** keep the game for 0.1 ms each, before 45 to 145. Frame 11044: 58.9 to 20.4 ms, 12618: 156.1 to 17.5. While the system reads (12 frames at 12618), no frame took more than 18.7 ms; before the change 16.6.
- **Not covered:** a small read during a large one still waits for it. It did not happen in the measured frames.
- The normal version builds. No change under `ico2/` or `sce/`. **Not committed.**

## DATE: 2026-12-27 12:25:38 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: dust drawn only where it adds something

- **One console run** (user's OK) saved the dust's texture and corners of 12 frames, to look at on the PC: 100 to 200 sprites, up to 61 screens of pixels, strength 0 to 9 of 128, a texture with an alpha of at most 125.
  Colour * alpha is rounded down, so strength 0 and 1 add nothing at all, and the others only in the middle of the picture.
- **`sprinkle()`, `strips()`:** each texture keeps the highest alpha of 64x64 parts; each sprite is drawn in up to 12 strips with the scissor, same corners, so the same places in the texture. Up to 61 screens become 16.5.
- **On the PC**, the same C with the saved data: 11.2 million pixels that need drawing at 512x448 and 33.7 million at 960x720, none missed, none drawn twice.
- **Known difference:** where a sprite adds nothing over an earlier one that did, the picture's alpha stays 1 to 9 instead of 0. As far as seen the game only asks if it is 128 or more. The colours are not affected.
- Built, the normal version too. **Not run yet, not committed.** No change under `ico2/` or `sce/`.

- **First console run of it** (user's OK): DONE, but the new way was never taken: times, pictures and alphas exactly as before. `draw()`'s size of the largest sprite is 0 for these on purpose. Now measured from the corners;
  textures that end at their edge or a region are handled too (PC: again none missed, none doubled, in three edge modes). The next test logs whether it is used.
- **Second console run** (user's OK), 512x448, every frame from 10300 on: used; game state the same in all 13,724 frames, pictures 10360, 10386, 11046 and 13606 equal to the pixel, alpha too.
- **RSX time in frames 10339 to 10394:** median 41.5 to 24.4 ms, slowest 71.4 to 30.5: no dust frame over 33.3 ms any more. Frame 10386: the four draws 54 to 16 ms.
- **PPU:** 4.3 ms more a dust frame (median), at most 6.6. Too much for 60 FPS; the user suggests an SPU. Not known yet: how much is the search for the strips, how much the 700 draw commands.
- The dust's texture ends at its edge (CLAMP 5), it does not repeat.

## DATE: 2026-12-27 12:48:58 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: the dust's strips and draw commands on an SPU

- **`spu/strips.c`** on the sixth SPU, beside the five for the effects: for each group of dust sprites it finds the strips and writes the RSX's commands itself. The PPU copies corners and texture peaks (up to 37 KB) and calls the commands from its own list.
- **No waiting on the PPU:** the commands begin with a jump to itself; the RSX waits there until the SPU writes the first line, last of all. 16 jobs at most; without a free one, or without SPUs, `gs.fp` draws it all as before.
- The search is in `spu/strips.h`; the PPU no longer does it.
- **On the PC**, the real `spu/strips.c` with stand-ins for its memory transfers and the saved dust: every command as `rsxDrawVertexArray` writes it, none of 11.2 (960x720: 33.7) million pixels missed or doubled, alpha 0 everywhere it must be.
- **The sixth SPU is now taken** (sound and movies may need one later). Built, the normal version too. **Not run yet, not committed.** No change under `ico2/` or `sce/`.
- **One console run** (user's OK), 512x448, every frame from 10300 on: DONE, no freeze; the SPU did the dust in all 180 frames that have enough of it. Game state the same in all 13,724 frames, the four pictures equal to the pixel, alpha too.
- **PPU:** 0.3 ms more a dust frame than without any of this (median), at most 0.8; on the PPU it was 4.3 and 6.6. **RSX:** 23.7 ms (median), 30.5 at most, as before: it does not visibly wait for the SPU.
- **The same at 960x720, one run** (asked for by the user): DONE, game state the same in all 13,724 frames, the SPU used in all 180 dust frames. Dust frames 10339 to 10394: RSX 61.2 ms (median), 87.3 at most, all over 33.3.
  The four dust draws of 10386 take 48.7 ms (512x448: 16.2). After the dust 35.4 ms (median), 1903 of 3337 frames over 33.3. Pictures not compared: there is no run of the old way at this size with the dust.

## DATE: 2026-12-27 13:26:03 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: the dust at 960x720 before and after; room-load pauses

- **One console run of the old way at 960x720** (user's OK; dust drawn whole, once): DONE, state the same. Pictures 10360, 10386, 11046 and 13606 equal to the pixel to the new way's, alpha too.
- **RSX in frames 10339 to 10394:** median 115.3 to 61.2 ms, slowest 205.1 to 87.3. The PPU's median is the same, 8.4 ms. Still far over 33.3.
- **After the dust** (36 logged frames, stages 3 and 40) the RSX's time at 960x720 goes to: blended room models (mist) 11.8 ms a frame, solid ones 7.1, Ico's shadow 6.5, small effects 5.1, shadow volumes 4.6.
- **Room-load pauses** (512x448 logs): 100 to 400 ms while almost nothing is drawn, the longest just after a room's last file is read; and single small reads that take 90 to 130 ms instead of 1. Left for later.

## DATE: 2026-12-27 13:39:30 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: Ico's shadow drawn only where there is one

- **One console run** (user's OK) saved Shadow.c's three pictures every 240 frames of the whole recording: 46 with a box to draw in. On average 17% of the box can change anything (`shadow.fp`, 173 instructions, ran over all of it).
- **`shadowParts()` in `gs.c`, `shadow()` in `spu/strips.c`:** the RSX copies the three pictures to main memory and writes a label; the SPU marks the squares of 16 game pixels with an alpha other than 0 (or smoothed with one)
  and writes commands that draw only those. The same SPU and the same waiting as for the dust.
- **On the PC**, the real SPU program with the 46 saved shadows, at both sizes: nothing missed, nothing doubled, 27% of the box drawn, 12.5 pieces on average, 54 at most. The dust's test passes as before.
- Built, the normal version too. **Not run yet, not committed.** No change under `ico2/` or `sce/`.
- **One console run at 960x720** (user's OK): DONE, no freeze; game state the same in all 13,724 frames, pictures 10360, 10386, 11046 and 13606 equal to the pixel, alpha too. PPU: no change (median).
- **Ico's shadow:** stage 40 9.0 to 4.1 ms (mean), stage 3 1.4 to 1.0. **Stage 45 unchanged, 3.2 ms:** its shadow has strength 128, which `shadow.fp` does not do, so three single draws as before.
- **After the dust** the median frame of the RSX takes 34.5 ms, before 35.4; over 33.3 ms: 1824 of 3335, before 1902.

## DATE: 2026-12-27 13:53:17 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: Ico's shadow at full strength in one pass too

- **`shadow.fp`** now also does strength 128 (stage 45): where a size makes the picture's alpha 128, the sizes after it change nothing there, as the PS2's test of that alpha has it. 4 instructions more. Such shadows take `shadowParts()` too.
- **On the PC** (`tests/programs.py`, now with full strength often): 5.5 million pixels, none different from three passes of `exact.fp`; the program before fails.
- Built, the normal version too. **Not run yet, not committed.** No change under `ico2/` or `sce/`.
- **One console run at 960x720** (user's OK): DONE; game state the same in all 13,724 frames, pictures 10360 and 10386 (this shadow), 11046 and 13606 equal to the pixel, alpha too. PPU: no change (median).
- **Ico's shadow:** stage 45 3.2 to 1.5 ms (mean of 7 logged frames), the other two rooms as before. Frames 10300 to 10394: the RSX's median 47.3 to 43.7 ms.
- **After the dust** the median frame of the RSX takes 33.3 ms, before 34.5; over 33.3 ms: 1655 of 3335, before 1824.
- **Next largest single draws at 960x720** (31 logged frames after the dust): the shadow volumes 5.0 ms a frame, two of the small targets 2.5 and 2.1.

## DATE: 2026-12-27 14:06:58 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: shadow volumes cost what they cover; Zcull set up

- **Shadow volumes at 960x720:** 0.4 ms for 869 sides in one frame, 11.9 for 467 in another: the many layers of screen they cover, not their number. They only count in the stencil where they pass the depth test.
- **The RSX runs the pixel program for hidden pixels too,** as its Zcull was never set up (see the mist's test with every pixel failing). Homebrew that runs on the console sets it up the same way (GitHub: Gadega/ship-of-gadeguion, TheMrIron2/fzgx-ps3, Mayo1970/halo-ce-ps3).
- **Now** (`startDepth()` in `screen.c`): the depth lies in tiled memory (lines of 4096 bytes at 960 across, 2048 at 512), Zcull for "larger is nearer". On only for draws with a depth test of that direction; off until the next clear
  after a draw that writes depths without a test. If the system refuses, all works as before; the log says which.
- Built, the normal version too. **Not run yet, not committed.** No change under `ico2/` or `sce/`.
- **One console run at 960x720** (user's OK): DONE, Zcull accepted (0); game state the same in all 13,724 frames, pictures 10360, 10386, 11046 and 13606 equal to the pixel, alpha too.
- **After the dust** the RSX's median 33.3 to 26.7 ms; over 33.3 ms: 681 of 3335 frames, before 1655. Whole frame 36.0 to 29.4. In the dust (10300 to 10394) 43.7 to 41.9.
- **For each frame** (logged frames after the dust): mist 11.8 to 8.1 ms, shadow volumes 5.0 to 2.2, solid rooms 7.3 to 6.6; the rest as before.
- Once a frame a sprite writes depths without a test (PRIM 446, TEST 30000) and turns it off until the next clear. Where in the frame that is, is not looked at yet.
- 512x448, the normal size, not run with it yet.
- **One console run at 512x448** (user's OK), compared with the last one at that size, before both shadow changes: DONE, Zcull accepted; game state the same in all 13,724 frames, the four pictures equal to the pixel, alpha too.
  After the dust the RSX's median 14.6 to 11.7 ms, over 16.7 ms: 355 of 3327 frames, before 1056. In the dust 19.4 to 16.8. The PPU 0.3 ms more (median).
- **The whole frame** at that size hardly changes, 16.9 to 16.7 ms: there it is no longer the RSX that decides.

## DATE: 2026-12-27 15:13:30 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: the pictures in tiled memory too, no gain; a frozen console

- **Tried:** the main picture, the shown one and the 12 spare ones for effects in tiled memory (lines of 4096 bytes at 960 across, 2048 at 512), the depth in other memory banks than the colours (`gcmSetTileInfo`'s last number 2).
- **First run froze the whole console** within seconds (no ping, no log left; restarted by hand). Probable cause, not proven: `gs.c` bound the second tile while the RSX was already drawing. With both bound before
  the first drawing it ran twice without trouble. Homebrew binds tiles at the start or waits for the RSX first (TheMrIron2/fzgx-ps3).
- **The tests' log** now also writes its first 40 lines to `ico_log.txt.first`, on the disc at once, so that something is left after a freeze.
- **RPCS3**, language menu at 960x720: the same with tiles, without, and with the old line length. The PPU's direct reading of the picture gave another one there; for this test `screenPicture()` had the RSX copy it first.
- **Two console runs** (user's OK), 960x720 and 512x448: DONE; game state the same in all 13,724 frames, the four pictures equal to the pixel, alpha too.
- **After the dust** the RSX's median 26.7 to 26.5 ms at 960x720 and 11.7 to 11.8 at 512x448; the mean of the same frames 0.01 and 0.04 ms slower. Mist 8.1 to 7.6 ms a logged frame, but small targets and sprites a little slower.
- **For 1440x1080** (1080p in 4:3), each frame carried on in a straight line from the two sizes: 0.0 ms gained. The frames themselves there: median 54 ms, 98% over 33.3; in the dust 89 ms. An estimate, not measured.
- So the speed of the RSX's memory is probably not what holds it back here; more likely its pixel programs and the number of pixels.
- **Taken out again** (user), with the bank number and `screenPicture()`'s copy; to be tried again at 1280x720 and 1920x1080 if nothing else makes those fast enough. The code is on the local branch `tiled-pictures`. No change under `ico2/` or `sce/`.
- **Native 1080p** stays a long-term goal (user).

## DATE: 2026-12-27 15:19:26 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: dust with a program of 16 instructions instead of 71

- **What all the logged dust shares** (session 2, stage 45): sprites that only add, no perspective, colour 128, the same 64x64 texels in the corner of a 256x256 texture; 98% of their area enlarged 4 times or more.
- **`enlarged()` in `gs.c`:** the RSX draws those texels once with `gs.fp`, 16 times as large (1024x1024, 4 MB), with the PS2's smoothing in steps of 1/16. Again only when the texture is another. Drawn in 8 parts, as the depth, always set, is only as large as the picture.
- **`dust.fp`:** reads that copy once for each pixel; 16 instructions and 2 registers, `gs.fp` 71 and 6. Other sprites that only add keep `gs.fp`.
- **On the PC** (`tests/programs.py`): 1.4 million pixels of sprites of any size at strengths 1 to 128, none different from `gs.fp`.
- Built, the normal version too. No change under `ico2/` or `sce/`.
- **Two console runs** (user's OK), 960x720 and 512x448: DONE; game state the same in all 13,724 frames, pictures 10360, 10386, 11046 and 13606 equal to the pixel, alpha too. The copy was made once in each run.
- **Frames 10339 to 10394** (the thick dust), the RSX's median: 53.3 to 40.3 ms at 960x720 (highest 73.8 to 61.2), 20.6 to 16.4 at 512x448 (27.2 to 23.2). Frames 10300 to 10394: 41.9 to 34.2 and 16.8 to 14.4.
- **The dust alone** in frames 10380 to 10387: 40.5 to 47.9 ms, now 23.7 to 27.6, at 960x720; 13.7 to 16.1, now 8.2 to 9.6. After the dust nothing changes.
- **Less than the instructions promise** (71 to 16): something else now decides, not looked at yet. Perhaps writing and blending the many layers, or the first pass that only stores alpha.
- **For 1440x1080**, in a straight line from the two sizes: about 85 ms (median) in the thick dust. An estimate.
- **Making the copy** costs one frame (10331, as the dust begins) 25 ms more at 960x720 (33.8 to 58.9) and 5 at 512x448 (13.7 to 18.8), for the same 1024x1024 pixels; why so different is not known. To do: one of the 8 parts a frame, with `gs.fp` until it is whole.

## DATE: 2026-12-27 15:41:39 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: what limits the dust; its first pass once, its texture in small blocks

- **One console run at 960x720** (user's OK), the copy made in 8 parts, one a frame: DONE; game state the same in all 13,724 frames, pictures 10360, 11046 and 13606 equal. Frame 10331 34.4 ms instead of 58.9, each of the 8 about 0.5 more.
- **Frames 10380 to 10387, each with one thing changed**, the RSX's ms for the four groups of dust: first pass (only makes the stored alpha 0) 5.1 to 6.2, the dust 18.8 to 21.6. The dust without its program and texture 8.5,
  without blending 13.7, reading always the same texel 13.3. The first pass without blending: no gain. The PPU waiting for the SPU first: no gain, so the RSX does not wait for the SPU.
- **On the PC:** at 960x720 the first pass draws 8.4 million pixels in frame 10384, the dust 8.6. Half of the dust's add something. Finer strips or looking at the colours too would save only 5%.
- **First pass:** the SPU remembers which sprites have made the alpha 0 and leaves out those behind and inside one of them, also from the groups of dust drawn just before (`follows`). On the PC with the saved dust: 62.4 to 29.3 million pixels, none missed.
  **Known difference,** as before but in more places: the alpha under dust may stay 1 to 9 (of 128) where the PS2 has another number from 0 to 9. As far as seen, only 128 or more is asked for.
- **The copy** is now stored swizzled, in 16 parts of 256x256, 4 a frame, each drawn beside it and moved by the RSX's transfer.
- **Two console runs with both** (user's OK), 960x720 and 512x448: DONE; game state the same in all 13,724 frames, pictures 10360, 10386, 11046 and 13606 equal to the pixel, alpha too.
- **First pass** in frames 10380 to 10387: 5.1 to 6.2 ms, now 0.9 at 960x720; 0.26 at 512x448.
- **The swizzled copy is slower:** the dust alone 18.8 ms in lines, 21.7 swizzled (frame 10380, 960x720). Why is not known. Taken out again: in lines, 8 parts, one a frame.
- Together therefore little gained: frames 10339 to 10394 40.3 to 39.6 ms (median) at 960x720, and 16.4 to 17.9 at 512x448. With the copy in lines not run yet.
- **Two console runs with the copy in lines** (user's OK), 960x720 and 512x448: DONE; game state the same in all 13,724 frames, the four pictures equal to the pixel, alpha too. After the dust nothing changes.
- **Frames 10339 to 10394,** the RSX's median: 36.7 ms at 960x720 (40.3 before the first-pass change, 53.3 before `dust.fp`), highest 60.9 (73.8); 36 of 54 over 33.3. At 512x448 15.8 (16.4, 20.6), highest 23.1 (27.2). Frames 10300 to 10394: 32.5 and 13.8.
- **Frame 10380 at 960x720:** first pass 0.9 ms, dust 18.6, the rest 16.5.
- **One long frame in each run** (10381, 112.6 and 77.5 ms, neither the RSX nor the list) is the test's own: the 40th line of `ico_log.txt.first` goes to the disc there.
- **For 1440x1080** in a straight line: about 76 ms (median) in the thick dust. An estimate.

## DATE: 2026-12-27 16:12:03 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: solid rooms were drawn twice too, the second time without a single pixel

- **One console run at 960x720** (user's OK) with each model's passes timed and counted in six groups of 8 frames: DONE; game state the same in all 13,724 frames, pictures 10360, 11046 and 13606 equal.
- **Solid rooms:** the second pass, for pixels that fail the alpha test, takes 2.6 to 4.9 ms a frame and draws 0 pixels. **Cause:** `evenAlpha()` only knew the test "at least" (5); all 639 logged model draws ask for "more than" (6),
  so for models that write depth it never applied. The entry "mist drawn once where that is the same" gained only from models that do not write depth.
- **Now** it knows both. The triangles' alphas (127 x 128 / 128 for nearly all) are well above 96. A split by triangle, the idea before, is not needed: no large model has some triangles below and others above.
- **Mist, second pass:** 0.3 to 3.6 ms a frame, part of it for the same reason. The rest of the mist (8 to 12 ms in stage 40) is drawn once already.
- **Next to look at:** a mist model in stage 40 with 864 corners takes 3 ms with 0 visible pixels in some frames, so Zcull does not reject them there.
- Characters (`body.vp`) are still drawn twice.
- Built, the normal version too. No change under `ico2/` or `sce/`.
- **Two console runs** (user's OK), 960x720 and 512x448: DONE; game state the same in all 13,724 frames, pictures 10360, 10386, 11046 and 13606 equal to the pixel, alpha too.
- **After the dust** the RSX's median 26.7 to 23.3 ms at 960x720, over 33.3 ms: 421 of 3335 frames, before 683; whole frame 29.4 to 26.0. Stage 45 25.9 to 21.9, stage 40 30.1 to 26.9, stage 3 21.7 to 18.7.
  At 512x448 11.8 to 10.6, over 16.7 ms: 282 of 3335, before 361; the whole frame stays at 16.7 and the PPU's part is 0.3 ms longer (median), not explained.
- **In the dust** (10300 to 10394) 32.5 to 28.9 at 960x720 and 13.8 to 13.0 at 512x448.
- **For 1440x1080** in a straight line: 47 ms (median) after the dust, before 55. An estimate.
- **Zcull is on** for all models, also for the mist model that takes 3 ms with 0 visible pixels; it goes off only at the end of the frame (draw 229 of 230 or so, 432 in frame 12373). Why it does not reject that model is open.

## DATE: 2026-12-27 16:44:12 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: the hidden mist layer cost nothing, the SPUs' trips do; characters drawn once

- **Correction:** the 3 ms of the mist model with 0 visible pixels (entry above) was motion blur's trip to the SPUs. The time marks stand at the start of each draw, and the copies and the wait came before the next mark,
  so they counted as whatever was drawn before. Zcull does reject that model. Kind 08 (small sprites) had the same mistake: 5.1 ms a frame is really 0.7 at 960x720. The trips now have a mark of their own, `fe` (`effects.h`).
- **Characters and cloth** (`body.vp`): `evenAlpha()` works out their alpha as the vertex program does, so where all pixels pass they are drawn once.
- **Two console runs** (user's OK), 960x720 and 512x448: DONE; game state the same in all 13,724 frames, pictures 10360, 10386, 11046 and 13606 equal to the pixel, alpha too.
- **RSX median after the dust:** 23.29 to 23.20 ms at 960x720 (over 33.3 ms: 421 to 397 of 3335 frames), 10.63 to 10.35 at 512x448. Less than the 0.3 to 0.7 ms expected at 960x720.
- **The SPUs' trips**, every frame, all rooms: 7.4 ms of the RSX's time at 960x720 and 2.7 at 512x448 (median of 44 frames, copies and waiting included); of it the SPUs 5.8 and 2.1.
- **Three trips, four sprites:** 1.9, 1.8 and 2.1 ms at 960x720 (0.69, 0.63, 0.82 at 512x448). The last one does two sprites, 1.05 ms each: those take the fast loop (`USUAL` in `spu/pixels.h`), the first two the general one.
  A fast loop for those two as well could save about 1.5 ms at 960x720 and 0.5 at 512x448. An estimate, nothing built.
- Built, the normal version too. No change under `ico2/` or `sce/`. The logging of each sprite and trip was only in the test versions.
- **Left:** the fast loop; a commit.

## DATE: 2026-12-27 16:47:51 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: fast SPU loops for motion blur and glow's large sprite

- **Correction to the entry above:** of the two sprites in the general loop only the first is motion blur; the second is glow's small feedback picture stretched over the screen (`pasteFeedBackAreaToFB()`).
- **Two more fast loops** (`spu/pixels.h`): `SOLID`, alpha 128 all over, no tint (motion blur); `PLAIN`, as `USUAL` with a tint (glow). They need no table for the alpha: the same whole-number formula gives it for every tint up to 128 (all 33,024 cases equal).
- **Checked on this PC:** `ps3/tests/pixels.c` with the new loops: 41 million random pixels, none wrong; with a planted error 3 million are.
- **60 FPS:** motion blur and glow have a fixed strength per frame, see `docs/60fps.md`.
- **Two console runs** (user's OK), 960x720 and 512x448: DONE; game state the same in all 13,724 frames, pictures 10360, 10386, 11046 and 13606 equal to the pixel, alpha too.
- **SPU time:** motion blur 1.91 to 0.95 ms, glow 1.78 to 1.30, softening unchanged 2.12 (960x720); 0.69 to 0.37, 0.63 to 0.47, 0.82 (512x448). The trips in all, copies included: 7.4 to 6.0 and 2.7 to 2.2 ms.
- **RSX median after the dust:** 23.2 to 21.7 ms at 960x720 (over 33.3 ms: 397 to 333 of 3335 frames; whole frame 25.9 to 24.4) and 10.35 to 9.84 at 512x448.
- **Decided by the user:** motion blur keeps its strength per frame at 60 FPS, so it gets weaker; open to changing it later or a slider.
- No change under `ico2/` or `sce/`.
- **Left:** a commit; the 6.0 ms that remain: about 4.4 SPU work, 1.6 copies.

## DATE: 2026-12-27 17:04:18 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: the SPUs pick texels by table; writing to the RSX's memory themselves is slower

- **Smoothing sideways** (`pairs()`, `sideways()` in `spu/pixels.h`): a table for each sprite says which bytes of 8 texels make two pixels, instead of a lookup for each texel. Pairs whose texels lie further apart are done one by one afterwards.
- **No copy back:** the SPUs write each result to main memory and to the RSX's memory (`Op.also`; only the last sprite of a trip that covers those lines). Each SPU then reads 128 bytes back from there, so that DONE cannot overtake the pixels.
- **Checked on this PC:** `ps3/tests/pixels.c`, now also with texels in order as the game has them: 41 million pixels, none wrong. The writes to the RSX's memory cannot be checked there.
- **Two console runs with both** (user's OK): DONE, game state and pictures the same, but slower: the trips 6.0 to 7.5 ms at 960x720 and 2.2 to 3.6 at 512x448, RSX median 21.7 to 23.4 and 9.8 to 11.4.
  The SPUs' own time rose by 0.4 to 1.0 ms a trip. Not separated: the writes themselves, or reading back at the end.
- **Direct writes taken out again**, the RSX copies back as before. The tables stay. No change under `ico2/` or `sce/`.
- **Two console runs with the tables alone** (user's OK): DONE; game state the same in all 13,724 frames, pictures 10360, 10386, 11046 and 13606 equal to the pixel at both sizes.
- **A small gain:** motion blur 0.95 to 0.86 ms, glow 1.30 to 1.26, softening 2.12 to 1.98 (960x720); 0.37 to 0.32, 0.47 to 0.45, 0.82 to 0.76 (512x448). The trips in all 6.0 to 5.7 and 2.2 to 2.1 ms.
  RSX median after the dust 21.7 to 21.4 ms (over 33.3 ms: 333 to 326 of 3335 frames) and 9.84 to 9.73.
- **For 1440x1080** in a straight line: 43 ms (median) after the dust, before today's character and SPU changes 47. An estimate.
- **Mistake:** both ideas went into one test, so it took two more runs to tell them apart.
- **Left:** largest now at 960x720, besides the dust: models that blend in stage 40 (mist), 8.2 ms a frame there.

## DATE: 2026-12-28 07:53:33 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: a shorter pixel program for mist layers of one colour

- **What stage 40's mist is** (logs of 2026-12-27, 960x720): the same four models of 24 corners, drawn twice: added to the picture (strength 9 or 10 of 128), then taken off (4 or 5). Eight layers of about 0.17 million pixels and 0.45 ms each,
  2.5 ns a pixel; in some frames also one of 96 corners over the whole picture, 1.3 ms.
- **Not done: adding and taking off in one pass.** The PS2 stops at white in between, so bright pixels would come out brighter.
- **`layer.fp`:** 15 instructions, `mesh.fp` 24. For models whose corners all have one colour (at most 128), without light, with a texture of one alpha: colour, alpha and blend factor are then known before. Everything else keeps `mesh.fp`.
- **Checked on this PC:** `ps3/tests/programs.py` compares it with `mesh.fp`: 24 rounds of random pixels, none different; a planted error is caught.
- No change under `ico2/` or `sce/`.
- **Two console runs** (user's OK), 960x720 and 512x448: DONE, game state and pictures the same, but nothing gained: no model used the new program. Stage 40's layers have one colour, no light and one alpha as hoped,
  but the colour is 255 (the full-screen one e8edef), not at most 128 as I had assumed.
- **Now** any colour: one more instruction stops at 255 as the PS2 does, 16 in all. On this PC again 24 rounds, none different; without that instruction the test fails.
- **RPCS3 first from now on today** (user: the PS3 is unsupervised). Old and new version with session 2's pad script, 6 of every 80 frames from 11040, 512x448 and 960x720, 42 to 54 s each: pictures 11045, 12325 and 12405 (stage 40)
  equal in every pixel, and `layer.fp` in use for 249 logged draws, about 9 a frame. Software drawing, so no times.
- **Two console runs** (user's OK, unsupervised), 960x720 and 512x448: DONE; game state the same in all 13,724 frames, pictures 10360, 10386, 11046 and 13606 equal to the pixel at both sizes.
- **A small gain, much less than hoped:** the layer over the whole picture 1.31 to 0.84 ms (960x720) and 0.44 to 0.28 (512x448), as the shorter program would suggest. The eight layers together only 3.5 to 3.45 and 2.08 to 1.86 ms.
  Stage 40's median: 0.0 ms less at 960x720; 0.16 at 512x448, where 163 of 1800 frames are over 16.7 ms, before 196. My guess was 1 to 2 ms at 960x720.
- **So the eight layers do not wait for the pixel program.** They read a 16-colour texture of 256x256 that has only its full size (MXL 0), the full-screen one reads 32x32. So texels of neighbouring pixels most likely lie far apart, and
  the RSX waits for its memory. The test of 2026-12-27 with the smallest size saved nothing in stage 40 because there is no smaller one. Not shown yet. Smaller sizes would change the pixels: the PS2 reads the full size too.
- **Idea, not built:** the RSX gets each texel as 4 bytes. If the texture is grey with one alpha, one byte (B8, spread by the remap) holds the same, a quarter of the memory. Whether it is grey is to be looked up first.
- **Left:** that.

## DATE: 2026-12-28 09:07:27 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: the mist's texture is grey; anisotropic filtering as a later option

- **Looked up in RPCS3** (temporary log, not in the source), stage 40, frames 11040 to 12405: the 256x256 textures with one alpha, as stage 40's eight layers use, are grey in every texel, alpha 128. One byte for each texel would hold the same.
- **RPCS3 stood still** in the first try: something else on this PC connected to its debugger port (127.0.0.1:2345), which pauses the game. My test settings now have no such port.
- **Anisotropic filtering:** a later option, see PLAN.md. `gs.c` chooses the texture size by distance as the PS2 does (`TXL`), and most textures have only one size.
- **Left:** grey textures with one byte for each texel, first in RPCS3.

## DATE: 2026-12-28 09:12:48 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: grey textures with one byte for each texel

- **What:** a texture whose whole palette is grey with one alpha, and that has only its full size, goes to the RSX as B8: one byte, spread to the three colours by the remap. `draw()` gives its alpha, as for textures without one. Others stay at four bytes.
  `texture()` now works out the palette once for each texture (`decode()`), not in `convert()`. The dust's own way leaves such textures out.
- **RPCS3**, old and new version, all pixels equal: 11045, 12325 and 12405 at 512x448 and 960x720; 800 (black), 1600, 2400, 3200, 4800, 6400, 8000, 9600 and 10400 at 512x448.
- No change under `ico2/` or `sce/`.
- **RPCS3, once more:** all eight mist layers of stage 40 and some other models use the one-byte form (logged).
- **Two console runs** (user's OK, unsupervised), 960x720 and 512x448: DONE; game state the same in all 13,724 frames, pictures 10360, 10386, 11046 and 13606 equal to the pixel at both sizes.
- **The eight layers did wait for their texture:** 3.45 to 2.0 ms a frame at 960x720, 1.87 to 0.8 at 512x448. Other models as before.
- **Stage 40's median:** 24.7 to 23.1 ms at 960x720 (over 33.3 ms: 325 to 293 of 1800 frames), 11.7 to 10.7 at 512x448 (over 16.7 ms: 163 to 35). Stages 45 and 3 as before. After the dust in all: 21.4 to 20.3 and 9.7 to 9.1 ms.
- **For 1440x1080** in a straight line: 41 ms (median) after the dust, before 43. An estimate.
- **Left:** what the 293 frames of stage 40 over 33.3 ms at 960x720 have in common.

## DATE: 2026-12-28 09:28:03 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: stage 40's slow frames at 960x720 are its cage scene, mostly shadows

- **Where** (existing logs): 289 of the 293 frames over 33.3 ms are two stretches, 12020 to 12196 (median 38.7 ms) and 12279 to 12398 (36.3). The others: 10815 (room just loaded) and 11714 to 11716. At 512x448 the same frames take 15.5 to 16.1 ms.
- **What is on the screen** (RPCS3): the cutscene with the hanging cage seen from near, its shadow over much of the picture.
- **What costs more there,** 12374 (36.8 ms) against 11046 (25.2): laying the shadow over the picture (`shadow.fp`, 173 instructions) 5.9 to 1.9 ms, shadow volumes 4.3 to 0.4, solid rooms 5.3 to 2.8, second passes for textures with mixed alpha 3.0 to 1.0.
  Shadows are 8 of the 11.6 ms. The SPUs' trips (5.8) and the rest are about the same.
- **Not known:** the first and slower stretch has no detailed log. A measuring version for it (frames 12100 to 12107 drawn piece by piece) is built, not run.
- No source changed.

## DATE: 2026-12-28 09:44:01 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: see-through letterbox bars in RPCS3 were a setting, not the port

- **Reported:** the bars in the cage scene's screenshots look too transparent. True for those pictures: they came from RPCS3 (and were brightened x2).
- **On the PS3** the bars are solid black (0 in every pixel, picture 11046, both sizes). The game asks for full strength (128) there in RPCS3 too.
- **Cause:** RPCS3 with `Write Color Buffers` off. The picture that goes to the SPUs and back is then out of step with RPCS3's own copy. With the setting on, same program: bars 0, mean
  difference from the console's 11046 0.51 levels (13.34 before), alphas 14 and 255 as on the console (all 0 before).
- **Left:** the last 0.51 (at most 42 in one pixel) is not explained; the RPCS3 run also starts drawing later (11030, console 10300).
- **Earlier RPCS3 pictures** since the effects moved to the SPUs have this fault. "Old and new are equal" there compared two pictures with the same fault; for the last changes the console's pictures were equal too.
- From now on RPCS3 runs have `Write Color Buffers: true`. No source changed.

## DATE: 2026-12-28 09:57:34 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: the cage scene's slowest stretch is counting shadow volumes

- **RPCS3 first** (`Write Color Buffers` on), the same file: 12100 and 12180 drawn, bars black. **Then one console run** (user's OK, unsupervised), 960x720: DONE, game state the same in all 13,724 frames, bars 0.
- **RSX per frame,** sum of the logged kinds, medians of 8 frames, drawn piece by piece (so a little more than in normal play):

| | 11046 (usual) | 12100 to 12107 (first stretch) | 12372 to 12379 (second) |
|---|---|---|---|
| counting the shadow volumes (one draw) | 0.4 | 9.9 | 4.2 |
| laying the shadow over the picture | 1.8 | 6.6 | 5.9 |
| solid rooms | 2.8 | 3.5 | 5.3 |
| all | 23.7 | 40.4 | 38.1 |

- **Shadows are 14.3 of the 16.7 ms** that the first stretch costs more than a usual frame.
- **Corrected:** "skip the empty parts of the shadow's rectangle" is no new idea: `shadowParts()` has the SPU leave them out already.
- **Not tried:** the volumes only count in the stencil, but the colour picture stays attached (masked). Without it the RSX may count faster; only the console can show that.
- **Seen again:** the first column at 960x720 is not black in the bars (up to 55), as in RPCS3. Known, part of the real 720p mode. No source changed.

## DATE: 2026-12-28 10:08:56 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: counting shadows without a colour picture: no gain, taken out

- **Tried:** no colour picture attached while the shadow volumes are counted (RSX command 0x220), instead of only a colour mask.
- **RPCS3:** 12100 and 12180 at 960x720, old and new equal in all pixels. **One console run** (user's OK, unsupervised): DONE, game state the same in all 13,724 frames, both pictures equal to the old version's.
- **Result:** 9.91 to 9.90 ms (median of 12100 to 12107); frame 12150 as a whole 40.6 before and after. The mask alone is as quick. Taken out; no source changed.
- **Next idea, not tried:** Shadow.c's picture is only read at 256 pixels wide or less, but its volumes are counted at 960x720. Counting at the PS2's 512x448 is a third of the pixels. It needs a small
  copy of the depth, and the shadow's edge would change a little, probably towards the PS2's.

## DATE: 2026-12-28 10:36:58 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: larger pictures count shadows at the PS2's size

- **What:** when the picture is larger than 512x448, the shadow volumes are counted in a depth and stencil of 512x448 (`gs.c`, `SMALLER`). `depth.fp` draws the depth into it once a frame, each pixel the
  nearest one's, and sets the stencil to 0. `count.fp`'s picture is 512x448 then too. Shadow.c only reads it to make its picture of 256, so the finished shadow is no coarser.
- **RPCS3** (`Write Color Buffers` on), 512x448: 12100 and 12180 equal in all pixels. 960x720, old and new: 11045, 12100, 12180, 12325, 12405 differ in 2,144 to 7,158 of 691,200 pixels, by at most 5
  (more than 2 in at most 27).
- **Shadow.c's own 256x256 picture against the one of the 512x448 version:** 832 pixels differ at 12100 (before 910), 668 at 12180 (755). So the new way is a little nearer to the PS2's size. Not compared with the PS2 itself.
- **First tried with the RSX's scaled copy** for the depth: the shadow moved by 0.06 pixels, and RPCS3 ignored a start one pixel further in. How the console rounds there is not known, so it is drawn instead.
- **Known difference:** the shadow's edge at 960x720 by up to 5 levels against the version before, as above.
- **Not known: the time.** The small depth has no Zcull and is not tiled, which costs something. Only the console shows it. Nothing under `ico2/` or `sce/` changed.

## DATE: 2026-12-28 10:48:21 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: the smaller shadow count on the PS3: half the time, but what follows got slower

- **One console run** (user's OK, unsupervised, the same file in RPCS3 first), 960x720: DONE, game state the same in all 13,724 frames. Old and new pictures: 3,640 and 3,578 pixels differ, by at most 3, as in RPCS3.
- **12100 to 12107:** counting 9.90 to 4.96 ms, but blended models after it 7.0 to 12.8. **Stage 40 as a whole got slower:** median 32.6 to 34.6 ms, over 33.3 ms 284 to 327 of 585 frames.
- **Probable cause:** the separate small depth. When the surface got other depth memory, the RSX seems to have lost what Zcull knew, so the mist ran its program for hidden pixels again. Not proven.
- **Now** the small depth lies in the same memory, below the picture's own (`DEPTH_H`), and the Zcull area covers both. RPCS3: 12100 and 12180 at 960x720 equal to the separate small depth's, 512x448 equal
  to the version before all this. **Not run on the PS3 yet;** if Zcull is lost there too, the change is taken out.

## DATE: 2026-12-28 10:53:35 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: the small depth below the picture's own does not help the mist; taken out

- **One console run** (user's OK, unsupervised, the same file in RPCS3 first), 960x720: DONE, Zcull accepted for the larger area, game state the same in all frames compared, pictures as in the run before.

| ms (12100 to 12107), 960x720 | before | separate small depth | in the same memory |
|---|---|---|---|
| counting the shadow volumes | 9.90 | 4.96 | 3.72 |
| blended models after it | 7.00 | 12.80 | 12.79 |
| stage 40's median frame (585) | 32.6 | 34.6 | 33.8 |
| stage 40, frames over 33.3 ms | 284 | 327 | 300 |

- **So "other depth memory" is not the cause,** or not the only one. What both versions share, and the version before did not: the count is drawn with Zcull off, the large stencil is not cleared, and the
  surface is 512 across while depth is tested. Which of these slows the mist, or whether it is Zcull at all, is not known.
- **The first stretch did gain** (median 38.8 to 37.1), the second lost (36.1 to 39.1): the count is cheaper there to begin with, the mist's loss the same.
- **Taken out,** the source is as committed. The change is kept as a patch outside the repository.
- **If the mist kept its speed,** the first stretch would come to about 32.5 ms (38.7 less 6.2, in the frames drawn piece by piece), just under 33.3. An estimate.

## DATE: 2026-12-28 11:00:51 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: a test for what slows the mist after the smaller shadow count

- **One program, six ways in turn, a new one each frame:** 0 as committed; 1 the smaller count; 2 as 0, the count without Zcull; 3 as 1, the large stencil cleared too; 4 as 0, with a change to the other
  surface size and back; 5 as 0, with the small depth drawn but not used. A test only, not in the source; kept as a patch outside the repository.
- **RPCS3,** 960x720, 12180 to 12185 against the committed version: at most 3 levels different, in at most 4,251 pixels. The pictures saved are one frame behind the way's number.
- **Not run on the PS3 yet.**

## DATE: 2026-12-28 11:09:36 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: found what slowed the mist: the large stencil was no longer cleared

- **One console run of the six-way test** (user's OK, unsupervised), 960x720: DONE, game state the same in all frames compared.

| ms, one frame each, 12100 to 12107 | counting | blended models | all |
|---|---|---|---|
| as committed (0, 5, 4) | 9.9 to 10.1 | 6.9 to 7.8 | 38.5 to 39.4 |
| 1: smaller count | 3.7 | 13.0 | 38.4 |
| 2: as committed, count without Zcull | 10.9 | 7.7 | 40.2 |
| 3: smaller count, large stencil cleared too | 3.7 | 6.9 | 32.3 |

- **Whole frames** against the committed version (median; the frame's line in the log is one behind the way's number): way 3 is 6.2 ms faster in 12020 to 12196 and 2.1 ms in 12279 to 12398.
- **Why** clearing a stencil that nothing uses then helps is not known; it probably keeps Zcull useful. That the other depth memory or the surface's size does it is ruled out for this case (ways 4 and 5 cost nothing).
- **Back in the source:** the smaller count with that clear. RPCS3: 512x448 equal in all pixels (12100, 12180); 960x720 12180 to 12185 against the committed version: 3,744 to 5,747 pixels differ, by at most 3.
- **Left:** one console run of the version itself.

## DATE: 2026-12-28 11:28:00 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: the smaller shadow count confirmed on the PS3

- **One console run** (user's OK, unsupervised, the same file in RPCS3 first), 960x720: DONE, game state the same in all 13,724 frames; 12180 against the version before: 3,578 pixels differ, by at most 3.

| RSX, 960x720 | before | now |
|---|---|---|
| 12100 to 12107, all | 38.7 ms | 32.4 |
| counting the shadow volumes there | 9.9 | 3.7 |
| 12020 to 12196, median; over 33.3 ms | 38.8; 162 of 169 | 32.4; 41 |
| 12279 to 12398, median; over 33.3 ms | 36.1; 120 of 120 | 34.1; 99 |
| stage 40 from 11990, median; over 33.3 ms | 32.6; 284 of 585 | 29.2; 143 |
| stage 3, median | 16.8 | 16.6 |

- **512x448** draws as before (RPCS3, equal in all pixels). Nothing under `ico2/` or `sce/` changed.
- **Left:** 143 frames, nearly all in the cage scene. Largest there now: blended models 7.0 ms, laying the shadow over the picture 6.6, the SPUs' trips 5.8.

## DATE: 2026-12-28 11:38:02 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: where graphics stands; what the title does when left alone; a break from graphics

- **Asked: how complete are the graphics?** The main techniques work on the PS3 in the title and stages 1, 3, 40, 41, 42, 43 and 45. Not finished: fades, reflections. Missing: PABE (seen once, frame 513). Known error: sprite
  texture places, about 4% of the language menu's pixels. Particles are not compared with the PS2. 960x720 is a test mode only, without its first column. No percentage: most of the game has not been drawn yet.
- **Asked: does the title show a real-time demo or only the movie?** Both in turns, read from `op.c` (PAL), not watched: after boot the real-time scene, then the menu; after 10 s without input the trailer; the title again without the
  scene; after 10 s the scene, and so on. It is a scripted scene with Ico and six other figures (probably the horsemen and their horses, not checked), not play. Start skips it. Useful as a test without a recording.
- **Decided (user):** a break from graphics. `PLAN.md`, step 5, has the state and what to go on with.
- **Since the entry before:** the smaller shadow count was committed and pushed (`5eec35b6c`). No source changed since.

## DATE: 2026-12-28 11:44:26 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: sound, what the game sends and what the PS2's driver does

- **Read:** the game's sound code, `sce/libsndn2/sound.c`, the PAL disc's sound driver (14 KB, disassembled outside the repository), the disc's stream table and sound banks. Result: `docs/sound.md`.
- **The driver is small:** nearly every command becomes one or two settings of the sound chip. Only the streams have logic of their own.
- **Less is needed than feared:** no music from notes on the disc, no noise, no vibrato. 48 voices, two stereo streams, one kind of reverb.
- **Easily missed:** the driver tells the game each voice's envelope and how far streams have been read; voices are freed and streams go on only by that.
- **Plan:** compile the library as it is, put the port's own mixer behind the command list. Nothing built yet; nothing run on the PS3 or in an emulator.

## DATE: 2026-12-28 12:13:36 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: the mixer, first on the PC

- **Pitch table:** the two odd entries in Sony's driver are probably typing mistakes (0x938 for 0x983, 0xD0C for 0xE0C). PCSX2's source and its ICO entry have nothing on them. No sound of the disc uses them.
- **New:** `ps3/src/mixer.c`, the driver and the sound chip in plain C, and `ps3/tests/mixer.py` with `mixer.c`, which run Sony's library unchanged on it on the PC and write sound files.
- **Checked, streams:** 19 s at 48000 Hz, both sides: all 912,000 samples of each as expected. The expected values come from a separate decoder, but from the same description of the chip.
- **Checked, sounds:** all 3,526 in the disc's banks played. None refused. Those that stay silent have no note, or only one that stops another sound; a few have a pause first.
- **Not checked:** reverb and envelope against anything but the ear; nothing against a real PS2 or PCSX2 yet. ffmpeg's decoder rounds differently from the chip, so it is no exact reference.
- **PS3:** builds with the mixer in it, not called yet, not run.
- **Speed on the PC:** a minute of music with reverb takes about half a second. The PPU or an SPU is to be measured.

## DATE: 2026-12-28 12:46:25 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: the mixer in the game; an old fault that silence had hidden

- **New:** `ps3/src/audio.c` connects Sony's library to the mixer and to the PS3's audio output. Banks' headers are turned to the PS3's byte order; the library's stubs are gone.
- **Music:** right at once in RPCS3.
- **Effects never started.** Not a fault of the mixer: since 2026-12-23 the port built the key for finding a sound bank with its halves the wrong way round, so none was found. The
  streams' "already open?" check and the fight music had the same fault, never turned for the PS3. Now one macro, `SQ_KEY` in `s_init.h`.
- **Checked in RPCS3** with recording 2: all 24 effects start, tones and samples as on the PC, two runs exactly the same. The fight music's fix is not tested: no recording has a fight.
- **PS2 build:** still matches (PAL).
- **Speed in RPCS3 (without effects yet):** 0.25 ms for 256 samples, which last 5.33 ms; 61 of 11,341 blocks late on this PC. Says little about the PS3.
- **Left:** a run on the PS3, which needs `SNDN2DRV.IRX` copied there first; vibration with sounds; the sound of movies; comparing with a real PS2.

## DATE: 2026-12-28 13:06:15 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: sound on the PS3

- **Committed and pushed:** the mixer in the game (`9b808ead3`).
- **Run on the PS3:** recording 2 at real speed with sound, after the same build ran in RPCS3. Ended by itself. `SNDN2DRV.IRX` is now in the console's `/dev_hdd0/ico/`.
- **Sound:** 24 effects started, the same number as in RPCS3; music as there. The last effects differ, because at real speed the pad script drifts against the game. Judged from the saved sound, nobody listened at the console.
- **Mixing:** 1.54 ms for 5.33 ms of sound, at most 4.23, 1 of 94,536 blocks late. About 29% of one PPU thread, on the console's side of what RPCS3 cannot tell (0.25 ms there).
- **Too slow in places:** 30 FPS in stage 1 and most of 41, but stretches of 42, 43, 45 and 40 at 15 to 24 FPS. Older runs were not at real speed, so they do not say whether the mixer
  causes it. To find out: the same run without mixing.
- **Left:** that run; cheaper mixing; sound of movies; vibration; the fight music; a comparison with a real PS2.

## DATE: 2026-12-28 13:20:04 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: the mixer is what slows the game

- **New test option:** `SILENT=1` of `ps3/tests/console.sh` mixes nothing; everything else runs.
- **Run on the PS3:** as the one before, without mixing. The boy ends within a unit of the same place, so the two compare well.

| Stage | Mean with mixing | Without | Frames in stretches over 40 ms, with | Without |
|---|---|---|---|---|
| 42 | 36.6 ms | 33.7 | 24% | 0% |
| 43 | 41.5 | 33.6 | 32% | 0% |
| 45 | 39.5 | 33.7 | 21% | 1% |
| 3 | 35.6 | 35.7 | 21% | 21% (just after loading) |

- **Result:** without mixing the game holds 30 FPS in all these rooms, apart from moments after loading. So the graphics are not the cause.
- **Not told apart:** without mixing, music does not move on either, so its disc reads are missing too, as is the saving of the sound by the test itself.
- **Left:** make mixing cheaper, then move it off the PPU.

## DATE: 2026-12-28 13:25:32 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: a cheaper mixer with the same samples

- **Waste found by reading `mixer.c` and its machine code:** three filters of 39 products a sample, of which most multiply by 0 (now 10, twice, using that they mirror); a remainder for
  each of the reverb's 16 places; 48 voices looked at for each sample (now each voice makes up to 256 at once, silent ones none); the envelope worked out for each sample (now only
  when its counter runs over); signed 2-byte loads and shifts by a variable, which the PPU runs as slow microcode.
- **Same output:** 12,144,000 samples a side of music and effects with reverb on the PC, and all 464 s of recording 2 in RPCS3, byte for byte.
- **RPCS3's times** (a guide at most): 48 voices with reverb 429 to 248 us for 256 samples, reverb alone 159 to 53.
- **PS3, old and new in one program:** the same samples; reverb alone 1.20 to 0.26 ms, 8 voices with reverb 1.51 to 0.42, 48 voices 3.12 to 1.34.
- **PS3, recording 2 at real speed:** 0.46 ms for each 5.33 ms of sound (before 1.54), at most 1.01, 1 of 88,282 blocks late. Stages 42, 43 and 45: means 33.6 to 33.7 ms, no
  stretches over 40 ms, as in the run without mixing. This run read the music from disc and saved the sound too, so neither matters. Slow moments just after loading are left, also without sound.
- **Left on the console:** this version, with sound, to listen to.

## DATE: 2026-12-28 14:00:57 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: movies, a plan and a test of the PS3's decoder

- **Committed and pushed:** the cheaper mixer (`a343a295e`).
- **Looked at:** the trailer (really interlaced; the footage is the game's 640x448 inside black edges), the game's player, the PS3's `libvdec`. Plan and decisions: `docs/movies.md`.
- **New:** `ps3/tests/movie.c` and `movie.py`, the decoder alone, compared with ffmpeg.
- **RPCS3:** all 4,123 pictures, with RPCS3's replacement and with Sony's own decoder from the firmware. Sony's differs from ffmpeg by at most 4 of 255.
- **Corrected:** the game's player does not soften fields, as first said; it copies them line for line.
- **PS3:** all 4,123 pictures in 19.9 s with one SPU, 4.1 ms each without saving; the saved ones equal those of Sony's decoder in RPCS3, byte for byte. Longest wait 198 ms, not looked into.
- **Console afterwards:** the game version with sound is back in ICOBOOT, not started.
- **Left:** the player around the decoder, see `docs/movies.md`; the decoder beside the game's SPU threads.

## DATE: 2026-12-28 14:48:26 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: the movie player

- **Committed and pushed:** the plan and the decoder test (`b18092586`).
- **New:** the title's trailer plays in the game, with sound. The game's own player does the work; `ps3/src/movie.c` puts Sony's movie library on the PS3's decoder, `screen.c` and `movie.fp`
  draw the half pictures, `disc.c` reads ahead, `mixer.c` has the driver's movie commands, `kernel.c` a second handler for the screen's start. See `docs/movies.md`.
- **Found with Sony's decoder in RPCS3:** we wrote the next picture's first bytes into a buffer the decoder was still reading; pictures were lost, or none came at all. RPCS3's own decoder
  did not show it. Fixed.
- **Found because the title took 5.6 s to come back:** half pictures piled up before the TV, almost 5 s of them by the end. Now one is dropped when two are waiting. The title takes 1 s again.
- **Tested in RPCS3:** the whole trailer with exact sound and no gap, right pictures, skipping with start. Recording 2 without drawing: states, sounds started and driver commands as
  before (30,640 lines; only addresses of sound data moved).
- **PS2 build:** still matches (PAL).
- **From the title:** after the real-time scene and the wait in the menu the trailer starts by itself, with sound.
- **Not done:** nothing of this ran on the PS3 yet.

## DATE: 2026-12-28 15:25:43 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: the movie's look, bwdif and bicubic

- **Decided (user):** bicubic; 480 only deinterlaced, 720p and 1080p deinterlaced and scaled up to fill the screen; a well-known deinterlacer is fine.
- **Compared:** five deinterlacers on the trailer; bwdif came closest (docs/movies.md). Sony's libvpost only has simple ones.
- **New:** `movie.fp` is bwdif written anew, with each half picture's own colour lines; `cubic.fp` scales. The film is now 960x720 in 720p (before 896x672).
  The player hands over the picture after the shown one as well (`mv_disp.c`), so nothing is later than before.
- **Tested in RPCS3:** 720p and 480, 720p also with Sony's decoder; matches ffmpeg's bwdif (mean 0.5 of 255). Sound exact. Skipping with start leaves no remains on the title.
- **Watch out:** RPCS3 here draws on the processor and drops 22% of the half pictures with the new programs (47% with Sony's decoder), 3.6% before. Whether the PS3 keeps up is not measured;
  worked out, about 7 of 16.7 ms.
- **PS2 build:** still matches (PAL).
- **Left:** a run on the PS3.

## DATE: 2026-12-28 15:46:06 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: the trailer on the PS3

- **Committed and pushed:** bwdif and bicubic (`f3e79d0de`).
- **New in the test:** `MOVIE=` also logs how long the RSX draws at each half picture.
- **PS3, one run:** the whole trailer with sound. RSX 6.04 ms each, at most 6.71, of 16.7; half pictures dropped only where the test saved pictures (20 of 8,100). Details: `docs/movies.md`.
- **Console afterwards:** the version with sound and its pad script are back (compared), not started.
- **Low priority (user):** 480 with the PS3 set to widescreen, where the TV stretches everything.
- **RPCS3:** its welcome window is switched off in its settings (user agreed).
- **Left:** a look at the trailer on a TV.

## DATE: 2026-12-28 15:54:55 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: one version for listening and watching

- **Built:** the current game with log and sound recording, played with the controller (`TIMED=1 SECONDS_MAX=7200 ps3/tests/console.sh`, no pad script).
- **RPCS3:** from the title's real-time scene the trailer started by itself and played for 90 s, until the run was ended.
- **Console:** installed in ICOBOOT in place of the version with sound only; not started. The pad script is now `/dev_hdd0/ico/pad.off.txt`; rename it back for runs by script.
- **Left:** the user's judgement of sound and trailer.

## DATE: 2026-12-28 17:41:00 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: black screen after the trailer, fixed

- **User, on the PS3:** the whole trailer played, then a black screen; the PS button did nothing. The console was restarted over the network.
- **Found by reading the stuck game's memory** through webMAN (`getmem.ps3mapi`, read-only): the main thread stood in `prim_SetFan2D`, the sun's data all 0. See `docs/movies.md`.
- **Fixed:** `main.c` switches the sun off before a movie. PS2 build still matches (PAL).
- **RPCS3:** neither the crash nor the fix was seen there: that run never reached the trailer, and the user then preferred the console.
- **PS3 with the fix:** trailer by itself after the title's scene, start pressed, the title came back (user, and the log). Watching to the end with the fix not repeated; the same code runs after it.
- **Frame rate:** the title's scene holds 29.97 FPS but for a few late frames.
- **Console:** the fixed version is in ICOBOOT, running.
- **Left:** the user's judgement of the game's sound.

## DATE: 2026-12-28 17:59:00 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: freeze when grabbing a chain; slow cutscenes; plan for a cutscene mode

- **Freeze (user, second room, PS3):** Ico jumped onto a chain, the picture froze, the torch still sounded.
- **Cause, from the stuck game's memory:** all links of the chain and Ico's place were `ffffffff`. `ChainPendulumSwing` (`chain.c`) leaves `v[3]` unset and multiplies the vector with a
  matrix. On the PS2 any leftover times 0 is 0. On the PS3 `ffffffff` is "not a number", and so is everything it touches; a table was then read far outside its end.
- **Fixed in `ps3/include/vu0.h`** for all vector code: infinite and "not a number" inputs count as the largest float. Known difference: the VU's largest number is twice that.
  On the PC: the fault repeated and gone, 3 million ordinary vectors with the same results as before. Not run on the PS3 yet. Numbers outside this vector code are not covered.
- **Slow cutscenes (user, log):** stage 43 ran at 15 FPS from 281 to 329 s, stage 45 at 10 to 21 in places, at 512x448. The scene then runs at half speed and the sound ends early.
  PPU or RSX is not known yet. The medians noted so far hide this.
- **Careful with webMAN:** about 60 memory reads a second made it stop answering for some minutes; the game went on. Since then 7 a second at most, without trouble.
- **Cutscene mode (user's wish):** all cutscenes after another, to measure without playing. Found so far: a cutscene sets layout 55; each is started by a function `...Chk` of its
  stage (`ico2/script/src`), by story flags (`gflagOn`) or by where Ico stands; the large ones are numbered `Conte01` to `Conte14` in the story's order. Left: how to start each.

## DATE: 2026-12-28 20:39:35 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3
### Walkthrough: all cutscenes play by themselves on the PS3; what slows them down
- **Movie mode** (`ps3/tests/scenes.c`, `scenes.py`, `docs/cutscenes.md`): goes to each room as the debug menu does, sets the flags a scene wants and answers its script that what it waits for is so. 119 scenes in the story's order, from the opening through the staff roll. Ran to its end on the PS3; 2 scenes did not begin there.
- **Result:** 23.9 FPS on average, 25% of the frames late, nearly always because of the PPU (median 38.5 ms), not the RSX (22.8 ms). Turning the list into RSX commands takes 16.5 ms of that.
- **Crash in the ending, fixed:** while a room loads, `_Clip` (`fieldCollision.c`) goes through the last room's objects, one of them already without data, and reads address 0x74; the PS2 can. Under TARGET_PS3 such an object is skipped. PAL check: PASS. The PS3 run went past it.
- **Models no longer drawn after many rooms, fixed:** `gs.c` never gave the models' memory free. It now starts over between two pictures at 3/4 full. The PS3 run never reported it full.
- **The controller switches itself off after 10 idle minutes;** the game then reads no buttons, and the log, written there, stops. Not a freeze. Movie mode acts as if one is connected.
- **User:** sound cut out in the first room of the ending (scene 118, room 47): that room ran at 15 FPS for long parts; the mixer kept up.
- **RPCS3** reached its 2.6 GB cap after 3 to 20 minutes of this; the user moved the test to the PS3.
- **Left:** the user's test of the chain fix; less PPU work (first the list); scenes 13 and 17.

## DATE: 2026-12-28 20:51:10 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: the drawing list on a thread of its own

- **Committed and pushed:** the movie mode and its fixes (`40c019a79`). The normal version with them is in ICOBOOT, not started.
- **New:** `screen.c` turns the game's list into RSX commands (`gsList`, `gs.c`) on a second PPU thread while the game makes the next frame. The PS2's DMA works alongside the game in the
  same way, so the game's own rules protect the data: two of each list, cloth and changing face, memory freed two frames later, and `sceGsSyncPath`, which now really waits or answers "busy".
- **If a list takes longer than its frame:** the game tries the swap again at the next screen (`scheduler`, `main.c`), as on the PS2.
- **Known difference:** the game resets the GS after eleven screens of "busy". Here `sceGsSyncPath` waits after nine, because a new room's textures may take longer than on the PS2.
- **RPCS3, exact runs, old and new:** the game's state in 2,414 frames and 8 pictures (as drawn and as shown) are the same. In such runs the scheduler always waits for the list, so they do not show the timing.
- **The log's RSX and list times** are now from three frames before their line, not two.
- **PS3, first try, 10 minutes:** nothing measured. The controller was off from the start, so movie mode never began and the game stayed at the title, but it ran to the end without a fault
  (sound 1 block of 114,799 too late). Claude took this for a crash at first: its check for the running game looked for the wrong name.
- **Movie mode:** now also starts with the controller off, and does not vibrate (user's wish).
- **PS3, second try, 10 minutes, scenes 1 to 9,** the same 15,858 frames as in the last run: 28.8 FPS instead of 23.2, 3.3% of the frames late instead of 28.4%. The room at 16.6 FPS (43) now has 29.8.
  Median: the game's part 20.4 ms (before 27.1 with the list), the list 12.3 (before 9.7: the two threads share a core). Sound: 0.52 ms for each 5.33, 1 block of 116,336 too late.
- **Still slow:** room 4 (scene 5: 14.9 FPS, scene 4: 23.3). Of 527 late frames 482 had over 33.4 ms in the game's part, 183 on the RSX, 6 in the list.
- **Console:** the normal version with all of this is in ICOBOOT, not started.
- **Left:** the user's test of it (chain in the second room); the game's own part, first room 4; the whole movie mode again.

## DATE: 2026-12-28 21:34:49 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: the user's test on the PS3

- **Committed and pushed:** the drawing list's thread (`ede1d2155`).
- **The chain in the second room works** (user). The fix for "not a number" values is thus confirmed on the PS3.
- **Log of that session** (rooms 3, 5 and 4, about 3.5 minutes): 28.7 to 29.9 FPS in play; no errors.
- **Wish for later, in `PLAN.md`:** no vibration choice in the game's menus; it follows the PS3's setting.

## DATE: 2026-12-28 22:25:16 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: the whole movie mode with the list's thread; a freeze at a room change

- **PS3:** scenes 1 to 107 of 119, then stuck. In the 114 parts both runs have (47,570 frames): 29.4 FPS instead of 23.7, 2.0% late instead of 26.3%. 104 parts reach 29 FPS (before 53);
  only scenes 4 and 5 in room 4 stay under 25. Scenes 13, 16 and 17 (room 8) did not begin. Not measured again: 108 to 119, among them the staff roll and the queen's rooms.
- **The freeze (scene 108, room 35 to 34):** "RSX stuck", and before it warnings that a list was read wrongly; two such warnings also at earlier room changes.
- **Cause:** at a room change the game waits for the list on its way and frees the old room's memory, and then still sends one list made for the old room. On the PS2 the disc is too slow to bring
  anything new in time. Before today the port finished each list before anything else went on. With the thread, the new room is loaded over what the list still reads.
- **Fix (`screen.c`):** while a room changes (`systemStatus[6]`) `sceDmaSend` waits for the list, as before.
- **New test:** `LATE=1` for `ps3/tests/console.sh` reads each list only when the game waits for it, the same in each run; pictures and state must not change.
- **Console:** restarted over the network, HEN off. The movie mode without the fix is still in ICOBOOT.
- **The fix checked in RPCS3, exact runs:** three room changes (stages 1, 4, 6, 7), pictures of the 12 frames around each, 1,630 frames of state. With `LATE=1` and the fix all are the same as before.
  With `LATE=1` and without the fix 8 pictures after the change from room 4 to 6 are wrong, with the same warning ("fog") as on the PS3 there. The freeze itself was not repeated on the PC.
- **Left:** the normal version with the fix on the PS3 (built, not installed); movie mode again from scene 107; room 4.

## DATE: 2026-12-29 07:50:03 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: movie mode to its end with the fix

- **Committed and pushed:** the fix for room changes and `LATE=1` (`324c2143f`).
- **PS3, scenes 107 to 119 with the fix:** to the end of the staff roll, no warning, sound 1 block of 174,477 too late. The room change that froze (35 to 34) passed.
- **Together with last night's run:** 29.3 FPS instead of 23.8, 2.2% late instead of 25.8% (`docs/cutscenes.md`). The last part of the staff roll: 29.6 instead of 15.5.
- **Room 47 of the ending,** where the user heard the sound cut out: 25.5 FPS instead of 20.8, 21% late. Not settled yet.
- **Console:** the normal version with the fix is in ICOBOOT, not started.
- **Left:** the game's own part in room 4 (scenes 4, 5) and room 47; scenes 13, 16, 17.
- **The PC's memory:** on 2026-12-28 19:01 the desktop session was killed during an RPCS3 run. `/tmp` is a RAM disk and was full of session files, swap too. RPCS3 runs now need 4.6 GB free, end below 1.5 GB,
  and are the first to be killed; this session's files moved to `/var/tmp`.

## DATE: 2026-12-29 08:34:00 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: movie mode on the PS2 game, in PCSX2

- **`tools/ps2_record/scenes.py`** lets the original PAL program play the same cutscenes by itself: `ps3/tests/scenes.c`, compiled with the game's own compiler, lies in free memory below the game, and
  the calls it answers are redirected there, only those from other source files (as the linker does for the PS3). The program is otherwise untouched, so nothing had to be rebuilt.
- **Each game frame:** its number, screens passed (so the frame rate), room, layout, the boy's place, and the EE's time for the game's work. PCSX2 does not count waiting for memory: the PS2 needs more.
- **`--shot`** saves the PS2's memory at given frames; **`lists.py`** reads the drawing list of that frame out of it: every register written to the GS, textures with a sum, vector programs started.
- **PCSX2 2.8.2 quits in the second room with drawing switched off** (Renderer 11, three times at the same place), so it draws in software. No keystrokes, no window, 2 GB cap, not under 4 GB free.
- **It asked for 60 Hz too:** the PS2 game asks 50 or 60 Hz at the start; both answers now mean 60. Then the opening's first room lasts 1,288 game frames, as on the PS3.
- **A hang in room 43, solved:** a finished bolt's animation reads the key behind its last one (`bga_GetMotionLightning`, frame held at the last key) and multiplies it by 0. On the PS2 a huge number
  times 0 is 0; PCSX2's normal settings give garbage, and the bolt is drawn without end. `scenes.py` turns on PCSX2's accurate numbers. **Risk on the PS3:** the same read gives a harmless tiny number
  there only because the two halves of that word are the other way round; other data behind a key could give "not a number".
- **All 119 scenes in one run, to the end** (`recordings/ps2c`, 105,000 frames). Its event lines were garbled by a fault in `scenes.py`, fixed since, and no switch scene began: the message was sent once,
  before the room's script listened. `ps3/tests/scenes.c` now repeats it each 300 frames. With that scenes 13, 16 and 17 begin on the PS2 and on the PS3, played to the end on the console: the test's fault, not the port's.
- **The PS3's drawing lists:** `SHOT` in `ps3/tests/console.sh` now saves them as well, with SCENES at a scene, room and frame since then (loading takes a little longer or shorter each time).
  `lists.py STATE.p2s LIST.raw` compares. Without loading, the boy is at the same place frame for frame in both.
- **Result, 6 moments in 4 rooms, lists from the console:** 5,651 to 24,466 commands each, the same ones in the same order in all six. The PS3's frame before the one that `--shot` names fits.
  - Room 41, three moments: of the values only 69, 0 and 3,434 differ, nearly all of them in the depth's last digit; all textures are the same (one lies in the PS3's byte order). Of 510,000 to 770,000
    numbers for the vector unit 118 to 192 differ by more than 1/10000.
  - Rooms 42, 43, 45: 1,500 to 5,400 places differ, by at most 1/16 of a pixel, the GS's smallest step, and a little in depth. (Room 42's first comparison was two frames off; the right one is from RPCS3.
    Find the frame by Ico's place in both logs, as loading differs.) Some matrices of single objects and one or two 64-byte colour tables differ more, probably from random numbers. **Open.**
  - The PS2 chooses the routine for models across the view's edge (36, not 32) for a few models more (6 to 74 a frame; `gsb_ClipBox`). No difference in the picture: gs.c treats both the same. Cause **open**.
- **Left:** the open points above.
- **The clean run** (`recordings/ps2full`): all 119 scenes, none left out, 30.0 FPS in every part. Table and what is open in `docs/cutscenes.md`. `scenes.py` did not notice the end by itself and stopped
  30 s later; fixed, not run again.
- **Scenes 5 and 38** had other lengths than on the PS2 only through how the test began them (`docs/cutscenes.md`). `ps3/tests/scenes.c` now sends a switch's message 300 frames after the room is there, not 60.
  Scene 5 then takes 334 frames in RPCS3 against 342; not run on the console yet. The PS3's speeds for the switch scenes are from before this change.

## DATE: 2026-12-29 10:50:00 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: what takes the game's time in room 4

- **`PROFILE=1` in `ps3/tests/console.sh`** counts which of the game's functions runs, 5,000 times a second, a file for each scene; `ps3/tests/profile.py` names them. Only the game's thread counts.
  Small functions called often look slower than they are, as each call is reported.
- **A fault it showed:** `sound3DParamSet` calls a sound's own function without its argument; the PS2 happens to have it in the right register. On the PS3 that was luck. Now it is passed (`TARGET_PS3`), PAL check passes.
- **Room 4 on the PS3 (scenes 4 and 5):** waiting 47 to 49%, `vu0VolumeEdge` 23 to 25%, that is near half of the game's work; the next one is `clipVolumeEdge` (3.5%), then all are below 2%.
  It projects one edge of a shadow volume. It treated tiny numbers as 0 at each single step without asking whether there are any, which made GCC keep its numbers in memory (stored, then loaded at once),
  and it copied the last three edges on each call.
- **Now** it calculates plainly and gives the edge to the exact slow version when an input or result is tiny; the place where the three edges begin moves instead of the edges.
- **Same results:** 96 million random edges on the PC, rounding toward zero, with the clipping, faces and vertices after them: no bit differs from the old code. In RPCS3 scene 5 never takes the slow version. Its
  drawing lists differ from the old code's in as many shadow strips (150 to 180 of 756 to 908) as two runs of the old code differ from each other, so one thing in the room moves differently each time.
- **On the PS3** (from scene 4, 260 s, sound 1 block of 50,310 too late), before and after, the game's own work as the median:

  | Scene | Room | FPS before | after | late before | after | game's work before | after |
  |---|---|---|---|---|---|---|---|
  | 4 | 4 | 23.0 | 29.2 | 30% | 5% | 28.7 ms | 19.9 ms |
  | 5 | 4 | 14.9 | 28.3 | 100% | 11% | 37.8 ms | 26.1 ms |
  | 6 | 4 | 29.9 | 29.9 | 0% | 0% | 27.9 ms | 18.9 ms |
  | 7 | 4 | 29.8 | 30.0 | 1% | 0% | 26.0 ms | 16.9 ms |
  | 8 | 4 | 29.6 | 29.6 | 2% | 1% | 31.4 ms | 22.6 ms |

  Scene 5 begins differently than in the run before (its message is sent later, Ico stands elsewhere; 335 frames, not 217), so its two rows are not quite the same scene; scenes 6 to 8 are.
- **Left in scene 5:** the RSX needs 32 ms in the middle, 36 at the 95% mark, and a frame has 33.3. The other rooms: below.
- **Movie mode, all 119 scenes on the PS3** (54 minutes, to the end): 29.6 FPS instead of 29.3, 1.3% late instead of 2.2%, the game's part 15.5 ms instead of 20.2 (medians). Table and what is left in `docs/cutscenes.md`.
- **Left:** room 47 (the game's part, in stretches; profile it), rooms 19 and 31 (the RSX).
- **Room 47, the slow stretch (300 frames of the room's first visit):** lightning. `DrawLightning2` and what it calls appear only there. It makes about 40 small calls to the math library for each step of a bolt, each
  loading what the one before stored.
- **A fault in the profiler, fixed:** it dropped all looks at addresses from 0x300000 on, where all functions' entries lie, so the time from each call until something it calls returns was missing (half of the looks in this stretch). The
  shares above for room 4 are therefore not exact; that room's times before and after are measured by themselves and stand. `PROFILE=ROOM` now counts one room, a file for each 300 frames.
- **The profile of room 47 again with the fix:** in the slow stretch the game waits only 25%; a bit over half of the rest is lightning, spread over the math library's calls (`sceVu0ScaleVectorXYZ` 9%, `sceVu0Normalize` 6%, ...),
  `DrawLightning2` itself (10%) and `set_vertex` (3%).
- **Lightning, first try: slower.** Five functions in `ps3/src/vu0game.c` (`vu0Lightning...`) each do one chain of those calls with all numbers in registers. On the PS3 the game's part in the slow stretch rose from 34 to 39 ms
  to 40 to 44. Each number was checked by itself for being tiny, and GCC turned the comparisons into numbers (`mfocrf`, 40 times in one function), which is very slow on the Cell.
- **Second try:** the smallest number on the way is kept (`fsel`) and compared once at the end; the matrices are checked once a bolt. When a number is tiny nothing is stored and the original calls do that part. The
  division by w stays in the game's file, as it rounds to nearest. `clip()`, which the whole game uses, had the same six comparisons; a point inside now takes the short way.
- **Side by side on the PS3,** a small program with 300 random bolts, best of 8, cycles for each two vertices sent: 19,692 before, 22,516 the first try, 11,698 the second; the packets are the same.
- **Checked on the PC,** rounding toward zero: `DrawLightning2` of before and after with the real math code, 400,000 random bolts: every packet and the random number after it are the same. Five faults put in on purpose
  (in the first version) all showed, down to one last digit. PAL check passes.
- **Room 47 on the PS3 with it** (the ending's first visit, 1,449 frames): 29.4 FPS instead of 26.1, 44 late frames instead of 214. In the lightning the game's part takes 27 ms instead of 39, then 25 instead of 34.
  The late frames left there have the RSX at about 31 ms or come from loading.
- **Left:** rooms 19 and 31 (the RSX); the whole movie mode with this.

## DATE: 2026-12-29 18:47:12 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: the mist in room 19

- **`WORK` with SCENES** now times each draw of 24 frames in a row, named as for `SHOT` (`ps3/tests/console.c`).
- **Cause:** scene 52 looks down through the gorge's mist, 17 groups of about 50 faint sprites. The RSX waited about 1.9 ms for each group, whatever its size on the screen: for the SPU, which looks for the parts of each
  sprite that can add something, one part of the texture at a time.
- **Now** (`ps3/spu/strips.c`, `strips.h`) a row of the texture is 64 bits, kept for each strength while the texture stays the same, so a search is a shift and a count of zeros. Sprites that can add nothing at all are left out.
- **On the PC,** 1.2 million random sprites for each picture size, old search against new: the same strips, except slivers up to 4 pixels wide on sprites that add nothing.
- **On the PS3,** scene 52 before and after: late frames 60 and 16; the RSX in the slow stretch (frames 140 to 199) 46 to 52 ms and 32 to 34 (medians); the mist's sprites in one such frame 25.2 and 7.1 ms.
- **The whole SPU program, old against new, on the PC** (stand-ins for its memory transfers): the same commands, byte for byte, for 39 groups of real dust saved on the PS3 and 3,000 made-up faint ones, at 512x448 and
  960x720, but for what is left out on purpose: sprites beside the picture and sprites that add nothing. All 11.2 (33.7) million pixels the real dust needs are drawn once.
- **Pictures from the PS3 could not show that:** scene 52 moves a little differently in each run (the same 19,446 commands, 1,410 other places).
- **Session 2's replay no longer repeats the runs of 2026-12-27:** one console run (user's OK), stopped by the script after 300 s at frame 13,655 of 13,731, all four pictures saved, no freeze. Ico stands elsewhere from
  frame 10302 at the latest (the first one the old log has) and room 40 comes some frames later. Sound, movies and the list's thread came in between; which of them is not looked into. **Open:** whether two runs of
  today's version still repeat. Until then its old pictures are no reference. The script needs more than 300 s now.
- **Left in the slow stretch:** blended models 6 to 9 ms, solid ones 5 to 6, the mist 7, small targets 4.
- **Left:** room 31 (scene 99, the RSX; not measured with this), the whole movie mode with the lightning and this.

## DATE: 2026-12-29 19:35:42 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: all cutscenes without a limit on the frame rate

- **`SCENES` without `TIMED`** now changes the TV's picture at once instead of at its next refresh (it tears), else nothing would go above 60, and does not count waiting for the list as the game's work
  (`ps3/tests/console.c`). `EVERY=N` in `tools/ps3run.sh`: how often the log is fetched, as a large one costs the console time.
- **One console run** (user's OK), all 119 scenes in 33 minutes with loading, no freeze: 48.7 FPS on average, 98.8% of the frames within 33.4 ms, 26% within 16.7. Table in `docs/cutscenes.md`.
- **The normal version on the PS3** now has the faster shadows, lightning and mist.
- **Left:** rooms 4, 10 and 31 have the least to spare; the RSX is the larger part in most slow frames.

## DATE: 2026-12-29 19:47:46 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: room 31, looking up textures

- **`WORK`** in `ps3/tests/console.sh` now also logs the PPU's time to make each kind of draw's commands (`PPU` lines, `ps3/src/effects.h`).
- **Cause of the slow stretch** (scene 99): not the RSX. It draws 860 models a frame, and for each one `texture()` (`ps3/src/gs.c`) searched the table of textures. Since the dust each entry held a map of 4 KB, so each step read
  slow memory. The table is never emptied: 487 textures when the scene is started by itself, more after many rooms. So the list took 30 ms by itself and 40 in the run of all scenes: **the longer the game ran, the slower.**
- **Now** the maps lie outside the table, and a texture is taken again without a search while nothing was sent or drawn over in between (554 of the 860 models have the same one as the model before).
- **On the PS3,** with and without the short way in turns: 1.5 and 7 to 8 ms for the lookups of a frame; the list 18 to 25 ms instead of 30, both started at this scene.
- **Next in this stretch:** 8 to 10 ms for about 14,000 small pieces of the list between the models.
- **All 119 scenes without a limit again** (user's OK), 30 minutes, no freeze: 52.6 FPS instead of 48.7, frames over 33.4 ms 385 instead of 849. Every 16th list searched anyway: 430,474 lookups, none gave another texture.
  The table was full (1,024) at the end, so taking the place of the oldest texture was tried too. Table in `docs/cutscenes.md`.
- **Left:** rooms 4 and 10 have the least to spare.

## DATE: 2026-12-29 20:40:01 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: room 4 again, the shadow volumes' corners

- **Three parts are near the limit in its slow stretches** (uncapped, scene 4 at its slowest; scene 5): the RSX 33; 27 to 30 ms, the game 25; 27, the list 20; 21 to 23.
- **Two console runs** (user's OK), 24 timed frames in each scene and a profile of both:
  - RSX: blended models 15 to 16 ms, near half. The game draws 72 to 128 of its 150 to 334 models with blending on, many of them solid-looking walls.
  - List: 14 to 15 ms for the shadow volumes' corners, 9,000 to 10,600 a frame, that is over 4,000 cycles each.
  - Game (corrected profile, waiting left out): `clipVolumeEdge` 10 to 12%, `shadow_RenderVolume` and `...Multi` 10 to 11% together, then many small ones.
- **Cause in the list:** each triangle became four corners of 32 bytes, written 8 bytes at a time to the RSX's own memory, about 1.1 MB a frame, though counting only needs places.
- **Now** (`ps3/src/gs.c`, `strip()`) triangles of three corners of 12 bytes in main memory, which the RSX reads itself, and a whole strip is read at once. In `add()` and `kick()` the counting is gone.
- **On the PC,** old and new code with the same lists, rounding toward zero: every triangle's corners, side and the bounds are the same, for the two frames' 15,696 triangles and 2.7 million made-up ones, at both sizes. Three
  faults put in on purpose all showed.
- **Known difference:** points, lines and rectangles as part of a shadow volume are now left out with a "not yet" in the log; none was seen, and the game's volumes are strips.
- **On the PS3** (user's OK), the same scenes before and after, medians in ms:

  | | list, 24 timed frames | shadow corners | RSX, timed frames | blended models |
  |---|---|---|---|---|
  | Scene 4 | 21.5, 10.9 | 15.2, 3.6 | 35.3, 24.4 | 16.3, 4.6 |
  | Scene 5 | 24.3, 14.6 | 13.6, 2.9 | 32.1, 21.3 | 15.0, 4.1 |

  Late frames at 30 FPS: scene 4 23 and 18, scene 5 14 and 6; in scene 4's slowest 80 frames 16 and 4. The game's part 1 to 2 ms less.
- **So the blended models were not slow, as written above from the first run:** the RSX waited at that place for the shadow corners.
- **Pictures** of both frames: 18,743 and 297 pixels differ, on the curtains, Ico's cloth and hair and a few bright spots, which hang a little differently in each run (the lists show it too); walls and their shadows are the same.
- **All 119 scenes without a limit once more** (user's OK), 28 minutes, no freeze: 57.9 FPS instead of 52.6; 47% of the frames within 16.7 ms instead of 35%. No volume that is not of triangles. Table in `docs/cutscenes.md`.
- **Left:** the game's own part is now the slow one nearly everywhere; most of the 321 frames over 33.4 ms are its single long frames, not looked into.

## DATE: 2026-12-29 22:22:28 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: half of the late frames were the hard disk; the 16:9 plan

- **The single long frames** often came 62 or 78 frames apart. The game reads its music in pieces of 112 and 128 KB, one about every 2.5 seconds, and `sceCdReadIOPm` did that at once on the game's thread. On the
  PS2 the drive reads by itself while the game goes on.
- **Now** (`ps3/src/disc.c`) the system reads small pieces in the background too, as the large ones already were. Only runs that must repeat exactly (`kernelTimed` is not 1) still wait for the small ones.
- **Two console runs** (user's OK), cutscenes 36 to 57 at 30 FPS, 7,426 and 7,438 frames, the same but for the reads:

  | | before | now |
  |---|---|---|
  | Frames over 40 ms, 60 ms, 100 ms | 62, 22, 9 | 31, 11, 1 |
  | of the first, next to a read of over 5 ms | 35 | 0 |
  | Longest a read held up the game | 191 ms | 2 ms |

- **Left:** 19 of the 31 are in cutscene 50, before 21: another cause.
- **1280x720, 16:9 (user):** the plan is `docs/720p.md`. Its step 1 is begun: `BIG=1` now draws 1280x720 (before 960x720); full-picture layers begin at the first column and line; a layer that reads a drawn picture
  without making it smaller reads its real pixels (`layer()` in `gs.c`); the SPUs take lines of 1280 pixels.
- **First replay at that size** (user's OK) ended after 60 s at frame 1318, as its time limit was too short (my mistake), so there are no pictures yet. RSX median: 33 ms at the title's menu, 56 to 65 in its scene.

## DATE: 2026-12-29 22:38:14 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: audit of the effects for 1280x720

- **Asked (user):** which effects were cheap on the PS2 but are expensive on newer chips, and which of the newer chip's functions do the same; the SPUs where there is none. Written: `docs/effects-hd.md`.
- **From** the game's source, our drawing code, times already measured, the RSX functions in PSL1GHT, the 57 different room settings on the disc, and a simulation of the rounding. Nothing built or run.
- **Result:** most of the cost is copying the PS2's rounding. Large layers go to the RSX's own smoothing and blending, the glow (20 passes, too bright if rounded to nearest) to the SPUs. All rooms use motion blur, fog and shadows,
  25 the glow, 27 the softening, none the depth blur.
- **Left:** everything in its list, motion blur first. The gains are guesses until measured.

## DATE: 2026-12-30 07:22:09 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: motion blur by the RSX itself, at larger sizes

- **At 1280x720** motion blur no longer goes to the SPUs: `paste.fp` reads the last shown picture once, smoothed by the RSX, which blends it by a constant (`trails()` in `gs.c`). At 512x448 nothing changes.
- **RPCS3**, session 2's input to frame 1210, old and new way: the same game state in all 1,274 frames logged by both; the picture 0.42 of 255 brighter on average, at most 3 different.
- **First try was wrong:** nearly white, as the short program did not multiply by the blend factor, which the others do themselves. Now the RSX's blend does it.
- **Console** (user's OK), session 2 at 1280x720, old and new way: the same game state in all 13,724 frames. RSX, 4,119 timed frames, median: 32.6 and 31.3 ms; over 33.3 ms 41% and 38%. 1.4 ms less where motion blur was
  the SPUs' only layer, 0.8 where softening still goes there (3.6 ms of the SPUs left in those frames). The title's scene: 46.2 and 44.8 ms.
- **Only on the console** the pictures differ by up to 31 of 255, along level edges, more towards the bottom: the last picture is read up to about a third of a line too low. Probably 1/height, a number for each pixel, is less exact
  there. Now the texture is read by texels (`GCM_TEXTURE_FORMAT_UNRM`), without that number.
- **Checked on the console** (user's OK, one minute of session 2): at most 2 of 255 different now (0.5 on average, brighter), no pattern along edges, the same speed (1.4 ms less in the title's scene).
- **Left:** softening the same way. The other pixel programs also multiply by 1/height; they aim at the middle of a texel, so a third of one does no harm at 720 lines, but it could at 1080.

## DATE: 2026-12-30 08:39:58 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: 1280x720 no longer averages lines

- **Found:** `screenShrink()` makes one line of two, as the PS2 does to show 448 lines as 224. At 1280x720 it still mixed each line with one next to it, though nothing gets smaller. All of the shown picture was softer, and the
  motion blur, which reads it, too.
- **Decided (user):** no such averaging at 480p, 720p and 1080p: on the PS2 it served 240 lines without flicker, with smoother edges as a gain. Instead a choice of modern anti-aliasing later, and none at all as one of the choices.
- **Now** at larger sizes `tint.fp` reads each pixel once and applies the room's tint. RPCS3, frame 1210: each shown pixel is one drawn pixel times the tint. 512x448 is as before.
- **Left:** its time on the console (2.4 ms before). 512x448 still shows 224 lines; showing all 448 on 480p TVs is not built.

## DATE: 2026-12-30 09:00:34 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: softening by the RSX itself, at larger sizes

- **At 1280x720** the copies that `gsb_antiAlias` lays over the picture go through `paste.fp` too (`pastes()` in `gs.c`), not the SPUs. A layer of more than full strength (staff1.ssb, 180 of 128) stays exact, in `exact.fp`.
- **The half-size copy** read single pixels of the larger picture before. Now four smoothed reads (`halve.fp`), as far apart, for the screen's size, as on the PS2, so the same at every size.
- **Rounding:** `paste.fp` takes a little off, as the PS2 rounds down. The first two tries (0.5 and 0.47 of a step after the blend) made flat dark parts 1 to 2 of 255 darker, as the colour is rounded before the blend; now whole steps.
- **RPCS3**, old and new way, room 45 (frames 7450 and 10010): 0.1 of 255 different on average in brightness, at most 10, at the edges of bright small things, where the better copy differs. The same game state.
  Room 42 (4810) only with the first try: at most 6. Frame 6250 was black, no use.
- **Decided (user):** the game's softening gets a switch of its own later, on by default.
- **Left:** its time on the console, with that of the picture without averaged lines. One large sprite a frame still goes to the SPUs in rooms with glow, probably the glow's.

## DATE: 2026-12-30 09:31:08 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: 1280x720, softening on the console, and its brightness

- **Console** (user's OK), session 2 at 1280x720: the same game state in all 13,724 frames. RSX with the last step, 3,866 frames, median: 35.0 ms this morning, 33.8 with motion blur by the RSX, 32.3 now; over 33.3 ms 55, 53, 44%.
  The last step without averaging takes 0.86 ms instead of 2.36. **Softening by the RSX is no faster:** 0.3 ms more of the RSX, 2 ms less of the SPUs, against what the audit guessed.
- **RPCS3 rounds as the console does:** the same frame differs by 0.04 of 255 on average.
- **Too bright:** against the exact 512x448 picture (both made small, frame 11050, as on the TV) 3.3 of 255; this morning's version 0.4 too dark. The PS2 rounds down at many small steps that the RSX does in one.
  Now `gs.c` adds up what each layer does not lose (`owed`) and `tint.fp` takes it off once. Left: 0.1 too dark in that hall, 0.6 in room 42. The amounts are averages, worked out from the PS2's steps, not exact.
- **512x448:** pictures of frames 11046 and 11050 are identical to those before all of today's changes.
- **Left:** in the title's scene (frame 1210) 1280x720 is 3.3 too dark, in the mist at the lower right. It was so this morning too (3.5), so it is not from this. Not looked into.

## DATE: 2026-12-30 09:40:18 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: the title's mist at 1280x720

- **Cause of the dark mist:** all models took textures 0.8 of a size finer at 1280x720. Finer leaves and mist have more gaps, so less light covers what is behind them.
- **Now** only models drawn without blending take finer ones, by log2 of the picture's height over 448 (0.68 at 720), not a fixed number. See-through ones take the size the PS2 would.
- **RPCS3**, against the exact 512x448 picture: the title's scene (frame 1210) 0.3 of 255 too bright as drawn, 0.9 as on the TV; before 3.2 and 3.1 too dark. The dark hall (11050) is as before, 0.1.
- **Console** (user's OK), one minute of session 2: the same game state in 2,703 frames; no faster, 46.6 ms against 46.5 (median of 743 frames with the last step, 75% over 33.3). The console's frame 1210 is another moment
  of the scene than RPCS3's, so its picture does not show whether the mist is right there; leaves differ from before, as they should.
- **Where the title's scene goes** (console, user's OK; 1280x720, 717 frames, `EFFECTS=2`, mean ms of the RSX; in brackets the 542 frames over 33.3 ms): see-through models 16.5 (20.6), the glow's 2 large layers 7.4 (7.5),
  the glow's small passes 4.3 (4.2), solid models 3.7 (3.7), one-colour layers 3.3 (3.0), Ico's shadow 2.7 (3.3), fog 2.3 (2.4), see-through characters and cloth 2.1 (2.8), flat fills 1.6 (1.8), motion blur 1.6 (1.6), counting shadows 0.6 (0.8).
  The audit had guessed 7.6 for the glow's large layers.
- **Left:** the glow's 2 large layers by the RSX's own smoothing, then a short program for see-through models.

## DATE: 2026-12-30 11:42:00 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: the glow

- **What it is:** the glow (`staticBlur.c`, "Post Effect" 1 in 27 of the disc's 61 room settings; the others 0 or 8) shows only the sun, an object `SEFFECT` of some rooms, and only while the camera faces it. No setting fills it with
  light. Without the sun its 20 passes add black. Now left out then (`TARGET_PS3`), at every size. Title (frames 1206, 1210) and room 4's cutscene, 512x448: the same bytes as before, alpha too. In the title's scene that was 11.7 ms
  of the RSX at 1280x720, in room 4 4.6 ms at 512x448.
- **First try was never used:** the source's buffer places 0x3000 and 0x3400 are other versions'; PAL sets 0x2E00 and 0x3000. Seen because the pictures were the same to the last pixel.
- **With the sun** (first cutscene of the cage, frames 393 to 433) against PCSX2, matched by the sun's place in the game's memory, as the two are not in step by frame number. Two old errors at every size, both because alpha above
  128 is kept as 128, and the glow marks open sky with 192:
  - The test for sky (less than 129) took a reference of 257, more than the RSX's 8 bits; what the console does with that is not known. Now 171, that is 129 of 192: 3 of 4 smoothed pixels must be sky, as on the PS2.
  - The warm haze takes its strength from that alpha: 1.5 times too weak. Made up for in `staticBlur.c`. Better, but not exact: compared at the same frame it is still too weak, see the next entry (the numbers first given here came from frames that did not match).
- **1280x720 with the sun:** the two large layers and the first small copy by the RSX's own smoothing: 0.45 of 255 darker than the exact program, then corrected a little (0.9 to 0.5 of a step).
- **Language menu:** the sun counts as on the screen there; no glow is seen, as on the PS2.
- **PCSX2's save states do not show the glow:** the aura clears that memory later in each frame.
- **PAL check passes.**
- **Console** (user's OK), session 2 at 1280x720: the same game state in all 13,724 frames. RSX with the last step, 3,889 frames, median (over 33.3 ms): 35.0 (55%) before today, 32.3 (43%) after softening, **28.8 (31%)** now.
  Title's scene 45.7 (80%) to 39.0 (56%), room 41 34.6 (63%) to 23.5 (1%); the rooms without glow as before. Above the limit most often now: room 42, 39.0 (84%), then the title.
- **Left:** time with the sun on the screen. **New find:** in the same cutscene two windows show bright sky behind their lattice on the PS2, and dull grey here, at 512x448 too. Solved in the next entry.

## DATE: 2026-12-30 12:27:55 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: exact PS2 frames, and the sky that was black

- **Exact PS2 frames:** `scenes.py NAME --from 4 --seconds 70 --shot 4040410,4040440` stops the emulated PS2 in exactly those frames (named as `SHOT` names the PS3's) until the state is saved; 18 s for two. Before, a state could be
  some frames off. The PS2's names are 12 higher here than the PS3's of the same moment (410 is 398), as loading differs; the neighbouring frames fit clearly worse.
- **The dull windows:** the port cleared every picture to black. The PS2 clears it to the room's own colour (`gsb_SetBGColor` in `sceneManager.c`), which is in no drawing list, so comparing lists could not show it.
  `screenClear` was there for it since the first picture, but nothing ever set it. Now `sceGsSwapDBuff` in `screen.c` takes it from the game's buffers, as the PS2's does. The same at every size, no extra cost.
- **How much it concerns:** 43 of the disc's 61 room settings are not black (most 232, 240, 248), so wherever open sky or a gap showed in them it was too dark.
- **Against the exact PS2 frames, RPCS3:** frame 398, middle value of the difference 0 at 512x448, at most 1 at 1280x720; pixels more than 16 off: 11.3 to 9.3% and 11.0 to 8.8%. Title (1206, 1210; its background is black) as before.
- **Wrong turns:** light shafts writing depth, walls left out, a near limit. Each was tested and dropped; leaving out one kind of model in each of several frames in a row showed that the sky itself was dark.
- **Known difference, not changed:** the PS2's programs for models leave out a whole triangle if one corner is nearer than 1 to the eye or off the GS's plane of 4096 by 4096 (`normal_c.vsm`, `normal_l.vsm`, `mesh.vsm`,
  `cluster.vsm`); only routine 36 cuts it, as the RSX always does. Trying the rule for solid and plain models changed no pixel in frames 398 and 428. Other rooms not looked at.
- **Left:** the sun's warm haze is still too weak at frame 428: dark parts, red, 8 too low of about 96 at 512x448, 13 at 1280x720. It is read from one point of the glow at the sun's place, so small errors count much. Solved in the next entry.
- **Console** (user's OK), the same cutscene at 1280x720: the sky in the windows is bright there too, no freeze. Its frames 398 and 428 are a few frames earlier in the scene than RPCS3's, so the haze cannot be measured from them.

## DATE: 2026-12-30 12:59:37 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: the haze as strong as on the PS2

- **How it was found:** the glow's own small pictures from both consoles at the same frame. On the PS2 the aura overwrites them; a changed copy of the hook in `scenes.c` (not kept) set the room's "Feedback Effect" to 0 for that.
- **Cause:** the haze is as strong as the alpha at the sun, after about 20 passes. Open sky's alpha is 192, kept as 128 here. The passes take the same off both by rounding down, which is more of 128 than of 192, so 1.5 times was not enough.
  Now 1.5 times plus 24, in `draw()` in `gs.c`; the change in `staticBlur.c` for it is gone. 24 is measured (183 on the PS2, 159 here), not worked out.
- **The half step** the first small copy took off at larger sizes is gone too: it was set by frames that did not match.
- **Against four exact PS2 frames** (410, 430, 440, 448; ours 398, 418, 428, 436), middle value of the difference, red: 512x448 0, 1, 0, -1 (before: 0, not measured, -8, -11); 1280x720 1, 2, -4, -2 (before 1, not measured, -13, -13).
  Each pixel more than 16 off: 9 to 12%, not looked into; the middle values say nothing about those.
- **PAL check passes**, normal version builds. RPCS3 only; the console has only shown the background so far, not this.

## DATE: 2026-12-30 13:22:00 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: walls that take no shadow

- **What was wrong:** in room 4's cutscene whole faces of the wall were at 0.6 of the PS2's brightness, at every size. `Shadow.c`'s shadow lay on them.
- **Cause:** the PS2's register FBA (4A) makes a surface keep an alpha of 128 or more, whatever its own. The game sets it by material (`Packet.c`, attribute bit 9), and `Shadow.c` lays its shadow only where the alpha is less. `gs.c`
  never read FBA. It comes with the models' own data, not among the plain registers, so the first search of the lists did not find it either.
- **How it was found:** the PS2's small shadow picture (page 0x1EA of an exact frame) marks the same faces as ours, so the counting is right. With the alpha test of `shadow_Draw` taken out of a private copy of the PS2 program, the PS2's picture
  got the same dark faces as ours; with the picture's own alpha copied in place of the count, those walls had about 250.
- **Now:** solid models: the last factor in `mesh.fp` is 1 / the least alpha that passes the alpha test, so all that pass keep 255. See-through ones: their alpha is added to the one there (`blend()`). No extra draws.
- **Not exact:** a see-through model with FBA over something whose alpha is low may stay under 128, where the PS2 has 128 or more. Not seen so far. Sprites with FBA: none seen, said in the log if one comes.
- **Against four exact PS2 frames, RPCS3**, pixels more than 16 off: 512x448 9.3, 10.4, 9.6, 9.9% to 6.0, 5.8, 5.3, 5.0% with solid models only, **3.5, 3.6, 3.2, 3.0%** with both; 1280x720 3.2, 3.4, 3.1, 2.8%. What is left: outlines and the moving light
  shafts beside the windows, not looked into.
- **Wrong turns:** smaller texture sizes, old copies of the models, blend by the texture's alpha.
- **Title** (1206, 1210) at 512x448: the same colours in every pixel. Normal version builds. No change under `ico2/`, so no PAL check needed. Not on the console yet.

## DATE: 2026-12-30 14:26:57 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: the last 3% is the wind, and a test build that was wrong

- **"Light shafts" are curtains.** The cloth beside the windows moves by random wind and by gusts counted since power-on, so it cannot be in step with the PS2. With random numbers and gusts held still on both sides (a changed copy of the
  PS2 program; ours only for the test) all 35 pieces hang within 0.012 units of the PS2's.
- **A fault in `tests/console.sh`, not in the game:** after a 1280x720 test build, a 512x448 one kept the SPU program of the larger size, which looks for the smoothing weights in the wrong place. Motion blur and softening then were not smoothed,
  and the picture sat 0.2 pixels to the right and down. **All 512x448 test pictures between 2026-12-29 21:32 and today 14:11 have it**; the normal version has its own folder and never had it, nor did 1280x720. Now that program is
  built anew each time (`make -W`). Found by fitting which pixels the PS2 and we mix, and by the RSX's own way (`EFFECTS=0`) being right.
- **512x448 against exact PS2 frames, RPCS3**, pixels more than 16 off: 2.2, 2.2, 1.5, 1.3% in the real scene (3.0 to 3.6% noted before). **With the wind held still: 0.02 and 0.11%**, shift at most 0.02 pixels. Title: SPUs and RSX give the same bytes (1206, 1210).
- **1280x720**, wind held still: 0.8 and 1.3%, mostly finer edges as far as the numbers tell; not looked at further.
- **Correction to the FBA change** (`efbfea120`): solid models of one colour (`layer.fp`) did not get the scaled alpha, so they would have kept the shadow. Now they do.
- **Short programs for models at larger sizes:** `quick.fp` (about 10 instructions for 24) and `quicklayer.fp` (7 for 17). The RSX smooths and blends; what the PS2 loses by rounding down is taken off as an average. Against the exact ones at 1280x720:
  0.00 to 0.17 of 255 on average, blocks at most 3.1 off, 0.02% of pixels more than 8 off; against the PS2 as good as before (3.2, 3.4, 3.0, 2.8% with the wind). 512x448 keeps the exact programs.
- **Solid characters too** (`quick.fp` with `body.vp`), and more scenes, against the exact programs at 1280x720, average: bridge with mist 0.04, opening at sea 0.06 to 0.19, the dream with Ico close up 0.2, no pixel there more than 8 off.
- **The dream found two faults** (1.4 too bright at first, in a picture of about 30): `quicklayer.fp` did not stop at 255 before the blend, so film grain with doubled colours went over it; and a layer that is taken from the picture (ALPHA 42, 62)
  had its correction the wrong way round. Both fixed.
- **An older fault at every size, found with it:** the PS2 rounds such a subtraction down, which takes away more; ours took away less, up to a step for each layer. Now right in `layer.fp`'s models. Against exact PS2 frames of the dream (400131 to 400133
  and 400252 of scene 2; which one is ours is not certain, and the grain and cloth move), 512x448: average difference at frame 240 from 2.1 to 0.8, middle value from 2 to 1.
  **Not done:** models with several colours or light that are taken from the picture (`mesh.fp`); none looked for.
- **Not known:** how much time they save. RPCS3 cannot tell; the console has not run the haze, FBA or these programs.
- Normal version builds. Nothing changed under `ico2/`, so no PAL check needed.

## DATE: 2026-12-30 15:15:42 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: the short programs for models on the console

- **One run** (user's OK), session 2 at 1280x720: finished, the same game state in all 13,724 frames as before the change.
- **RSX with the last step**, 3,889 frames, median in ms (frames over 33.3 ms). "Before" is this morning's build, so the background, haze and shadow fixes are in the difference too:

  | | before | now |
  |---|---|---|
  | all | 28.8 (31%) | **26.3 (19%)** |
  | title's scene | 39.0 (56%) | 29.9 (39%) |
  | room 3 | 22.7 (1%) | 21.4 (0%) |
  | room 40 | 31.0 (36%) | 28.8 (22%) |
  | room 41 | 23.5 (1%) | 20.5 (1%) |
  | room 42 | 39.0 (84%) | 32.6 (43%) |
  | room 43 | 28.1 (17%) | 26.4 (1%) |
  | room 45 | 27.0 (9%) | 24.4 (5%) |

- **Pictures**, new against before: title 0.1 of 255 on average, 0.09% of pixels more than 8 off, single ones at the edges of leaves (as in RPCS3). Frames 10342 and 13606 within 5. Room 40 (12100, 12180) 1.0 and 0.5 darker. The film
  grain, now taken off as on the PS2, made that room 0.8 darker in RPCS3, so it explains at least most of it; not taken apart on the console.
- **Left:** room 42 and the title are still the slowest. The haze was not checked here: no saved picture shows it.

## DATE: 2026-12-30 15:43:33 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: room 42, the haze under a fade, and the aura without the SPUs

- **The timed frames of room 42 fell into a fade** (5853 to 5860), so they do not show why its usual frames are slow (32 ms, 41 at first). That needs other timed frames on the console.
- **Error found at every size:** when a fade begins, the game draws a faint white haze (alpha 7) and the black fade in one go. Our exact way copies the picture once for both, so the fade did not see the haze: it was gone during every fade,
  about 14 of 255 darker at frame 6340. Now each is drawn alone (`kick()` in `gs.c`), which also saves about 3 ms in those frames (estimate).
- **The aura** ("Feedback Effect" 2) is laid over the picture in every usual frame of rooms 3, 40, 42, 43 and 45, though nothing of it was to be seen in eight moments looked at. It cannot be left out, as characters are drawn into its picture.
  At larger sizes the RSX now does it itself (`pastes()`, 5) instead of the SPUs (2.5 ms). With the aura made visible for a test: 0.1 of 255 from the exact way on average, at most 4.
- **The one-colour haze** (1.4 ms, nearly every room) no longer copies the picture first at larger sizes; the rounding is taken off in the last step. 0.1 on average, 0.5 during a fade.
- **Finer textures can be brighter (1280x720, known difference, undecided):** room 43, frame 6340: the picture 50.7 on average, 46.4 at 512x448; the floor and a rock 14 and 17% brighter, grass not. The smaller sizes of those textures are
  darker, and solid models take finer ones at larger pictures. With the PS2's choice of size: 46.9. All layers over the picture agree. Other rooms not looked at for this.
- RPCS3 only; the gains are not measured yet. 512x448 keeps the exact ways and has the fade fixed too. Normal version builds. No change under `ico2/`.

## DATE: 2026-12-30 16:52:36 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: textures as bright as on the PS2 at 1280x720

- **How many need it:** of 1,044 different textures 348 have several sizes; for 56 the brightness at some distance would change by more than 5% at 720p (41 darker, 15 brighter), for 44 by more than 10%. 13 of the 56 are fog and light patterns,
  by their names probably see-through, which already use the PS2's sizes. The ten brightest (15 to 36%) are all `st13a`'s.
- **The fix:** `convert()` sums the colours of each size; `even()` makes a table by distance, what the PS2 shows there / what we show, for each colour, at most twice; `quickeven.fp` and `quicklayereven.fp` read it. Only for solid models, above
  512x448, and textures more than about 2% off. 512x448 is unchanged.
- **Console, exact PS2 frame of room 43 (1430196, ours 1430131):** PS2 31.9 on average; before 37.4 (17% too bright), now 32.9 (3%), 512x448 32.1. No block of 64x64 pixels is more than 2 off, before 12. What is left is even over all lit parts.
- **Console, session 2, all 13,724 frames in the same state.** Together with the aura and the haze by the RSX, against the run before (not taken apart): drawing, without the last step, median in ms (over 33.3):

  | | before | now |
  |---|---|---|
  | all | 25.3 (15%) | **23.1 (14%)** |
  | title's scene | 28.9 (32%) | 28.3 (31%) |
  | room 3 | 20.6 (0%) | 18.5 (0%) |
  | room 40 | 27.9 (19%) | 26.4 (15%) |
  | room 41 | 19.6 (1%) | 18.1 (1%) |
  | room 42 | 31.7 (34%) | 29.5 (27%) |
  | room 43 | 25.5 (1%) | 22.0 (1%) |
  | room 45 | 23.4 (4%) | 21.4 (3%) |

- **Room 42's usual frames, timed (4883):** 15.8 of 38 ms are 6 see-through models, 5.9 the solid ones, the rest layers over the picture.
- **Open:** in six compared pictures all is 0.6 to 1.2 of 255 darker than in the run before, everywhere, so not from this fix; probably the aura or the haze, which were at most 0.1 off in RPCS3. Whether nearer to the PS2 is not known.
- Not tested in RPCS3 (user: the PS3 is supervised). No change under `ico2/`.

## DATE: 2026-12-30 17:25:31 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: room 42's mist at 1280x720

- **Console, each see-through model timed (frame 4884):** 111 models, 8.2 million pixels, 16.8 ms. About 40 large sheets of mist, added over each other, are most of it. (The "6 see-through models" noted before were 6 groups.)
- **Four ways in turn:** as now 16.8 ms, without texture 14.8, without the alpha test 15.3, one texture size only 16.9. In the large sheets a pixel takes 1.57 ns, 1.53 without texture: not the pixel program, probably the picture's memory.
- **No sheet can be left out:** worked out with the PS2's rounding, even the faintest (strength 7 of 128) changes 18% of its pixels, by 1. The strongest changes 65%.
- **Now** (`quickfaint.fp`, `faint` in `draw()`): pixels that add nothing get alpha 0 and fail the alpha test before the picture is read. Only above 512x448, models of one colour that are only added and write no depth, over the main picture.
  Their alpha is no longer written. Shadow.c reads it before the mist, and a haze overwrites it; only the glow could read it afterwards, so it is off in frames with the glow and the few after.
- **Console, session 2:** DONE, the same state in 13,724 frames; 7 saved pictures the same bytes as in the run before, alpha too. Mist in frames 4883 to 4885: 15.7 to 13.0 ms. Room 42, frames 4800 to 4999: 38.3 to 35.9 on average; the
  room's median is the same (29.5), over 33.3 still 27%. Title's scene 28.3 to 27.5. Elsewhere no change.
- **Left:** room 42 is still over 33.3 ms in its worst parts. The next step for the mist would be to draw it at the PS2's size and lay it over the picture once; that changes its edges. Not decided.

## DATE: 2026-12-30 18:29:21 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: 512x448 against exact PS2 frames of 53 rooms, and two errors fixed

- **Survey:** one frame from each of 64 places in 53 rooms, PCSX2 against the PS3 at 512x448. The PS3 saved a few frames around each; the nearest was taken. Of these, 28 are under 2.5 of 255 off on average, mostly water, dust or wind.
  In 21 the nearest frame was the first or last saved one, so the true match lies outside: to be taken again. The rest is below or still to be looked at.
- **Error 1: bright openings to the outside were dark grey** (rooms 19, 28, 29; the game's scenes 51, 83, 92). Our own mistake from this morning: the glow is left out while the sun is not on the screen. But the game also sends "shining" models
  (a texture's shine, `reg_GetShinePri`) into the glow's list, between its two halves, and they are drawn into the glow's buffer. Without the first half they landed in the picture. Now the first half is always written, and taken back
  only if nothing followed it (`dl_End()` in `DisplayList.c`). 13 of the 64 frames have such models. Room 28, RPCS3: 20.7 to 0.7 off on average.
- **Error 2: haze over a near wall, with a hard edge at line 256** (room 15, scene 35; room 34 too). The water's mirror picture, 256x256, has a depth buffer of its own on the PS2 (ZBUF 0x160). Ours shared the picture's and
  overwrote its top left corner, which the fog then read. Now targets narrower than the picture have their own (`smallDepthAt` in `screen.c`), and Zcull is off for them. Room 34, RPCS3: 4.0 to 0.5 off.
- **A bug of the PS2 game, now copied:** `gsb_ClipBox` always answers "cut it" for a model that crosses an edge of the view. Its assembly uses register $8 without telling the compiler, which keeps its result there; 0.99f has just the bit that is
  tested. A search of all assembly blocks in the compiled game found no other case. The routines now match the PS2's list in scene 35 (before: 16 of 58). No visible change, as the RSX cuts in any case.
- **Known difference, now measured:** the PS2's plain routines leave out a whole triangle with a corner behind the eye or off the GS's plane. In the 64 frames no such triangle could be seen; built, tested, and taken out again.
- PAL check passes.
- **Second run on the console:** the 42 places that were left, 606 pictures, 927 s, with both errors fixed; the console shows both right now (rooms 28 and 34: 1.1 and 0.2 off). Every large difference has been looked at.
  No error of drawing: water, dust and lightning, which are random; pictures a few frames apart, or without a match (a black one in a fade); bands in the black bars, which the emulator had not drawn yet when it saved. Two were real, 3 and 4 below.
- **Two came from the test itself.** Room 37 lacked a beam with lightning: Ico's sword, which he gets in scene 107, skipped here. With 107 played first it is there, 7.4 to 1.7 off, the rest is the lightning. In room 11 the torch posts stood apart: the
  test sets their flags 60 frames after the room change, when the PS2 still loads and our script has already looked. With the flags as early as on the PS2 they stand right.
- **Error 3: the queen's dark spheres were missing** (`darkVolume.c`: scene 28, by the source also the game over, stuck flying enemies and the queen's ball). None of the 64 frames had one; the log's "a shadow count other than 1", there since the first full
  runs, led to it. They count by colours that wrap, as Ico's shadow, but in another picture (0x140) and with three colours. We sent them to the shadow's stencil. Now only 0x142 goes there (`counted()`); for the others the picture holds what was taken off 0,
  and `under.fp` turns it over when it is read. RPCS3: white rim, green ring and black middle where the PS2 has them.
- **Error 4: the left half of room 11's gate stood open** (scene 29). An animation that stands on its last key reads the memory behind it as the next key, times 0. On the PS2 that is 0, here "not a number" stayed one, and the angle became 0. The risk was
  noted on the 29th for the lightning. Now all five such functions stay on the last key (`BGA_LAST_KEY` in `BgAnimation.c`). RPCS3: 9.9 to 2.5 off, the rest is fire and smoke. It can have changed other things that stand at the end of a movement.
- **Small, open:** a subtitle in scene 28 comes 5 to 9 frames earlier than on the PS2, measured by the picture; the cause is not looked for.
- **Room 30's wall is 2.6 too bright on the console, 0.6 in RPCS3, with the same program.** Cause as far as known: the RSX's own shortcut between two sizes of a texture (`rsxTextureOptimization`), which RPCS3 does not imitate. It may be part of
  room 43's 3% too. The right setting must be measured on the console: see the next entry.
- Errors 3 and 4 are fixed in RPCS3 at 512x448 only; not run on the console or at 1280x720. PAL check passes after all changes, the normal version builds.

## DATE: 2026-12-30 20:13:41 | SESSION: 3c9a294c-6780-4587-a0a6-c3bc679e10e3

### Walkthrough: textures between two sizes as on the PS2 (rsxTextureOptimization 0, 0, 0)

- **Room 30's wall, too bright on the console only:** the RSX mixes two sizes of a texture by a shortcut, by default. Two runs (user's OK), exact PS2 frame 30130081, off on average (too bright by), 512x448:

  | setting (slope, iso, aniso) | off | too bright by |
  |---|---|---|
  | as the RSX starts | 2.99 | 2.57 |
  | 0, 1, 1, set once at the start | 2.99 | 2.57 (the same bytes) |
  | 4, 1, 1 | 2.09 | 1.80 |
  | 7, 0, 0 | 2.80 | 2.41 |
  | **0, 0, 0** | **0.82** | **0.59** |
  | RPCS3, which has no shortcut | 0.85 | 0.60 |

- **Now 0, 0, 0** for every texture drawn (`draw()` in `gs.c`), at every size. The RSX's time did not change (14.0 ms in all seven runs of the scene, 512x448).
- The first of the two builds did not end after its pictures, but played on for 5 minutes until its time limit: use the version that leaves out scenes without pictures.
- **Left:** room 43's 3% again with this, 1280x720, and the console for errors 3 and 4 above. The version on the console is older than all of today's fixes.
