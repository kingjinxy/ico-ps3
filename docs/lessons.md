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
