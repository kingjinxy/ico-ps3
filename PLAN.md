# ICO on PS3: plan

Turn the decompiled PS2 source of ICO (PAL, SCES-50760) into a native PS3 program, and learn what a PS2-to-PS3 port
should look like. The point is the experience: this is practice for the Silent Hill 2 PS3 port, which has no full
decompilation. It is not a promise of a finished ICO port.

## Questions to answer

1. How much faster is the game's C, compiled for the PS3, than the same code statically recompiled?
2. What is the best way to handle PS2 data, which is stored in the opposite byte order?
3. Which PS2 vector work belongs on the PPU, which on the SPUs, and which on the RSX?
4. What can ICO, with its source and symbols, show us about improving the static recompiler?

## Starting point

- **Source:** this repository, a fork of `nathanialf/ico` (from commit `5ebb9a4`). PAL is its base version.
- **Reference only:** `nathanialf/ico-pc`. Look up how it solved a problem; do not start from its code.
- **Target:** real PS3 hardware, with the homebrew toolchain in `~/ps3dev` (GCC 13.2). RPCS3 is for early crash checks.
- The game is about 298,000 lines of C in 225 files, large data and script tables included. No function is left as an
  assembly stub.

## What has to change

| PS2 part | Size in the game code (`ico2/`) | PS3 replacement |
|---|---|---|
| Inline assembly (VU0, 128-bit) | 20 files, mostly `Matrix.c` and small math helpers | C first, AltiVec where measured to matter |
| Sony's VU0 math library | ~2,200 mentions in 107 files; the library itself is in `sce/libvu0` | one C version of the library |
| Bitfields | ~450 in 60 files | check each: the PS3 compiler lays them out from the other end |
| Pointers | 4 bytes on PS2, 8 with this toolchain | fix structures that overlay disc data or assume 4 bytes |
| Threads, disc, pad, memory card, sound calls | few files each | thin layer with the same function names |
| VU1 programs | 5, about 2,500 lines | SPU or RSX (step 5) |
| GS drawing | `GifPacket.c`, `GsBase.c` and the DMA code | RSX (step 5) |

`long` is 8 bytes on both machines, so that one needs no change.

**Biggest risk: byte order.** Every table and file from the disc needs its numbers swapped, which requires knowing each
format. Preferred approach: convert once when loading, so the game code runs at full speed on native data. `ico-pc` never had
to do this, but its table descriptions list many of the field layouts.

**Floating point:** the PS2 rounds toward zero. The PPU's normal floating-point unit can do that; AltiVec cannot (it
only rounds to nearest). SPU single precision also rounds toward zero, which suits VU work.

## Steps

1. **Compile.** Build `ico2/` for the PPU with stubs for the Sony libraries. Replace the inline assembly with C.
   *Done when:* everything compiles and links, with a list of every stub.
2. **Run the game logic without graphics or sound.** Add threads, vblank timing, disc reads from the user's own image and
   scripted pad input. Convert data as each file type is reached.
   *Done when:* a new game starts, reaches the first playable room and follows scripted input on the PS3.
3. **Check it.** Play the same input in PCSX2 (accurate settings, PAL) and compare game state at chosen frames: position,
   animation, random seed, flags.
   *Done when:* the state matches, or each difference is explained and written down.
4. **Measure.** On the PS3, time the game logic per frame.
   *Done when:* the time per frame is written down, with the slowest parts.
5. **Graphics.** A firm goal, and probably where the most carries over to Silent Hill 2. The game still builds PS2
   graphics data at this point. First feed it to the existing VIF/VU1/GS-to-RSX code from the Silent Hill 2 port to get a
   correct picture. Then replace one VU1 program natively, on the SPU and as an RSX vertex program, and compare the two.
   After that, use the source to find drawing that can skip the PS2 formats altogether.
   *Done when:* the first room looks right on the PS3, and question 3 has an answer for at least one VU1 program.
6. **Sound, movies, saves.** Only for a full port.

## Side track: the recompiler

ICO works as an answer key for PS2Recomp: real function names and C source behind a matching executable. This does not
depend on the port's progress, and it needs the executable from the disc.

- **Speed (question 1):** pick about ten functions (math first, then script and animation). Compare the source, the PS2
  instructions, the generated C++ and the PPU code. On the PS3, time each one recompiled and compiled from source, on the
  same captured input.
- **Correctness:** run both versions on the same input and compare the results. A difference is a recompiler bug, or a
  float or compiler difference between the two builds.
- **Finding functions:** hide the symbols, run PS2Recomp's analyzer, and compare its function list with the real one.
  Lower priority: searching retail Silent Hill 2 for the prototype's functions is a more direct first step.

Fix what these find in the recompiler, measure again on ICO, then on Silent Hill 2.

## Lessons file

Keep `docs/lessons.md`. After each step, and each side-track result, note what we learned, what applies to Silent Hill 2
and what was specific to ICO.

## Rules

- Same result as the PS2 game; record every known difference.
- Keep PS3 changes separate from the original code where practical, so fixes from upstream can still be merged.
- Measure on the console before and after each optimization.
- No disc images, executables, extracted files or recompiler output in git. This fork is on GitHub, so check before every push.
- The MIT license covers the decomp authors' own work, not Sony's game.

## Needed before step 2 and the side track

- A disc image made from the PAL disc. It must match `SCES_507.60` in the decomp's checksum check.
- Disk space: about 8 GB is free on the PC. The source and a PS3 build are small, but the disc image is not.
