# Lessons

What we learned, what applies to Silent Hill 2 (SH2), and what was specific to ICO. See [PLAN.md](../PLAN.md).

## Recompiled versus source-compiled code, first reading (2026-12-22)

Two ICO (PAL) functions: the PS2 instructions, PS2Recomp's C++ and the PPU code, against the source compiled for the PPU.
Read only; nothing was run or timed. PPU counts are instructions in the function's own body, not in the runtime functions
it calls.

| Function | What it is | PS2 | PPU from source | PPU from recompiled C++ |
|---|---|---|---|---|
| `GetTableSin` | Table lookup, two branches, no calls | 19 | 18 | 46 |
| `soundSeGroupStop` | Loop over 48 sound slots, one call | 39 | 47 | 506, mostly rare paths |
| One loop pass, empty slot | | | 7 | about 48, plus the checkpoint function |

### What is left to tune

Static counts on the normal path of the same 360 functions, 196,149 PPU instructions. Savings are estimates.

| Idea | Found | Saves about |
|---|---|---|
| One RAM check for accesses off the same unchanged base register | 3,343 of 8,129 accesses follow such a check; needs a guard area around RAM | 5% |
| Keep PS2 registers in PPU registers within a function, written back before calls and exits | 27,505 loads and stores of lower halves | up to 14%, not all removable |
| Call a known function directly instead of through the runtime's lookup | 2,739 call sites | not counted, the cost is in the runtime |

Tried, and much smaller than estimated: no `pc` write where nothing reads it, and leaving the unchanged upper half of a
register alone. Together 1.2% fewer instructions on the normal path (196,149 to 193,729), not the 10% estimated.

- Upper halves worked: 3,752 loads and stores became 128.
- `pc` writes only fell from 5,567 to 4,735. The generated C++ has 74% fewer (371,098 to 95,355 in the whole game), but GCC
  had already removed most of them. The estimate wrongly took every remaining write as idle; most belong to calls and
  returns, which need `pc`.
- So **measure an idea with a quick build before believing a count**. The other estimates in the table are as uncertain.
- A profiler that samples `pc` from another thread now sees a coarser position.

Counts say nothing about stalls: the float compare after each operation may matter more. Time first.

### Applies to SH2

- **Delay-slot bookkeeping.** Branches store `pc`, `branch_pc` and set then clear `in_delay_slot`: about 10 of the 46
  instructions in `GetTableSin`. Candidate: emit it only where the delay-slot instruction can raise an exception. To check
  first: what else reads these fields.
- **Loop checkpoint.** Every backward branch calls `eeCheckpointDue`. Candidate: inline its common case.
- **Guest calls** go through `dispatchGuestBranch`, with `pc` and the return address stored first.
- **Floats cross through memory.** Guest memory is little-endian, so a float is loaded byte-reversed into an integer
  register, stored, and reloaded as a float. The source version loads it directly. The Cell has no direct move between
  the two register files, so this is hard to avoid.
- **Guest registers live in memory** and are loaded and stored around each step. SH2 already tried keeping them in locals
  and measured no gain, so this is not a candidate without new evidence.

### Limits

- Instruction counts are not time. The candidates need measuring on the PS3 before and after.
- The source build inlines differently (it calls `_soundSeDefStop` directly), and its structures are larger because of
  8-byte pointers.

### How to repeat

Function list from the `FUNC` symbols of `build/pal/ico.syms.elf`, then `ps2_recomp` from the SH2 repo's
`build/ps2recomp`, with everything in `ps3/build/recomp/` (not in git). The generated C++ was compiled with the flags in
SH2's `tools/ppu_ninja.py` and the headers of its PS3 runtime copy.

## Recompiler changes tried on ICO code (2026-12-22)

360 ICO (PAL) functions, every 16th by file name, about 27,000 PS2 instructions, compiled for the PPU with each change
made to the generated C++ and to a copy of the runtime headers. The recompiler itself is not changed yet. Static counts,
not time. "Normal path" leaves out code that only runs for hardware registers, scratchpad or unusual floats. A likely
stall is a load of bytes stored at most 12 instructions earlier (load-hit-store).

| Change | PPU per PS2 instruction, normal path | Change | Likely stalls |
|---|---|---|---|
| None | 9.86 | | 1,864 |
| `pc` and the delay-slot fields set only on the rare path of a load or store, or before a runtime call | 8.45 | -14.3% | 2,053 |
| Guest calls with 5 arguments instead of 8 (the rest follows from them) | 9.31 | -5.6% | 1,858 |
| RAM check `address >> 25 == 0` | 9.56 | -3.0% | 1,910 |
| `ctx` marked `__restrict`: guest stores no longer make GCC reload the registers | 9.70 | -1.6% | 1,355 |
| Float add, sub, mul: a result of 0 skips the slow path | 9.92 | +0.6% | 1,878 |
| All five | 7.27 | -26.2% | 1,685 |

- **Same behavior on the PC:** 6 random states per function, 2,160 runs, original against all five: registers, RAM,
  runtime calls and what an exception would see are identical. A deliberately broken build was caught. This used x86
  code and stubbed runtime calls, so it does not cover the PPU build or the real runtime.
- **Float shortcut:** 200 million cases, 48 million with a zero result, 0 differ from the current helpers.
- **The RAM check needs 16 spare bytes after guest RAM**, for a misaligned access at the last address.
- **The checkpoint must stay able to change guest RAM:** mark only `ctx` as `__restrict`, never `rdram`.
- **Ruled out for ICO:** one float overflow test per block. 1,882 of about 2,800 straight runs have a single add, sub
  or mul.
- **Not tried:** the two dependent compares after every float operation (SH2 measured about 94 cycles per operation on
  the PS3), and compares that feed a branch directly (2,543 of 2,835).

These are now in the recompiler, see the next section. The scripts are in `ps3/build/recomp/tune/` (not in
git): `variants.py`, `cc.sh`, `stat.py`, `harness.py`.

## The same changes in the recompiler, and rounding toward zero (2026-12-22)

