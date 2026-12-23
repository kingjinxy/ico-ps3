# ICO PS3 port: how the PS2 is used, and where each part goes

Companion to [PLAN.md](PLAN.md), which has the goals and steps. Based on reading and searching the PAL source
(`ico2/`, about 298,000 lines). Nothing here has been run or profiled yet.

## How the game uses the PS2

| PS2 part | What ICO does with it | Where |
|---|---|---|
| EE core | Nearly everything: scripts (102k lines), actors and AI (`fumi`, 75k), objects, animation, physics (`sugipon`, 45k) | `script/`, `fumi/`, `sugipon/`, `omori/` |
| Kernel threads | Main, sound, disc, stage loading, memory card, subtitles and idle; a vblank message paces the frame | `common/src/main.c`, `fumi/ios/` |
| VU0 | Macro mode only (inline instructions); no VU0 microprograms found. Sony's math library is called about 2,200 times | `seki/src/Matrix.c`, `quaternion.c`, `Shadow.c`, `sce/libvu0` |
| Scratchpad | Fast work area for matrices, particles and a few other loops | 12 files |
| VU1 | Five programs: `mesh`, `cluster` (weighted vertices), `normal_c` and `normal_l` (lighting, clipping), `particle` | `vusrc/` |
| DMA and VIF1 | The frame is built as 13 priority lists, double-buffered, chained and sent in one kick | `seki/src/DisplayList.c` |
| GIF and GS | 512-wide picture. Shadow volumes, fog through a palette, reflections, motion blur, anti-aliasing, film grain, fades | `seki/src/GsBase.c`, `GifPacket.c`, `Shadow.c`, `ZFog.c` |
| GS memory (4 MB) | The game places textures itself, many with palettes | `seki/src/Texture.c` |
| IPU | Movies, through Sony's MPEG library | `ito/mpeg/` |
| IOP and SPU2 | Loadable modules for pad, memory card and sound (the sound driver is `SNDN2DRV`); sound banks, streamed audio, 3D volume, reverb | `fumi/sound/`, `sce/libsndn2` |
| Disc | One 867 MB archive (`DATA.DF`), streamed and decompressed | `fumi/ios/cdvd.c`, `inflate.c` |

The PS2-specific code is concentrated: `seki/` (29k lines), `fumi/ios/`, `fumi/sound/` and `ito/mpeg/` hold most of it.
The math calls are the exception, spread over about 100 files.

## Where each part goes

| PS2 | PS3, first version | Later, if measurements say so |
|---|---|---|
| EE core | PPU, the C as it is | Speed up the slowest functions |
| EE FPU rounding | PPU FPU set to round toward zero; check code that relies on having no infinity or NaN | |
| VU0 math | One plain C version of the library and inline code | AltiVec (rounds to nearest, so results differ slightly) |
| VU0 batch work (shadows, cloth, background animation) | Same C on the PPU | SPU jobs |
| Scratchpad | An ordinary static buffer | SPU local store for work moved there |
| VU1 programs | ICO's own programs, run by the VU1 emulator or translator from the Silent Hill 2 port | Native: mostly RSX vertex programs |
| DMA and VIF1 | Walk the game's chains in software | Removed, once drawing is taken over higher up |
| GIF and GS | Existing GS-to-RSX code from the Silent Hill 2 port | RSX calls from the game's own drawing functions |
| GS memory | Whatever that code does | Textures converted at load; effects use RSX render targets |
| IPU movies | Skipped | SPU decoder, or convert the movies beforehand |
| IOP pad and memory card | PS3 pad (with pressure and rumble) and save functions | |
| IOP and SPU2 sound | Silent | Software mixer on an SPU behind the same function names |
| Disc | `DATA.DF` as a file on the hard disk, decompressed on the PPU | Decompression on an SPU |
| Kernel threads | PPU threads behind the `fumi/ios` functions | |

## Decisions that shape the port

1. **Threads run one at a time at first.** The PS2 has one core and runs the highest-priority ready thread. The PS3 runs
   two at once and switches on its own, so the game may have races that never showed on PS2. One shared lock, handed
   over by priority, keeps the old behaviour.
2. **Replace at the game's own functions, not at the hardware.** Threads, disc, pad and sound each have a small set of
   functions to replace. Drawing has two good places: `reg_DispObj` and the packet builders for 3D, `gif_*` for 2D and
   effects.
3. **Drawing goes in two passes.** First the hardware-level path (chains, VU1, GS) to get a correct picture to compare
   with. Then replace it piece by piece, keeping the old path to check each piece.
4. **Convert byte order after decompression**, once per file type. Data built into the program needs no conversion.

## VU0 and VU1 notes

- `Matrix.c` keeps a "current matrix" in VU0 registers `vf4`-`vf7` across function calls, with a matrix stack in VU0
  memory. The C version needs that state as variables.
- `Matrix.c` uses VU0's random number generator. The C version must give the same sequence, or the PCSX2 comparison fails.
- The emulated VU1 path is a reference, not the goal: it gives a correct picture before any graphics code is written, and
  each native program can be checked against it on the same input. Expect it to be slow.

## Order of work

| PLAN.md step | Parts involved |
|---|---|
| 1. Compile | VU0 math in C, stubs for everything Sony |
| 2. Run without picture or sound | Threads, vblank, disc, pad, byte order |
| 3. Check against PCSX2 | FPU rounding, thread order |
| 5. Graphics | Chains, VU1, GS; then native `mesh`, `cluster`, effects |
| 6. Sound, movies, saves | SPU2 replacement, IPU replacement, save data |

## Still to find out

- The frame rate on PAL and how game speed depends on it.
- Whether RSX clipping makes the clipping in `normal_c` and `normal_l` unnecessary.
- Whether the weighted-vertex data of `cluster` fits an RSX vertex program.
- How much of the Silent Hill 2 graphics code works unchanged: ICO may use GS features that SH2 does not.
- Whether the game's memory pools need to grow for 8-byte pointers.
