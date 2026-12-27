# Can the port run at 60 FPS?

2026-12-23. Yes, most likely. There are two ways: running the game itself at 60, or leaving it at 30 and drawing a picture in between.

| | A: the game runs at 60 | B: the game stays at 30, the picture runs at 60 |
|---|---|---|
| How | The game's own frame step, `systemStatus[1]`, goes from 2 to 1 | Each game frame is drawn twice, the second time halfway between two frames |
| Behavior | Changes; every room needs testing | Unchanged, and can still be compared with the PS2 |
| PPU, game logic | Twice as much | As now |
| RSX | Twice as many pictures | The same |
| Input delay | About one 60 Hz frame less than now | Up to one 30 Hz frame more than now |
| Work | Small to start, long to finish | In the renderer, which is not written yet |

**Direction (user, 2026-12-23): A if the PS3 can handle it, otherwise B.** A changes behavior by design, so 30 FPS stays the default and
the reference for comparing with the PS2, and A is an option. B is the safe way back: it leaves the game as it is.

## Is there enough time?

Measured on the PS3, without drawing and sound, on one PPU thread:

- First room at 30 FPS: 5.5 ms a frame on average, 7.1 ms at most.
- First room with A: 5.4 ms a frame on average, 7.3 ms at most, of the 16.7 ms there are. So a frame costs the same and there are twice as many:
  A uses about a third of the PPU thread in this room.
- Part of it builds PS2 graphics data (about 40% on the PS2), which a native renderer replaces or shrinks.

Not known yet:

- **Other rooms.** On the PS2 (PCSX2, 9 stages, nobody playing) they took 4.6 to 12.5 ms. The first room was not among them. If it is an average one,
  the heaviest of them takes about 7 ms on the PS3; if it is as light as the lightest, about 15 ms, which is too much for A. Fights were never measured.
- **Drawing.** Nothing is drawn yet, so the RSX's time and the PPU's time to feed it are unknown. Both ways need every picture within 16.7 ms. The
  shadows and the glow are the likely problems.
- **Loading.** While the game loads, some frames take 130 to 150 ms on the PS3, and up to about 440 ms when a stage starts. Both ways stutter there, as
  30 FPS does. B hides nothing: without a new game frame there is nothing to draw in between.

## A: the game's own frame step

The developers planned for it: their debug menu switches the frame step between 1 and 2, the PAL code uses it in 348 places in 66 files, and the
waits in scripts are given in 60ths of a second and converted. The 50 Hz mode uses the same calculation at 25 FPS, so it was tested, but never at 60.

Tried in RPCS3 and on the PS3 with the same scripted input: the game runs from the start to the first room without a crash. Ico walks at the same speed.
He is 5 to 50 units off in the first five walks and about 300 after twelve, since small differences add up.

What goes wrong (found by reading, not a full list):

- **Animated scenes:** the PAL version dropped the frame step in `StageAnimation.c` and `BgAnimation.c`, and only tells 50 from 60 Hz. Cutscene
  cameras and moving scenery would run twice as fast. The older versions of the same code show how it was.
- **Motions streamed from the disc:** `streamMotionManager.c` counts 29.97 frames a second.
- **Effects:** particles, water drops, footprints and scrolling textures move by a fixed amount per frame.
- **Motion blur and glow:** both mix in the picture of the frame before with a fixed strength per frame (`MotionBlur()`: 24 to 36 of 128, by room; glow's small feedback picture likewise). At 60 the trails would last half as long.
  About twice the strength (64 for 32, as 0.5 x 0.5 = 0.25) gives a trail as long as at 30, but also more softening of a still picture, since the picture mixed in has 224 lines.
  **User, 2026-12-27:** weaker blur at a higher frame rate makes sense, so the strength per frame stays as it is; open to changing it later or adding a slider.
- **Counters:** 34 places compare a counter that goes up each frame with a fixed number. About half are timers, some of them for enemies
  (`ebrain.c`, `generator.c`).
- **Chance:** what is rolled each frame is rolled twice as often.
- **Physics:** cloth, chains and falling use the frame step, but still do not give the same path. Jumps and puzzles that just work could stop working.

Each can be fixed. The cost is finding them all: the whole game has to be played at both rates and compared.

## B: a picture in between

The PC port (`nathanialf/ico-pc`) does it this way. It keeps frame step 2, remembers what the last two frames drew, matches the objects, and blends
positions, bones and camera. Its game code does not know about it.

- **Cost on the PPU:** blending matrices and sending the drawing twice. Expected to be small beside running the game twice, but not measured.
- **Cost in work:** the PC port's file for it (`rd_interp.c`) has 6,163 lines, for many special cases and any frame rate. We need one
  picture, exactly halfway, so ours should be much smaller.
- **Cuts:** at a camera cut nothing may be blended. The PC port finds them with hooks in the game and by large jumps.
- **Not blended:** animated textures and random effects stay at 30.
- **Delay:** the picture halfway needs the next frame first, so everything is shown up to 33 ms later. This is the real drawback.
- **If a picture is late,** only the one in between is left out, and the game keeps its speed.

## What to do, and when

1. Now: nothing. 30 FPS first, as planned.
2. Renderer (step 5): aim for 16.7 ms a picture. Both ways need that. Give each drawn object a number that stays the same from frame to frame, so
   that B stays possible at little cost.
3. When rooms are drawn: measure a heavy room and a fight. If the game and the drawing together stay under about 14 ms, go for A.
4. For A: put the frame step back into the animated scenes first, then go through the counters and effects above, then play the whole game at both rates.

`STEP=1 ps3/tests/console.sh` builds A as it is now.