Branch `ico-port` of the PS2Recomp fork, from `50a29be`, in its own folder `~/Documents/ps2recomp-ico`. SH2's `sh2-port` is
unchanged. ICO rounds toward zero (the user's decision); SH2 still rounds to nearest.

- **Size:** 7.27 PPU instructions per PS2 instruction on the normal path, from 9.86 (same 360 functions, static count).
- **Behavior:** with the same rounding, old and new output agree in all 2,160 PC runs. The PPU build in RPCS3 agrees with
  the PC in 2,158. The other two work on float bit patterns above 2^128 (random test data), and the old build has them too.
- **Speed: unknown.** RPCS3 shows no gain (188,000 ticks before, 191,000 to 199,000 after, one run each), and its timing
  says nothing about the PS3.

### Rounding, against results from a real PS2 (ps2autotests)

| Operation | PS2 rounds | Now |
|---|---|---|
| `add.s`, `sub.s` | toward zero, after dropping low bits of the smaller operand | toward zero; can be one unit off when the signs differ |
| `mul.s` | toward zero, minus a little | toward zero; one unit off in about 0.1% of random cases |
| `div.s`, `sqrt.s` | to nearest | to nearest |
| `rsqrt.s` (ICO never uses it) | unclear | root to nearest, quotient toward zero: 33 of 34 rows |

How often each mode gives the PS2's exact bits, 20 million random pairs with exponents within 13 of each other, against a
bit-level model that reproduces all 93 real add, sub and mul results:

| Operation | Nearest | Toward zero |
|---|---|---|
| Add, same sign | 56.3% | 100% |
| Add, opposite signs | 94.4% | 63.1% |
| Multiply | 49.9% | 99.9% |

An add that is exact in every case is possible with float instructions only (double precision, about nine more
operations). It is written, behind the build switch `PS2X_EXACT_ADD`, off by default: it matches all 62 real add and sub
results, and the model in 240 million random cases (denormal operands aside, which the PS2 reads as zero and which the
helpers already left to the host). Scalar FPU only, not the VU0 vector operations. Not timed on the PS3 yet.

### Applies to SH2

- **Rounding toward zero turns an overflow into the largest float, not Inf.** A check for Inf misses it. Changing the
  rounding mode alone would have broken large results.
- **RPCS3 ignores the PPU rounding mode** (LLVM and interpreter, set with `mtfsfi`). Truncation can only be checked on the
  console.
- **The PS3 toolchain's `setjmp` (newlib's, in `libc.a`) is unsafe.** It saves r13-r31 with 32-bit stores, and `longjmp`
  loads them back with the upper halves zero, so a 64-bit value the caller keeps in one of them is cut. Built with
  `-mno-altivec`, it also writes past the buffer: `jmp_buf` is 256 bytes there (512 with AltiVec), but `setjmp` always
  stores the vector registers, 448 bytes in all. Use `__builtin_setjmp`. SH2's runtime already avoids it for the first
  reason (`EeScheduler.cpp`), and ICO's own source does not use it.
- RPCS3 changes some exponent-255 values (host NaNs) when a float is stored: `7fb8014c` came back as `7ff8014c`. A PPU
  keeps the bits. Differences from the PC on such values in RPCS3 are not port bugs until the console shows them too.
- RPCS3's PPU LLVM crashed on this PC with AVX-512 code. `Use LLVM CPU: x86-64-v3` avoids it.
- VU0 macro divide, square root and reciprocal square root (`ps2Vu0Div` and the others) do not handle exponent 255: the root
  of 0x7FFFFFFF should be 0x5FB504F3 if the VU matches the FPU. Not fixed. They now truncate; no hardware results to check.
- 18 of the fork's tests already fail at `50a29be`; most expect older generated text.

## Source against recompiled, and how loaded the PS2 was (2026-12-22)

### Ten functions, three ways

Two versions from the recompiler (`old`, `lean`) and ICO's C compiled for the PPU, on the same 32 inputs each. The VU0 assembly
was replaced with plain C, without AltiVec. Static PPU instructions, rare paths included, which inflates the recompiled counts:

| Function | Recompiled, `lean` | From C |
|---|---|---|
| `GetTableSin` | 47 | 19 |
| `GetTableArcTan2` | 144 | 97 |
| `clip_wall_1` | 4,895 | 269 |
| `clip_floor_1` | 1,745 | 135 |
| `gsb_ClipBox` | 1,575 | 164 |
| `_getS16MotRotElem` | 2,073 | 177 |
| `clipCylinderCollision` | 3,298 | 149 |
| `soundSeGroupStop` | 438 | 49 |

`_MulMatrix` and `_ApplyMatrix` are timed too. Times are in the PS3 section below. Results agree on the PC
(small float differences) and in RPCS3 (bit for bit), apart from the `vclipw` bug below (since fixed). In the test, a recompiled call goes
straight to its target, which is cheaper than the real runtime's lookup, so the test favors the recompiler.

### How loaded the PS2 was

PCSX2 2.8.2, PAL disc, no patches or game fixes, 9 stages started directly, no input, 6 to 12 seconds each. Program counter and
cycle counter sampled from outside; time outside `idle()` counts as busy.

- **Rate:** 24.8 to 24.9 game frames a second, one every second vblank (frame step 2), so 40 ms a frame. From the emulator, not
  a PS2.
- **EE busy:** 1.35 to 3.67 million cycles a frame, 4.6 to 12.5 ms, 11 to 31% of the frame. PCSX2 does not model cache misses, so a
  real PS2 was busier. Nobody was playing: no fights, few enemies.
- **Where:** `Shadow.c` 19%, `clothAnimation.c` 10%, `Matrix.c` 7%, `fieldCollision.c` 7%, `RegistPacket.c` 7%, `Texture.c` 5%. About
  40% of the busy time builds PS2 graphics data, which a native renderer would replace or shrink.
- **Estimate for the main loop from C on one PPU thread:** 3 to 9 ms a frame, see the PS3 section below.

### Applies to SH2

- **`vclipw` was mistranslated; fixed 2026-12-23.** `vu_translator.cpp` swapped the "greater" and "less" flag of each axis, and compared
  with w instead of |w|. SH2 fixed it on `sh2-port` (711cb57); the same change is on `ico-port`. It matches the rule of the
  runtime's VU1 interpreter in 6.1 million cases, and `gsb_ClipBox` now agrees with the C in all 32 cases (PC and RPCS3). Code generated
  before the fix has to be regenerated: 2 files in ICO, 7 in SH2. The PS3 timings below are from before the fix.
- Library calls (`sceVu0*`) are already native in the runtime, so they are not part of the recompiled cost.

### Specific to ICO: the C is not always what the PS2 ran

- **`gsb_ClipBox`:** its assembly overwrites `$8`, where the compiler keeps `c`. The bits of 0.99f end up in `c`, 0x20 among them, so the
  PS2 returns 2 every time it gets that far. The plain C would sometimes return 1. The port must return 2.
- **`_getS16MotRotElem`:** the `adj` and `neg` bitfields sit at the other end of the byte on the PPU.
- **`clip_floor_1`** copies a `w` it never sets, so `w` differs between any two builds.
- To check when replacing the rest of the assembly: every block that names a register it does not declare.

Not in git: `ps3/build/recomp/tune/srcb/` (the comparison, `build.sh pc|ppu`), `ps3/build/recomp/prof/` (`prof.py`, `sum.py`, samples).

## PS3 timings: C against recompiled (2026-12-23)

Real PS3, two runs of 145 s, within a few percent of each other for most functions. PPU cycles per call, best of 400, caches warm (run 2):

