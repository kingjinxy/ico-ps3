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
