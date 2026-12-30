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

## Frame rate

The PAL game has a 60 Hz mode, chosen at boot or from the save data. That mode is the only one the port supports
(decided 2026-12-23): it is always on, the 50/60 Hz question at boot goes, and a 50 Hz setting in save data is ignored. The PS3's own output
is a separate matter, see "Screen output" in `PS3-PORT.md`.

1. **First: 30 FPS, 33.3 ms a frame.** This is the game's own 60 Hz mode (`systemStatus[0]` = 0, frame step `systemStatus[1]` = 2),
   so its behavior can be checked against the PS2.
2. **Later, if the PS3 can handle it: 60 FPS, 16.7 ms a frame.** Frame step 1, the game really running at 60 (the user's preference,
   2026-12-23). The game's debug menu offers it, and 348 places in 66 files of the PAL code scale with it. The retail game never uses it, and some PAL
   code assumes step 2 (for example `StageAnimation.c`, line 1626), so each such place has to be found and fixed. It changes behavior by design: keep it a
   separate option, and keep 30 FPS as the reference. If it does not fit: draw a picture in between. See `docs/60fps.md`.

## What has to change

| PS2 part | Size in the game code (`ico2/`) | PS3 replacement |
|---|---|---|
| Inline assembly (VU0, 128-bit) | 20 files, mostly `Matrix.c` and small math helpers | C first, AltiVec where measured to matter |
| Sony's VU0 math library | ~2,200 mentions in 107 files; the library itself is in `sce/libvu0` | one C version of the library |
| Bitfields | ~450 in 60 files | check each: the PS3 compiler lays them out from the other end |
| Pointers | 4 bytes on PS2, 8 with this toolchain | done: a compiler plugin (`ps3/ptr32.cc`) makes them 4 bytes |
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
2. **Run the game logic without graphics or sound.** Add threads (done), vblank timing, disc reads (done) from the user's own image and
   scripted pad input (done). Run in the 60 Hz mode at 30 FPS. Convert data as each file type is reached (done up to the first room). Works on the
   PS3 since 2026-12-23. The clock runs at 59.94 Hz on the PS3.
   *Done when:* a new game starts, reaches the first playable room and follows scripted input on the PS3.
3. **Check it.** Play the same input in PCSX2 (accurate settings, PAL disc in its 60 Hz mode) and compare game state at chosen frames: position,
   animation, random seed, flags.
   *Done when:* the state matches, or each difference is explained and written down.
4. **Measure.** On the PS3, time the game logic per frame.
   *Done when:* the time per frame is written down, with the slowest parts, against 33.3 ms and 16.7 ms.