| Function | PS2 instructions | Recompiled, `old` | Recompiled, `lean` | C, first try | C, no stalls | AltiVec |
|---|---|---|---|---|---|---|
| `GetTableSin` | 16 | 260 | 288 | 55 | 59 | |
| `GetTableArcTan2` | 46 | 729 | 695 | 314 | 314 | |
| `clip_wall_1` | 182 | 9,371 | 9,124 | 1,132 | 928 | |
| `clip_floor_1` | 163 | 8,190 | 7,266 | 900 | 768 | |
| `gsb_ClipBox` | 236 | 40,452 | 40,708 | 7,565 | 2,700 | 2,689 |
| `_getS16MotRotElem` | 156 | 6,834 | 6,388 | 1,314 | 1,146 | |
| `clipCylinderCollision` | 138 | 13,799 | 13,721 | 646 | 689 | |
| `_MulMatrix` | 29 | 10,665 | 10,421 | 1,308 | 340 | 426 |
| `_ApplyMatrix` | 11 | 2,916 | 2,751 | 546 | 114 | 204 |
| `soundSeGroupStop` | 304 | 3,624 | 2,691 | 584 | 654 | |

- **C is 9.4 times faster than the best recompiled code** (geometric mean, no-stall C), from 2 to 31 times. The real runtime's call
  lookup would widen it. In `gsb_ClipBox` the no-stall versions skip a second pass whose result is never used.
- **Correct on hardware:** all four recompiler versions match the PC in all 2,160 runs each, both times. Rounding toward zero works.
- **Recompiler tuning, 360 functions:** `new` takes 7 to 10% less time than `old`, `lean` 10 to 11%, for 26% fewer instructions. Static counts
  overstate the gain. Exact add costs 6 to 8% on top of `new`.
- **Why recompiled code is slow:** a float add or multiply takes about 108 cycles, load and store included. A VU0 instruction takes 170 to 360.
- **Write C for the PPU's store-to-load stall.** Writing floats to an array and copying it out as 8-byte words made `_MulMatrix` 4 times
  slower. Keep values in local floats.
- **AltiVec was no faster** in these small functions, and it rounds to nearest. The reason was not looked into.

**Main loop estimate, one PPU thread:** the PS2 was busy for 2.9 million cycles a frame on average, 3.7 at most. 13% of that is VU0
code. C needs about 2 to 7 PPU cycles per PS2 instruction for ordinary code and about 11 for VU0 code.
- **From C: 3 to 9 ms.**
- **Recompiled: about 30 to 80 ms on average, runtime not included.** The profile ran at 50 Hz (40 ms a frame). The port's
  targets are 33.3 ms (60 Hz mode, 30 FPS), then 16.7 ms (60 FPS). Recompiled code would miss 16.7 ms outright and mostly miss 33.3 ms;
  C fits both, with graphics and sound still to add.
- Assumes one PS2 instruction per emulated cycle, warm caches, and that ten functions stand for the whole.

### Applies to SH2

- Replace matrix and vector helpers first: `_MulMatrix` alone goes from 10,421 to 340 cycles, 31 times faster, with the same result to
  within float rounding.
- Further general tuning of the recompiler cannot close a 9-times gap.

## Matrix.c in C (2026-12-23)

`ps3/src/Matrix.c` replaces ICO's `Matrix.c`, whose functions are nearly all VU0 assembly. A file in `ps3/src/` takes the place of the
game file with the same name, so the PS2 source stays as it is.

- **Checked against the recompiled PAL code:** 52 functions, 20,000 random inputs each, rounding toward zero. Results are bit for bit
  the same, including the sign of zeros and division by zero, except for results above the largest IEEE float (below). The PS3 build in
  RPCS3 agrees with a PC build that rounds to nearest, since RPCS3 ignores the rounding mode.
- **On the console (2026-12-23):** 74 of 76 functions gave the PC's results. `_TransCurrentMatrix` and `_InverseCurrentMatrix` did not: GCC 13 had
  turned them into AltiVec at `-O2`, which always rounds to nearest. Fixed with `-fno-tree-vectorize` in `ps3/Makefile`: on the
  next run all 76 matched, with tiny numbers among the inputs.
- **The recompiled code is not a real PS2.** Its adds and subtracts can be one unit off when the signs differ, multiplies in about 0.1% of cases
  (see the rounding section above), and the C is off in the same way.
- **State that outlives a call:** the current matrix (vf4 to vf7), its stack in VU0 memory, and the random number.

### Applies to SH2

- **Compare a native replacement with the recompiled function on random inputs.** It found mistakes on both sides within a minute.
  Let the output overlap the inputs, and include zero-length vectors.
- **Two more recompiler bugs, not fixed.** `vsqi` and `vsqd` swap the value and address registers. `vrinit`, `vrxor` and `vrnext`
  use an invented random number formula, and `vrnext` never writes its result. SH2's generated code uses none of them; ICO's matrix
  stack, `_PushVu0Registers` and random numbers do.

### Specific to ICO

- **The current matrix is safe.** Sony's `sceVu0` functions and `_InversMatrix` overwrite it on the PS2, the C versions do not. A search of
  the recompiled code found one place where it could show: `bga_CalcObject`, a node of type 12 (point of interest) or 13 (particle) with
  children. None of the 2,225 animations in the PAL disc's `DATA.DF` has one (468 and 1,449 such nodes, all without children).
- `_RemakeNormal` scales by a register it never sets (`$f3` or `$f4`; the compiler put the constant in `$f0`). Nothing calls it.

## Sony's math library in C (2026-12-23)

`ps3/src/libvu0.c` has the 25 `sceVu0` functions the PAL game calls, of 41. `ps3/include/vu0.h` holds the vector and matrix helpers it
shares with `Matrix.c`.

- **Checked the same way:** 20,000 random inputs per function against the PAL code, bit for bit the same except above the largest IEEE
  float. The PS3 build in RPCS3 and the console agree with the PC.

### Edge cases (both files)

- **Sign of zeros:** same as the PS2 code. The rotations and scales multiply by whole matrices, because the products with 0 decide the sign.
- **Division by zero:** the factor is the VU's largest number (`7FFFFFFF`, about 2^129), kept in a double, so products are right again as
  soon as they fit a float. The hardware tests in ps2autotests show this value for the EE's FPU; for VU0 it is assumed.
- **Above the largest IEEE float:** clamped to that float. The PS2's larger values cannot be stored: the PS3 reads those bits as Inf or NaN,
  and comparisons in the rest of the game would go wrong. With random inputs only `_RotTransPersCurrentMatrix`, `_SetCameraMatrix` and
  `sceVu0DivVector` got there, nearly always by dividing by zero.
- **Very small numbers:** the PS2 reads and writes them as 0. The PPU's mode bit for it
  (FPSCR NI) **does nothing for normal floats on the console**. So the C checks its inputs with integer instructions and takes a slow, exact path
  when a nonzero one is below 2^-50 (2^-28 for distances); above that no result can get tiny. Matches the PAL code on the PC and the console.

Cycles per call on the console, without the check, with it, and with a tiny number in the input:

