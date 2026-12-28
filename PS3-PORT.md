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
| VU1 programs | Native: mostly RSX vertex programs | SPU where it measures faster |
| DMA and VIF1 | Not needed: drawing is taken over higher up | |
| GIF and GS | RSX calls from the game's own drawing functions; motion blur and softening on five SPUs (`ps3/spu/`), exact | |
| GS memory | Textures converted at load; effects use RSX render targets | |
| IPU movies | `ps3/src/movie.c`: the game's own player on the PS3's decoder; works on the console | Only the title screen's 60 Hz trailer (`advertise.pss`; decided 2026-12-23), which takes turns with a real-time scene there. The two 25 fps copies, 261 MB, are not needed. The PS3's own MPEG-2 decoder, see `docs/movies.md` |
| IOP pad and memory card | Pad: `ps3/src/controller.c`, or a script in `/dev_hdd0/ico/pad.txt` for tests. Memory card: none yet | Save functions |
| IOP and SPU2 sound | Plays on the PS3 (`ps3/src/audio.c`, `mixer.c`) | Own mixer behind the command list that Sony's library sends the sound driver, see `docs/sound.md` |
| Disc | `ps3/src/disc.c`: `/dev_hdd0/ico/DFDATAS/DATA.DF`, the user's own, decompressed on the PPU | Decompression on an SPU |
| Kernel threads | `ps3/src/kernel.c`, all on one PPU thread | Sound, disc and drawing on the second hardware thread |
| Screen refresh | 59.94 Hz. At 30 FPS the PS2 game runs in 240p, about 59.82 Hz, so the PS3 is 0.2% faster (accepted, 2026-12-23) | |

## Decisions that shape the port

1. **The game's threads share one PS3 thread** (decided 2026-12-23). `ps3/src/kernel.c` switches between them by the PS2's
   rules. The same input gives the same run, and stacks stay at low addresses, where pointers kept in an `int` survive.
   Known difference: the screen interrupt never lands in the middle of a calculation, so a loop that waits without a system
   call needs an edit. A screen starts every 1/59.94 s by the PPU's time base. That is checked at system calls and before a frame
   counts as finished, so late frames count. Clearing `kernelTimed` turns the clock off for tests: every run is then the same. If the comparison with the PS2 needs more, the compiler can add a check to every function. The PPU's second
   hardware thread is free for sound, disc and drawing; the user wants to look into using it later.
2. **Replace at the game's own functions, not at the hardware.** Threads, disc, pad and sound each have a small set of
   functions to replace. Drawing has two good places: `reg_DispObj` and the packet builders for 3D, `gif_*` for 2D and
   effects.
3. **Drawing is native from the start** (decided 2026-12-23): RSX drawing at the functions in decision 2, checked against
   PCSX2. The Silent Hill 2 port's hardware-level code (chains, VU1, GS) is not used. See PLAN.md, step 5.
4. **Convert byte order in memory, right after decompression** (`ps3/src/swap.c`, decided 2026-12-23). It costs 12 to 25 ms for each
   stage loaded on the PS3. Data built into the program needs no conversion. 8-byte numbers keep the PS2's word
   order (`ps3/ptr32.cc`), and overlapping fields are marked `LITTLE`. `ps3/tests/width.sh` finds the places that need it.
5. **Pointers take 4 bytes**, as on the PS2, through a compiler plugin (`ps3/ptr32.cc`). The game reaches fields by raw offsets, sends pointers
   through `int`s and loads structures with room for pointers from the disc; with 8 bytes each of those needs an edit.

## Screen output

The game runs at 59.94 Hz only. What the PS3 sends to the TV depends on the console's settings, asked with `videoGetResolutionAvailability`:

1. 720p or 1080: ask for 59.94 Hz (`VIDEO_REFRESH_59_94HZ`).
2. 480: used if available, always 59.94 Hz.
3. Only 576 available (a PAL console on a standard-definition output): that is 50 Hz. Game time must then come from a clock, not from the screen, so
   the game keeps its speed and about one screen in six is not shown. Or stop with a message. Not decided.

Not known: whether a PAL console offers 480 when it is set to 576, and over which cables. Test on a PAL console, or ask someone with one.

## VU0 and VU1 notes

- `Matrix.c` keeps a "current matrix" in VU0 registers `vf4`-`vf7` across function calls, with a matrix stack in VU0
  memory. The C version needs that state as variables.
- `Matrix.c` uses VU0's random number generator. The C version must give the same sequence, or the PCSX2 comparison fails.

## Order of work

| PLAN.md step | Parts involved |
|---|---|
| 1. Compile | VU0 math in C, stubs for everything Sony |
| 2. Run without picture or sound | Threads, vblank, disc, pad, byte order |
| 3. Check against PCSX2 | FPU rounding, thread order |
| 5. Graphics | Native `mesh`, `cluster`, effects |
| 6. Sound, movies, saves | SPU2 replacement, IPU replacement, save data |

## Still to find out

- Which code assumes frame step 2 and would run at the wrong speed at 60 FPS.
- Whether RSX clipping makes the clipping in `normal_c` and `normal_l` unnecessary.
- Whether the weighted-vertex data of `cluster` fits an RSX vertex program.
- Which GS effects have no direct RSX equivalent.