5. **Graphics.** A firm goal, and probably where the most carries over to Silent Hill 2. The game still builds PS2
   graphics data at this point. Decided 2026-12-23: draw natively on the RSX from the game's own drawing functions, using the
   source, not through Silent Hill 2's VIF/VU1/GS-to-RSX code. That leaves no PS2 graphics emulation to pay for each frame.
   Nothing shows until enough of it is written, so check the picture against PCSX2. Compare the SPU and the RSX on
   one piece of work (stage 6).
   Stages (2026-12-23), at the PS2's picture size first so that pictures can be compared, 720p after stage 5:
   1. Screen output, clearing, and saving the picture of the same game frame on the PS3 and in PCSX2. Done 2026-12-23, on the console. The PS2's original
      look (224 lines) is the default, so that pictures can be compared to the pixel; all 448 lines may become an option.
   2. Textures, text and 2D. *Done when* the title screen looks right. Works on the console since 2026-12-23; texts equal PCSX2's to the pixel there. The title's castle and logo are 3D and glow effects, so the whole title screen moves to stages 3 and 5.
   3. Rooms and fixed objects with light and fog. *Done when* the first room can be recognized. Works on the console since 2026-12-23: the first room and the title's castle, with light, fog and mipmaps.
   4. Ico and other animated characters. *Done when* Ico looks and moves in the first room as on the PS2. Works on the console since 2026-12-23: pose and place as on the PS2; shadow and blur are stage 5.
   5. Shadows, reflections, blur, fades and the rest. *Done when* the first room matches PCSX2, with the known differences listed. In RPCS3 since 2026-12-23: drawing to other targets, motion blur, anti-aliasing, glow, shadows. The first room works on the console too, shadow included, at 25.5 ms per step (limit 33.3). The title with its mist works on the console since 2026-12-24, at 31.0 ms per step; particles are not compared with the PS2. Left: reflections, fades, blending by pixel (PABE). The game's own softening (motion blur and `gsb_antiAlias`) stays the default; MSAA, FXAA and SMAA were compared on 2026-12-23 and may become options later, with 720p.
   6. Measure, then save RSX time (user, 2026-12-24). First the simple savings in the exact blends: done 2026-12-24, 4.7 ms less at the title, 3.5 to 4.1 in the first room, same pixels. Then the full-screen
      effects on the SPUs: motion blur and softening since 2026-12-24 in the normal build (user), exact, 1.5 ms less a frame at 512x448 and 5.5 at 960x720 (median over a replay with title, intro and play). Glow stays on the RSX,
      where its many small passes are cheaper. **Division of work (user, 2026-12-24):** the SPUs do what must be exact, the RSX what is less particular to the PS2.
      Shadow volumes: counted in the stencil since 2026-12-27, each side drawn once: 2 to 4 ms less in stages 40, 42, 43 and 45 (mean, 512x448), 14 in the
      heaviest frames of stage 40. At 960x720 6 to 7 ms, stage 40 14 (mean); its heaviest quarter of frames 118 to 79 ms. `COUNT=0` with `ps3/tests/console.sh` builds the way before.
      Single-colour layers and Ico's shadow in programs of their own since 2026-12-27, the same pixels: 0.7 ms less at 512x448, 2.3 at 960x720 (median).
      For the 720p mode: sprites leave out the picture's first column at 960 wide, as `add()` moves everything by half a game pixel, not half a real one.
      Mist drawn once instead of twice where that is the same, since 2026-12-27: 0.7 ms less at 512x448, 2.8 at 960x720 (median), 8 in stage 40; over 33.3 ms now 1% and 87%.
      Solid rooms drawn once too, since 2026-12-27 (the check did not know the game's test "more than 96"): 1.2 ms less at 512x448, 3.4 at 960x720 (median, after the dust in session 2: 10.6 and 23.3 ms).
      Characters and cloth too, since 2026-12-27: a small gain (10.35 and 23.2 ms). Motion blur, glow's large sprite and softening on the SPUs hold the RSX for 6.0 ms a frame at 960x720 and 2.2 at 512x448, copies included,
      since the first two have fast loops too (7.4 and 2.7 before); 5.7 and 2.1 with texels picked by table. SPUs writing to the RSX's memory themselves were slower. RSX median now 21.4 and 9.7 ms.
      Models of one colour without light have a shorter pixel program (`layer.fp`) since 2026-12-28: only 0.16 ms less in stage 40 at 512x448, nothing at 960x720, as its mist waited for its 256x256 texture. Grey textures with one byte for each texel, the same day: 1.0 and 1.6 ms less there (median). RSX median now 20.3 and 9.1 ms.
      Pictures larger than 512x448 count their shadow volumes at that size, since 2026-12-28: 9.9 to 3.7 ms in stage 40's cage scene at 960x720, its frames over 33.3 ms there 284 to 143 of 585.
      **Later options, off by default** (user, 2026-12-28): anisotropic filtering, together with the anti-aliasing options, once the frame times are safe. It needs model programs in which the RSX chooses the texture size itself,
      and smaller copies made at load: 90% of the logged model draws use textures with only their full size. To try first: 4x at 720p, 4x or 8x at 1080p. Cost not measured.
      Plain clears and alpha-only layers by the RSX's own clearing, since 2026-12-27: 0.8 ms less at 512x448, 2.4 at 960x720 (median); over 33.3 ms now 2 of 684 frames and 84%.
      Fog in one pass instead of two, since 2026-12-27: 0.6 ms less at 512x448 (the same pixels), 2.0 at 960x720 (a little different, finer); over 33.3 ms now 3 of 684 frames and 75%.
      Sprites without depth drawn once too (dust near the camera), since 2026-12-27: frames 10339 to 10394 of session 2 took 69.0 ms (median), then 41.7; drawn only where it adds something (`sprinkle()`) 24.4, at most 30.5. An SPU finds where and writes the RSX's commands (`spu/strips.c`): 0.3 ms of the PPU, 4.3 without it. It takes the sixth SPU. At 960x720 with Zcull 53.3 ms, 36.7 with a program of its own that reads a copy smoothed before (`dust.fp`) and with the first pass, which only stores alpha, done once for all groups; the same pixels.
      Left: models with pixels on both sides of the alpha test are still drawn twice. At 960x720 (39.0 ms, median) every stage but 3 is still over 33.3 ms, so 720p needs much more, not only in the mist.

   **Paused on 2026-12-28 (user), to go on later.** In place: 2D, rooms, light, fog, characters, cloth, shadows, blur, glow, softening, particles. Drawn so far: the title and stages 1, 3, 40, 41, 42, 43 and 45. To go on with, in this order:
   fades and PABE (seen once, frame 513); the title's real-time scene against the PS2 (below); reflections; particles against the PS2; other rooms, for which recordings of a fight, a cutscene and a heavy outdoor room would help; the real 720p mode.
   Speed after that: laying Ico's shadow over the picture (6.6 ms in the cage scene at 960x720).
   **A test that needs no recording:** left alone, the title takes turns between a real-time scene and the trailer, after 10 s at its menu (`actOpDemo01` and `actTitleReadTimeDemo0` in `ico2/script/src/op.c`). After boot the scene comes first:
   Ico and six other moving figures with a moving camera, a scripted scene, not play. Start skips it. The port has no trailer yet.

   **720p, 4:3 and 16:9 (user, 2026-12-24):** the game stays at 512x448 inside, only the drawing is scaled. In 16:9 nothing is stretched: play shows more at the sides, and cutscenes, already
   1.80:1 between their black bars, are enlarged to fill the screen. The game's own checks for what is in the picture keep their 4:3 limits; culling, fades and other full-screen layers must reach the
   new edges. 16:9 first (user, 2026-12-29; before: 4:3 first). The plan: `docs/720p.md`.
   **Native 1080p** is a long-term goal (user, 2026-12-27), after 720p. Estimated from 512x448 and 960x720: 47 ms of the RSX (median, after the dust in session 2) for 1440x1080 as it is now, so about 30% less for 30 FPS in the median frame, more in the heavy ones.
   Pictures in tiled memory gained nothing at 512x448 and 960x720; try them again at 1280x720 and 1920x1080 if those are too slow otherwise (user). Code: local branch `tiled-pictures`.

   The game's 13 draw lists stay, filled with PS3 draw commands. Every drawn object gets a number that stays the same (`docs/60fps.md`). Shaders in
   assembly; look at Cg again at stage 5. Step 3's comparison goes on in more rooms meanwhile.
   **After the basic graphics work (user, 2026-12-23), not before:** put the real PS2's texture position rule for sprites into the port
   (`docs/lessons.md`, "Texture positions fall a hair short"; about 4% of the language menu's pixels), and a series of GS accuracy tests: small
   drawings of our own, replayed with gs4ps2 on the real PS2 and in PCSX2 and compared pixel by pixel. Triangles, perspective textures, mirrored
   pictures, depth and blending first.
   *Done when:* the first room looks right on the PS3, and question 3 has an answer for at least one VU1 program.
6. **Sound, movies, saves.** Only for a full port.
   Sound started 2026-12-28: `docs/sound.md`. Music and effects play in the game on the PS3. Mixing takes 9% of a PPU thread and no longer slows the game; an SPU later, if 60 FPS needs it.
   **Later option, off by default** (user, 2026-12-28): the reverb at the full 48 kHz instead of the chip's 24 kHz, once the original is compared with a real PS2. Delays doubled and the reflections' filter
   worked out anew, so it is close to the PS2's sound but not the same: a little brighter. Saves the filters down to 24 kHz and back.
   Movies started 2026-12-28: `docs/movies.md`. The PS3's own decoder; each half picture made whole with bwdif, scaled bicubic in 720p. The decoder works on the PS3 (4.1 ms a picture, alone). The game plays the trailer with sound on the PS3 (6 ms of the RSX for each half picture). Left: a look at it on a TV.
   **Later, small** (user, 2026-12-28): no vibration choice in the game's own menus; vibration simply follows the PS3's own controller setting.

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