| Function | Without | With | Tiny input |
|---|---|---|---|
| `_MulMatrix` | 631 | 825 | 15,856 |
| `_ApplyMatrix` | 104 | 168 | 4,121 |
| `_InversMatrix` | 131 | 240 | 4,623 |
| `_RotTransPersCurrentMatrix` (always flushes its results) | 247 | 746 | 4,538 |
| `_AddVector` | 45 | 80 | 685 |
| `_NormalizeVector` | 262 | 334 | 698 |
| `_GetLength` | 142 | 228 | 761 |

The slow path costs more than the recompiled code. How often the game takes it is unknown until it runs: count it then. Whole-matrix rotations
(for the sign of zeros) take 484 cycles. `_MulMatrix` was 340 in the earlier test program; the two are not directly comparable.

### Applies to SH2

- **The recompiler swaps this library for its own C++ versions**, by name, so comparing with its normal output does not test against the
  PS2 code. Rename the functions in the function list (`sceVu0X` to `vulib_X`) and it translates the real instructions.
- **Build native C with `-fno-tree-vectorize`** (or `-mno-altivec`) if it must round toward zero. RPCS3 cannot show this mistake; look for
  `vaddfp` and `vmaddfp` in the objects, or run on the console.
- **A cold path can slow the usual one.** Returning a struct of floats from a rarely called function made GCC pass the usual result through
  memory (`stfs`, then `lwz`), a store-to-load stall: `_ApplyMatrix` 381 cycles instead of 168. Hand it pointers to copies instead.
- **Check for tiny numbers once, not at each step.** With a check around every operation GCC runs out of registers and goes through memory. Calculate plainly, store nothing, and start again in an exact slow
  version when an input or a result is tiny. Profile on the console first: one such function was near half of the game's work in a room (`vu0VolumeEdge`).
- **Do not turn float comparisons into numbers on the PPU** (`f = (x > w) | ...`, or a function that returns `x >= y`): GCC uses `mfocrf`, and a version with 40 of them was 14% slower than what it replaced. Branch, or keep
  the smallest value with `fsel` and compare once at the end: 41% less time than before. Fewer instructions or no memory traffic prove nothing; time old and new side by side on the console, on the same input.
- **Look for calls without arguments that rely on a leftover register** (`self->proc()` in ICO's sound). They work on the PS3 only by luck.
- **A test reference needs the PS2's rules for tiny numbers too.** The recompiler leaves tiny inputs to the host, so set DAZ on x86. Its
  `vmax` and `vmini` use the host's float compare; the VU compares bits (PCSX2 does too), which differs for -0 and tiny numbers.
- `vu0.h` and `libvu0.c` hold no game code and could serve SH2's native replacements as they are, once SH2 rounds toward zero or accepts
  last-bit differences.

## The rest of the inline assembly in C (2026-12-23)

`ps3/src/vu0game.c` and `sugiCommon.c` have the vector math that the game files kept in their own assembly. All 224 game files now compile
for the PS3.

- **Checked against the assembly text itself.** Most of these blocks sit inside larger functions, so there was no separate recompiled
  function to compare with. A small PC program takes the assembly out of the game's source and runs it with the PS2's rules (rounding toward
  zero, tiny numbers as 0). 30 tests, 20,000 random inputs each (the shadow strip is one test of 232,000 comparisons), four seeds: 0 differ.
  With the tiny-number check off, 20 of the first 27 tests fail.
  The interpreter is ours, so a wrong idea of what an instruction does could be in both. The PS3 build agrees with the PC in RPCS3
  and, with tiny and extreme inputs too, on the console.
- **Float to int:** above the int range the PS2 and the PS3 give `7FFFFFFF`, x86 gives `80000000`. PC tests must allow for it.

### Applies to SH2

- **VU0 state can outlive a block.** Besides the current matrix, code here relies on the clip flags of the last three points, on the random
  register, and on registers kept from one edge of a shadow to the next. Look for reads of registers that the block did not write.
- **Stale words:** some blocks store a whole register after computing three of its words. The C leaves the fourth word alone; check that no
  reader uses it. None does here.
- **GCC accepts some PS2 assembly for the PPU without an error**, such as `.word` with a VU0 instruction in it. On the PS3 the macros are left
  undefined, so that a leftover stops the build.
- **`-w` hides calls to undefined macros and functions.** They show up only when linking, or with `nm`.
- **Do not put two random calls in one argument list** in a test: the PC and PS3 compilers evaluate them in a different order.

### Specific to ICO

Different from the PS2 on purpose: the debug printers for VU1's registers print nothing, and the movie player does not wait for VU1 to finish
(there is none). When the drawing code is written, check whether the movie player needs another wait there.

## Linking the game (2026-12-23)

`ps3/build/ico.elf` links with nothing missing. In RPCS3 it starts, reaches the game's `main` and stops at the first Sony call without a PS3
version, `GetThreadId`. `ps3/src/stubs.c` is the list: 156 calls stop the program by name, 9 have nothing to do on the PS3.

- **Data tables come for free.** The PS2 build already writes the game's 72 data-only files as typed C from the user's disc. Compiled for the
  PPU they get the right byte order and pointer size.
- **`-w` hid a real bug, which was committed (39461c175).** Three files never saw the declarations of the new math functions, because the
  include had landed in a block for another game version. C then assumes `int` results and `double` arguments. The tests call the functions
  directly and could not see it. The build now stops on undeclared functions.
- **Divisions round to nearest on the PS2's FPU**, unlike add and multiply. So does its software double precision. The PPU has one mode for
  all, so `ps3/nearest.awk` switches it around those instructions in the game's code (834 divisions, 46 double operations). Cost not measured.
- **Constants:** Sony's compiler worked out constant expressions rounding to nearest. `-frounding-math` stops GCC from doing so and changes
  results, so game code is built without it. GCC may still work out more than Sony's compiler did, such as constants in arrays (`sf_atan.c`).
- **Checked:** `sinf`, `asinf`, `acosf`, `atan2f` and `fmodf` from the PS2 library's source, 200,000 inputs each, and 100,000 numbers from
  `rand`, against the recompiled PAL code, on the PC: 0 differ, apart from `atan2f` with tiny inputs (193) and `fmodf` by zero (the game only
  divides by 2 pi). The same rules in the PS3 build are checked by looking at the instructions, not yet by running them.
- **`rand`:** the PS3 library's version gives other numbers than the PS2's. The game's scripts and AI use it.
- **Reading past an array:** `layout_action.c` reads 20 entries from a table of 5 and gets whatever follows on the disc. The PS3 version names
  those tables.
- **Library order matters:** with librt after the C library, the program exits before `main`, without a message.

### Applies to SH2

- Check that native C divides rounding to nearest if the rest rounds toward zero.
- Build with undeclared functions as errors. On a 64-bit PPU they also cut pointers in half.

### Left for the next step

- 44 places write 4 bytes through a cast into a field, some of them pointers, and about 3,400 casts go between pointers and `int`. Solved by
  4-byte pointers, below.
- Every new thread must set the rounding mode.

## 4-byte pointers and the disc (2026-12-23)

- **GCC can use 4-byte pointers on the PS3**, though it has no option for it. The PowerPC part keeps the pointer size in a variable; a plugin of
  about 50 lines (`ps3/ptr32.cc`) sets it to 32 and corrects one instruction, loading the address of a variable. Registers, calls and `long` stay
  64-bit, so the code links with the PS3 libraries. As far as I know Sony's own PS3 compiler works the same way.
- **What it solves:** structures have their PS2 size and offsets, raw offsets like `(char *)o + 0x15C` work, pointers sent through `int`s survive
  (also from thread stacks at 0xD0000000), and the memory pools keep their PS2 sizes. Of about 3,400 cast warnings 2 are left, both harmless.
- **What to watch:** structures with pointers in them that are shared with the PS3 library (none so far); assembly that stores 8 bytes into a
  pointer (the thread switch did); constructor functions, whose table the library reads as 8-byte entries.
- **Disc:** the game's own code finds, streams and unpacks the archive. `ps3/src/disc.c` only answers the `sceCd*` calls. Checked: all 249
  files of the first pack have the same CRC-32 as when unpacked with Python's zlib from the disc image's file.
- **Overlapping fields:** a `long long` with flags in bit 0 and a command in its second word is one thing on the PS2 and collides on the PPU.
  GCC's `scalar_storage_order` (`LITTLE` in `ps3.h`) gives one structure the PS2's order without touching the code that uses it.
- **Known differences:** a read is finished at the start of the next screen (at first: when the call returned, which broke the game, see
  below), so loading is faster; no open tray or read errors. The timers read 0 (used only for the developers' measurements).
- **Calls that stay silent for now** are marked `LATER` in `stubs.c` and named in the log: 36. Another 70 still stop the program.

### Applies to SH2

- The plugin helps native C code that must share structures with recompiled code or PS2 data.

## Byte order, and the first playable room (2026-12-23)

Result, in RPCS3 only: the PS3 build goes through the language and 60 Hz questions, the title, a new game and the opening, and the boy walks
around the first room by scripted pad input. No picture, sound or movies. The run ends without a crash.

Three parts, each for what the others cannot do:

| Part | What for |
|---|---|
| `ps3/src/swap.c` | Data files: swapped in memory, once, right after unpacking. Every file as 4-byte numbers first, then names, colours and 2-byte numbers are put right by file type |
| `ptr32.cc`, "lowfirst" | 8-byte numbers, which the game also uses as two ints or floats: stored low word first, as on the PS2 |
| `LITTLE` on a structure | Flags, bytes or shorts that overlap a wider number: the compiler swaps at each access |

- **Finding the places:** reading the source was not enough. `ps3/tests/width.sh` builds the game so that every load is compared with the size
  that memory was written in (it borrows the calls of GCC's address checker). It lists about 145 places up to the first room; each was looked at, and those
  left are harmless: text, copied structures, `LITTLE` fields, reads past a table's end that the PS2 game does too.
- **The detector missed a real error at first.** `flag |= 1` reaches it as a load only, so the flag never counted as written. Now the first
  2-byte load counts too. Putting the error back shows that it is found.
- **A workaround hid that error.** The boy's object was missing in the opening. I took null pointers for something the shipped game does, and built an empty page
  for them into every memory access. What I had checked was the memory of another game (SH2). The boy was missing because a mask cleared the wrong
  field of his record. With that fixed the game uses no null pointer up to the first room, and the page is gone again. Lesson: a missing object
  is a symptom; find out who should have made it first.
- **Loading must take time.** With reads finished at once, a whole stage loaded within one frame, and other threads used lists that were not rebuilt
  yet. A read now lasts until the next screen.
- **Memory map:** all data, heap and stacks lie from 128 to 256 MB, since the game cuts addresses to 28 bits and adds the PS2's bits for
  uncached memory (left out on the PS3). Constant tables are writable, as the game writes into some.
- **Library calls** that store a pointer through a pointer (`strtol`) write 8 bytes; do not hand them our 4-byte ones.
- **Known differences:** no sound, so also no vibration that a sound starts, and streams never move on; movies count as watched to the end (all three done since);
  languages the PAL disc lacks start in English.

### Applies to SH2

- The detector's idea works for any native C on the PPU that shares data with PS2 code, and only needs GCC.
- `lowfirst` helps where PS2 C treats two 4-byte values as one 8-byte one.

### Left for the next step

- On the console: everything since the threads, and what the swapping costs.
- File types and code that the first room does not reach.

## The first run on the console (2026-12-23)

The same script as in RPCS3 runs on the PS3 to its end: no crash, the boy walks around the first room.

| Measured on the PS3, nothing drawn, no sound | Milliseconds |
|---|---|
| A frame of game logic in the first room, average | about 5.5, of 33.3 |
| Slowest frame in the first room while walking | 7.3 |
| Swapping bytes, for each stage loaded | 12 to 25 |

- **Swapping in memory is cheap**: about 130 ms in the whole run, with eight loads. No reason to convert the archive beforehand.
- **RPCS3 starts programs that the console refuses**, without a message. Parts of the program
  that share a 256 MB region need matching flags for the SPUs' access. A tiny program with the same linker script found it quickly.
- The usual `.sys_proc_param` block was missing too, and was added; whether the console needs it was not tried on its own.
- **Launching takes about 20 seconds**; a time limit shorter than that looks like a failure.
- **Not explained:** the boy's place differs a little from RPCS3's (1.7 units after the first walk, at most about 10 later), first seen on the title screen.
  Two RPCS3 runs agree with each other. To find out in step 3, as it decides which of the two can be compared with the PS2.
- **60 Hz only:** the question at boot is gone. `tools/ps3_data.py` makes a `DATA.DF` without the trailer's two PAL copies (867 to 607 MB).

## The clock (2026-12-23)

- **Screens by the PPU's time base**, checked at the game's system calls: 59.94 Hz on the console, and late frames count as on the PS2.
- **Several overdue screens:** the threads that a screen wakes must finish before the next one is counted, or wake-ups get lost.
- **Keep a mode without the clock.** Two runs on the console are then the same, which made the next point possible.
- **RPCS3 ignores the rounding mode of the PPU's normal floating point.** That alone moved the boy by up to 10 units: with rounding to nearest
  the console gives exactly RPCS3's positions. Compare positions with the PS2 on the console, not in RPCS3.
- **Check that a test changes what it should.** The first rounding test did nothing, because compiled code sets the mode again after each division.

## The first differences from the PS2 game (2026-12-23)

Found by comparing one scripted walk (stage 4, 391 frames) on the console and in PCSX2, and then every word of the boy's record around the frame where
they parted.

- **`LITTLE` on a word that is half of a wider one hides it.** `ACTGetEnvironment` gets a pointer to the upper half of an 8-byte flag word, as a
  structure of bit fields. With `LITTLE` its bytes lay in PS2 order, while the rest of the game reads the 8 bytes as one normal number: bit 32 ("wall
  ahead") arrived as bit 56, and the boy ran into walls 17 frames too long. The bit fields are now declared in reverse order instead, without
  `LITTLE`. Rule: `LITTLE` only where every access goes through that type, or where bytes and shorts overlap; look at each cast to it.
- **Subtracting rounds differently on the PS2.** It first cuts the smaller number off just below the larger one's last bit, so 1 - tiny is 1; the PPU
  gives one step less. In the game's sine table that made 11,477 of 16,385 entries wrong by one or two steps, the one for 90 degrees among them, and
  objects drifted while standing still. `nearest.awk` now adds and subtracts as the PS2 does in Sony's math library. All 16,385 entries
  are then the PS2's (compared in full on the PC, by checksum on the console), and the 4,097 of the arc sine table (PC).
- **Not done for the game's own additions:** one that is exact takes 37.6 ns on the console, a plain one 5.6 (a million in a row, each waiting for the last).
- **Result:** random seed, motions of both characters the same in all 391 frames; Yorda within 0.001, the boy within 0.001 for 180 frames and 0.1 after.

### Applies to SH2

- Anything that builds tables or angles with the PS2's math library needs the PS2's subtraction to match exactly. Rounding to nearest, as SH2 does, gets
  90 degrees right but still 7,638 of ICO's 16,385 entries wrong, by at most two steps (PC).
- When two runs part, dump the whole record on both sides one frame before, and look for values that differ by a factor of 2 or 4: those are flag bits.

## Graphics: the first picture (2026-12-23)

- **Memory for the RSX must come from the system.** `rsxInit` fails on the console with memory from the program's data; RPCS3 does not check.
- **PSL1GHT's shader assembler drops `SUB`** without a word. Write `ADD R1, R1, -R0`. Look at the instructions it made (RPCS3 can log shaders).
- **PS2 filtering can be matched exactly** in a pixel program: read single pixels and do the PS2's whole-number steps with `FLR`, adding a little (1/512) before each
  so that float errors do not cross a whole number. Checked on the console: 0 pixels different.
- **Work out such formulas from pictures.** The drawn and the shown picture of one frame, from PCSX2 save states in software mode, settle rounding questions in minutes.
- **RPCS3 needs less memory** here with the shader mode "Legacy Recompiler (single-threaded)": 1.1 GB instead of over 2.
- **RPCS3 does not see what the CPU writes into a picture the RSX drew.** Test such things on the console.

## Graphics: 2D from the PS2's own lists (2026-12-23)

- **PSL1GHT loses its place** when the command buffer goes on to the next part: `rsxLoadVertexProgram` and others keep the old write place in a register. A few
  commands a frame can get away with it. Check for room yourself before each group of commands (`screenRoom` in `ps3/src/screen.c`).
- **Measure what a full-screen pass spends its time on before changing it.** The copy before each exact blend was almost free; the pixel program's length was everything. What helped: drawing only
  where something changes. Change between old and new every frame in one program: one launch gives both times and shows any difference.
- **Packets may begin 8 bytes off a quadword.** The PS2's DMA drops the lowest 4 bits of an address, and ICO's packets allow for it with empty words at both ends. Never skip such data:
  every second texture lost its settings that way, and nothing said so. A reader that leaves something out should report it.
- **A missing layer can be a wrong mipmap.** ICO's mist is almost black in its largest size and bright in the smaller ones. Look at all sizes, and at TEX1, before doubting the data.
- **8-byte numbers are kept low word first in the PS3 build** (`ptr32.cc`): read GIF tags as words.
- **Packets run into each other.** ICO sends a packet one quadword short on purpose or by mistake, and the next packet's head fills it. Read the lists as one
  stream, as the PS2 does, not packet by packet.
- **Read every packet form.** One skipped form (REGLIST) made the rest of the frame vanish without an error.
- **PS2 bilinear filter:** 4-bit weights; across first, then down, each step rounded down. Texture times colour / 128, rounded down.
  Confirmed on a real PS2.
- **Texture positions fall a hair short on a real PS2** when a sprite's size (in 1/16 pixel) is not a power of two: every pixel past the start edge that should land
  exactly on a 1/16-texel step uses the step below. PCSX2's software renderer does this only by chance. With the rule, 0 pixels of six sprites differ from the real PS2;
  without it up to 1,616 each. The port does not have it yet. Not tested: triangles, ST coordinates, flipped sprites.
- **An emulator is a reference only until the console can be asked.** The port matched PCSX2 in every pixel and both were wrong in about 4% of them.
  Pixels have their middle on whole numbers, so the RSX needs half a pixel more. Points go to the nearest pixel, half up.
- **The random seed explains noise.** With the seed from the recording, every point of the PS2's picture could be predicted, which settled how it rounds.
- **PAL game, 50 or 60 Hz:** make sure a recording is in the right mode. At 50 Hz the picture has 512 lines and everything sits lower.
- **Write to the RSX's memory only on whole multiples of the write's size.** An 8-byte write to a 28-byte vertex stopped the console's thread without a word; RPCS3 allows it.
  The compiler makes such writes from an ordinary structure copy. Make vertices a multiple of 8 bytes, build them in normal memory and copy.
- **Round texture colours to whole numbers before calculating with them** (times 255, plus 0.5, `FLR`). Without it the console had 0.6% of a screen's pixels 1 or 2
  too dark where RPCS3 had none. Exact in RPCS3 says little about exact on the console.

## Graphics: rooms from the PS2's own lists (2026-12-23)

How it works: `gs.c` reads the same lists as for 2D. The data the game sends to VU1 (matrix, lights, vertices) goes to an RSX vertex program (`mesh.vp`); VU1
itself is not simulated. Each packet of vertices is turned into RSX vertices once and kept until the game changes it.

- **Clearing two variables with one `memset` only works in the PS2's memory layout.** `itou_boss_gflag_init` clears one variable and the one after it. In the port, camera
  variables came after it: the zoom became 0 and the title's castle disappeared. Look for sizes that are the sum of two variables. A value that changes without anyone
  writing it: watch the address, not the variable.
- **Depth:** the PS2's 32-bit depth is about 1 / distance with the largest number nearest, so distant things need many small steps. The RSX's float depth buffer keeps them; its
  24-bit whole-number format would not.
- **Fog through a palette:** the game reads bits 16 to 23 of the depth as a picture with 256 colours. On the RSX: a pixel program reads the depth buffer as an ARGB
  texture (exponent in alpha, mantissa in red and green), works out the PS2's number and looks the colour up.
- **Colours made by the CPU are in another byte order than colours from the disc.** The same conversion for both gives wrong colours and full fog.
- **Colours are blended without perspective on the PS2**, with perspective on the RSX. Send them times w and divide by w in the pixel program.
- **Mipmaps:** the PS2 picks the size from the distance alone, log2(w) + K, not from the slope as the RSX does. `TXL` takes that number.
- **A function called with an argument missing** (`mc_TransMicroCode`) works on the PS2 because the register still holds the right value. On the PS3 it does not.
- **PSL1GHT's copies on the RSX:** `rsxSetTransferImage()` uses a format without alpha: on the console every alpha in the copy is 255, RPCS3 keeps the old one. `rsxSetTransferData()` hung
  the game (an endless loop in it). `rsxSetTimeStamp()` sends a wrong address (RPCS3 stops). Use `rsxSetTransferScaleSurface()` with A8R8G8B8, and write the time stamp's two words by hand.
- **RPCS3 and the RSX's byte copy (NV0039):** with it the picture came out wrong in RPCS3 (about 8% too bright); not tried on the console.
- **A test version that saves the pictures in between, run on both,** showed in one console run which step was different.
- **PSL1GHT's `cgcomp -a` makes wrong programs without a word** from `SUB`, numbers in the text, `ATTRIB` names and two different constants in one instruction.
  List what it made and read it.
- **Textures must start on a multiple of 128 bytes** in the RSX's memory.

Known differences:
- Triangles that reach behind the camera: some of the PS2's programs leave them out whole, the RSX cuts them.
- When the game leaves out a texture's largest size to save memory, it can ask for smaller sizes without giving their address. The PS2 then shows parts of another texture in
  the distance; the port stays with the size that is there. Seen in the first room.
- Mipmaps are smoothed by the RSX itself, with finer steps than the PS2's 4 bits.

## Graphics: animated characters (2026-12-23)

Each point of a body follows up to two bones. The game sends the bones (up to 60) for each picture; the points stay the same. `body.vp` blends them on the RSX,
as the PS2's `cluster` program does. Cloth (`mesh`) uses the same program with one bone that changes nothing; its points are copied anew for each picture.

- **`cgcomp -a` cannot write a number chosen by the vertex** (`c[A0.x]`): it drops the operand without a word. Way around: write the bone as fixed numbers and set bit 1 of
  each instruction's last word after loading ("add A0 to the place"). `start()` in `gs.c` does it.
- **At most 1024 words are free in the command buffer after `screenRoom()`**, so 60 bones go in parts of 64 numbers.
- **Texture mode DECAL:** the texture's own colours, no light. Ico's cloth uses it.
- **Compare moving pictures only after lining up the frames.** The port and the recording start at different counts, and the controller script must start its walk at the
  same moment. The recorded random seed gives the offset, the position shows whether the walk
  starts at the same moment. Here: recorder's frame = port's frame + 93, for state and pictures alike. (A walk begun one frame off first made the pictures look like +94.)
- An earlier note that the emulated PS2 "drops frames" was wrong: two recordings of the same walk are equal in every frame; the recorder only reads the counter late at times.
- **RPCS3 is not the reference for motion.** After a few seconds of running, Ico is up to 3 units from the PS2's place in RPCS3, but only 0.1 on a real PS3.
- **Compare pictures from runs without `TIMED`:** with it, loading takes real time, and the room opens at another frame each time.

## Graphics: drawing to other places, blur and shadows (2026-12-23)

- **One RSX picture for each place the game draws to** (FRAME's address and width), kept between frames, and found again when the game reads it as a texture. A texture stored in the same
  place ends it, and the other way round. Places that only partly overlap are not noticed.
- **The PS2 rounds a blend down, the RSX to nearest.** Over a whole picture that shows: without the rounding, the first room is 12% too bright. Large see-through sprites are therefore
  calculated in `exact.fp` from a copy of the picture; small ones use the RSX's blending.
- **Subtracting by running over 255:** with COLCLAMP 0, adding 252 takes off 4. ICO counts the sides of shadow volumes that way. The RSX stops at 255, so those are drawn in two rounds,
  first all that add, then all that take off.
- **TEXA's AEM** (no alpha where a texture is black) needs a pass of its own when the texture was drawn (`nonzero.fp`): it has to happen before the bilinear filter.
- **The test of the picture's alpha (DATE)** does not exist on the RSX. Large sprites test it in `exact.fp`; models use the stencil, marked from the alpha before the first of them.
- **Skipped draws hide other differences.** Once the port drew everything, the language menu turned black for 165 frames: the game holds and dims the picture while it looks for a memory
  card, and the port still says there is none.
- **Record on the console, replay without drawing.** With screens counted only where the game waits for one, a session of 6 minutes repeated to the last random number. Leaving out
  the drawing until shortly before the interesting frame makes a replay about 2.7 times as fast and does not change the game.
- **A frozen RSX: look for a list read wrongly first.** Wait for the RSX after each draw of the bad frame, and print each draw before it is sent. Ours had a target 0 pixels wide. The
  console cannot end a program whose RSX hangs; it must be restarted, so check such values before sending them.
- **Bit fields for hardware words** (Sony's `sceGifTag`, `sceGs...`) have their first field at the other end on the PPU: search for every structure that is laid over a packet.

- **Such a count belongs in the RSX's stencil** (2026-12-27; replaces the two rounds above). `GCM_INCR_WRAP` and `GCM_DECR_WRAP` run over as the PS2 does, so the order does not
  matter, each side is drawn once, and no colours are read or written. Sides that count down are stored from the other end of the vertex buffer and drawn as a second group.
- **The stencil can be read as a picture:** it is the lowest byte of the depth buffer (blue, with A8R8G8B8 over Z24S8). The pass that prepared the shadow picture anyway reads it, so nothing is added.
- **Two rounds with colours lose counts below 0,** a few pixels in half of the pictures compared; the stencil keeps them, as the PS2 does.
- **Set the stencil's write mask to 255 before clearing it,** if another user of the stencil sets fewer bits. (Taken from the GL rule; not tested on its own.)

- **Test pixel programs on the PC** (`ps3/tests/programs.py`): a small interpreter runs the old and the new program on the same random pixels. It found nothing wrong here, caught three planted
  faults, and the console then gave the same pictures to the pixel. It cannot show the RSX's own rounding.
- **A program can use its inputs (`fragment.texcoord[n].x`) directly,** also two parts of the same one in an instruction, but not two different ones. No copy into a register is needed.
- **But never in a `MUL`:** `cgcomp -a` then sets the top bit of the instruction's last word (`bfe1...`, not `3fe1...`), which seems to turn off the correction for the
  distance. Full-screen rectangles look right (w is 1), models are wrong, in RPCS3 and on the console alike. `MAD`, `ADD`, `MOV`, `LG2` and `RCP` are fine;
  `ps3/tests/programs.py` refuses the bad form.
- **Before making a slow program shorter, count how often it draws.** The mist was slow because each model was drawn twice, for the PS2's alpha test whose failing pixels still write
  colour. Shorter programs, smaller textures and less smoothing saved almost nothing. Knowing the lowest and highest alpha of a texture and a model often shows that one draw is enough.
- **The RSX's pixel counter stops at 2^32.** Set it to 0 (method 0x17C8, value 1) before each measurement.
- **Log each full-screen draw with its settings and time.** Totals by kind hid that several were plain clears, or black layers that change only the alpha: 0.76 ms each at 960x720 with a
  pixel program, next to nothing with `rsxClearSurface()` and a scissor (it can also clear the alpha alone).
- **Join layers that always follow each other:** Ico's three shadow layers in one program need the picture, its copy and its test once.

## Full-screen effects on the SPUs, and 720p (2026-12-24)

- **Leave the game at its own size and scale only in the drawing code** (`ps3/src/size.h`). ICO's cutscene cameras multiply the picture's width in twice, GS addresses are fixed, and five
  gameplay checks ask whether something is inside the picture. Scaled only when drawn, none of that changes.
- **PS2-exact passes over the whole picture suit the SPUs.** Smooth each line of the texture sideways once, then mix two such lines: the same whole numbers as on the PS2, for a fraction of the
  RSX's time. Rooms, models and many small sprites stay on the RSX.
- **Measure what an SPU does, not only how long the answer takes.** Times in steps of about 1 ms looked like waiting; a second clock around the work itself showed slow loops.
- **SPU loops:** no choices inside, one loop for each common case, 8 pixels at a time. 3 times as fast as the plain version. Such arithmetic in GCC's own vectors also runs on the PC, for
  tests (`ps3/tests/pixels.c`).
- **Never leave the RSX waiting for SPUs that are gone:** every way out of the program calls `effectsEnd()` first.
- **Compare before and after in the same frames of a replay**, not the medians of two groups: scenes differ more than the change.

## Movies (2026-12-28)

- **Keep the game's player and replace the library under it.** ICO's player only needed a few lines changed; the rest is Sony's calls (`sceMpeg*`) written anew on `libvdec`,
  and the DMA registers of the PS2's decoder as plain memory. The timing, the pausing and the start of the sound then stay the game's.
- **Also test with Sony's own decoder in RPCS3** (`Libraries Control: - libvdec.sprx:lle`). RPCS3's replacement copies its input at once, so it hid that we wrote into a buffer the
  decoder was still reading. Sony's then lost pictures or gave none at all, which on the PS3 would have looked like a hang.
- **A buffer handed to the decoder is free only after its "done" message,** not even its first four bytes before.
- **Compare what the player shows with ffmpeg's picture of the same number,** half pictures included: it finds a skipped picture that looks right to the eye.
- **Compare the sound block by block** with the file's: each repeated or missing piece shows where the player was late.
- **The missing lines and the scaling are pixel programs** (`movie.fp`, bwdif; `cubic.fp`): during a movie the RSX has nothing else to do.
  Against ffmpeg's bwdif the result differs by 0.5 of 255 on average. Measure on your own film first: on ICO's trailer bwdif gains 1 to 3 dB in calm shots, nothing in fast ones.
- **PSL1GHT's `cgcomp -a` drops numbers written in a pixel program (`{0.5, ...}`) without a word** and turns `CMP` into something else. Pass numbers in through the corners (texture
  coordinates), use `SGE`/`SLT` with `MAD`, and check that the output has as many instructions as the source.

## The drawing list on a second PPU thread (2026-12-28)

- **Translate the list beside the game, as the PS2's DMA reads it beside the game.** The PS2 game is already made for that: two of each thing that changes, memory freed later, `sceGsSyncPath` before
  anything risky. Make that call real and little else is needed. In ICO's opening: 28.8 FPS instead of 23.2, 3.3% late frames instead of 28.4%.
- **A list that is late must answer "busy", not hold up the game's vsync thread.** Check first what the game does then: ICO tries again at the next screen, but resets the GS after eleven.
- **Each thread gets slower** (the list by about a quarter), as both share one core.
- **In runs that must repeat exactly, wait for the list each time**; compare old and new there, and the timing on the console.
- **An empty process list proves little:** look for the game by its own name (`..._main_EBOOT.BIN`) and at whether its log ends properly before calling it a crash.
- **Look at what the game sends right after it frees memory.** At a room change ICO still sends one list of the old room; the PS2's slow disc made that safe, the PS3's fast one froze the RSX
  after 107 scenes. Wait for each list while a room changes.
- **Test such a thread with every list as late as the game allows** (`LATE=1`), not with luck: the fault that took the console 38 minutes then shows in the first room change with models, the same in each run.

## When the RSX waits for an SPU (2026-12-29)

- **Draws that cost the same whatever their size on the screen are waiting, not drawing.** Room 19's mist: 17 groups at 1.9 ms each, large or small; the SPU that writes their commands was the slow part.
- **Compare what the SPU program writes, on the PC, with old and new code on the same input.** That is exact and needs no console; pictures of two runs differ as soon as anything in the scene moves by chance.
- **Before using an old recording's pictures as a reference, compare the game's state in both logs.** Work on other parts (sound, threads) can shift it by some frames.
- **"RSX time" includes its waiting for the PPU's commands.** Compare it with the time the list's thread worked before calling the RSX the slow part; in room 31 it was the thread.
- **Keep large data out of tables that are searched often,** and look at how a table grows over a long session: ICO's texture table made every room slower the more rooms had been visited. A test that starts at the slow
  room hides that.
- **Write vertices that change each frame to main memory, not to the RSX's own,** and only what the draw needs. ICO's shadow volumes: 1.1 MB a frame in 8-byte writes to the RSX's memory took the PPU 14 to 15 ms; places alone
  in main memory about 3.
- **A kind of draw that looks slow can be the place where the RSX waits:** the blended models "took" 16 ms until the shadows after them were made faster, then 4.6.
- **Hand-written assembly in the game can overwrite the compiler's registers** (a register named in the text but not in the list of changed ones). C that does what the source means then differs from the PS2. Search the compiled game for it:
  after each such write, is the register read before it is written again? In ICO 1 of about 50 blocks.
- **Before leaving a pass out because "it adds nothing", look at everything drawn between its first and last command,** in lists of several scenes. ICO's glow is also the place where bright openings are drawn.
- **A second depth buffer** (ZBUF with another address than the picture's) is easy to miss: the small picture looks right, and only what reads the depth later is wrong.
- **One exact frame from every room finds more than many frames of one room.** Save a wide window of frames on our side (loading shifts the match by up to 100), and treat a match at the window's edge as none.
- **Times 0 hides reads past an array on the PS2.** Animations that hold their last key read the one behind it and multiply it by 0. The PS2 has no "not a number", so the result is 0 there and wrong here. Look at every "next = this + 1" in the
  interpolation code; a door at rest in the wrong position is what it looks like.
- **Follow up every "not yet" line in the log, also old ones.** One of them was a whole effect missing, in a scene that the chosen frames did not cover.
- **Set `rsxTextureOptimization(rsx, unit, 0, 0, 0)`.** By default the RSX mixes two sizes of a texture by a shortcut that looks coarser and changed a wall's brightness by 2.6 of 255. RPCS3 does not show it. No cost measured.
