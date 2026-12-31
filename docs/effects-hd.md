# Effects that were cheap on the PS2, at 1280x720

An audit from 2026-12-29 (user), for `docs/720p.md`: which effects cost the PS2 little but the RSX much, and what the RSX or the SPUs can do instead. Made from the game's source, our drawing
code and older measurements; **every gain is an estimate until measured on the console; what is built is listed at the end.**

## In short

- Most of the cost is not the effects themselves. It is that our pixel programs copy the PS2's rounding: up to 4 texture reads and about 45 instructions a pixel, where the RSX's own smoothing and blending
  need 1 read and 1 to 3 instructions. At 512x448 that made pictures comparable with the PS2 pixel by pixel. At 1280x720 there is no PS2 picture to be equal to.
- So **nearly every effect that grows with the picture has a good match in the RSX's fixed functions**. The programs of today stay for 512x448, as the reference.
- Two effects must keep the PS2's rounding, as it changes how they look: **the glow** and **the dust**. The glow has a small fixed size, so it suits the SPUs. The dust already has its own short program.
- What the RSX lacks: blending in a program of one's own, reading the picture while drawing to it, and compute programs. It is a chip of 2006, so "modern" ways that need those are out; the SPUs take their place.

## Running list: what works at any picture size

Kept up to date with every effect that is changed (user, 2026-12-30). "Any size" means: it covers the same share of the screen at every size, and no number in it is made for one size. So far only 1280x720 has been run; 1080p has not.

**Changed for it**

| What | How | In | Checked |
|---|---|---|---|
| Edges of layers over the whole picture | begin and end on the PS2's pixels, so no column or line is missed | `layer()` in `gs.c` | RPCS3, console |
| Motion blur | last picture read smoothed, by its own pixels; strength from the room | `pastes()`, `paste.fp` | RPCS3, console |
| Softening: half-size copy | four smoothed reads, as far apart for the screen as the PS2's | `halves()`, `halve.fp` | RPCS3, console |
| Softening: laid over the picture | as motion blur | `pastes()`, `paste.fp` | RPCS3, console |
| Last step, with the room's tint | each pixel once; lines are only averaged at 512x448 | `screenShrink()`, `tint.fp` | RPCS3, console |
| Brightness the PS2 loses by rounding down | added up for each layer, taken off once in the last step | `owed` in `gs.c`, `tint.fp` | RPCS3, 3 places |
| Models: which texture size is chosen | solid ones finer by the picture's height; see-through ones as the PS2, as finer leaves and mist cover less and look darker | `draw()` in `gs.c` | RPCS3, 2 places |
| Models: textures whose sizes are not equally bright | solid ones corrected by distance, so that each is as bright as on the PS2; measured when the texture loads, no list | `even()` in `gs.c`, `quickeven.fp`, `quicklayereven.fp` | Console, 1 exact PS2 frame |
| Models; characters only where solid | the RSX smooths and blends; half a step less makes up for the PS2's rounding down | `draw()` in `gs.c`, `quick.fp`, `quicklayer.fp` | RPCS3, 5 scenes: at most 0.2 of 255 from the exact programs on average; console: 28.8 to 26.3 ms |
| Mist that is only added, in one colour | pixels that add 0 are left out by the alpha test; not in frames with the glow, which reads their alpha | `faint` in `draw()`, `quickfaint.fp` | Console, 7 frames: same bytes |
| Aura, laid over the picture | smoothed read, blended by its own alpha | `pastes()`, `paste.fp` | RPCS3, 1 scene, made visible for the test |
| One-colour haze and fades | blended by the RSX, rounding taken off in the last step; one after the other, so that a fade sees the haze | `hazes()`, `kick()` in `gs.c` | RPCS3, 3 moments |
| Glow: left out while the sun is not on the screen and no shining model was sent to it | it then adds only black; the game drew its 20 passes all the same. At every size, 512x448 too | `staticBlur.c` (`glowBlack`) | RPCS3, 3 scenes, 1 against an exact PS2 frame |
| Glow, sun on the screen: its two large layers and first small copy | smoothed reads, as motion blur and softening | `pastes()`, `halves()` | RPCS3, 1 scene, against 4 exact PS2 frames: haze within 4 of 255 (1 at 512x448) |

**Works at any size without a change of its own**

| What | Why |
|---|---|
| Shape of models, sprites, particles | drawn from places on the screen, not pixels |
| Lines and points | drawn as areas one PS2 pixel wide |
| Fog | each pixel from its own depth |
| One-colour layers, fades, brightness | no texture |
| Background (sky) | one colour for each room, set when the picture is cleared; black by mistake until 2026-12-30 |
| Ico's shadow: counting and its three soft sizes | always at the PS2's size, then stretched; as soft for the screen as on the PS2 |
| Walls that take no shadow (FBA) | one number for each model; ignored by mistake until 2026-12-30 |
| Softening: quarter-size copy | from the half-size one, the same at every size |

**Not yet**

| What | What is wrong |
|---|---|
| Last step: the black edge | 2 real pixels wide, not 2 of the PS2's |
| Water, puddles, the queen's barrier, the aura's own small pictures | not looked at |
| Dark spheres | right at 512x448 since 2026-12-30 (`counted()`, `under.fp`); not looked at above it |

Another matter is the frame rate: motion blur fades by the frame, not by time, until the 60 FPS option (see its slider below).

## What the PS2's chip does for nearly nothing

| On the PS2 | Used for | On the RSX |
|---|---|---|
| Drawing over the same pixels many times | dust, mist, glow, layers | Costs memory traffic each time. Fewer layers, smaller targets, or leaving out pixels that change nothing |
| Reading the picture it draws to | motion blur, softening, glow, water | Not safe. Fixed blending where that is enough, else a copy first |
| Changing the target often | glow (about 20 passes), shadows | Each change waits until the chip is empty. Together on the SPUs |
| Blend factor up to 2 | glow, lights | At most 1. The program doubles the colour instead, where the layer is only added |
| Subtracting a layer | dark layers | The same: `GCM_FUNC_REVERSE_SUBTRACT` |
| A constant blend factor | motion blur, softening, fades | The same: `rsxSetBlendColor`, `GCM_CONSTANT_ALPHA` |
| Test of the picture's alpha | shadows, glow | Stencil (used today), or blending by `GCM_DST_ALPHA` |
| Alpha test that still writes colour or depth (AFAIL) | hair, leaves, mist | Two passes, or one where all pixels pass (done) |
| Colours that run over 255, to count | shadow volumes, the queen's dark spheres | Stencil that wraps: `GCM_INCR_WRAP`, `GCM_DECR_WRAP` (used for the shadows) |
| Depth read as a picture with a palette | fog | Depth texture and a second read (done, one pass) |
| Blending chosen for each pixel (PABE) | the queen's barrier | In the program: a factor of 0 or 1 from the alpha. Missing today |

## The effects

Times are ms of the RSX in one frame. "960x720": stage 40's cage scene, 25.5 ms in all. "512x448": room 4 (22.8 ms) and room 19 (31.2 ms). 1280x720 has 1.33 times the pixels of the first and 4.0 times those of the second.
How many rooms use an effect is from the 57 different room settings on the disc; the game can still change them while it runs.

| Effect | Rooms | Now | Measured | Grows with the picture? | Instead | Changes the look? |
|---|---|---|---|---|---|---|
| Motion blur (last picture over this one) | 57 | SPUs, exact | with softening and glow's large sprite 5.75 at 960x720 | yes | One smoothed read, blended by a constant | by about 1 of 255 a layer |
| Softening (`gsb_antiAlias`) | 27 | SPUs, exact | in the above | yes | The same; the small copies by smoothed reads | by about 1 a layer |
| Shrinking for the TV, with tint | 57 (39 tinted) | 4 reads | 2.37 at 1280x720 | yes | One smoothed read, placed between lines; the tint in the same program | no |
| Large pastes of a small picture (glow's result) | 25 | `gs.fp`, 4 reads | 1.89 for 2 at 512x448 | yes, about 7.6 | One smoothed read, fixed blending | by about 1; to compare |
| One-colour layers, fades, brightness | all | programs that read a copy | 2.34 at 960x720 | yes | Fixed blending, no texture | by about 1 a layer |
| Fog | 57 | one pass, depth texture | 1.79 at 960x720 | yes | Keep. Later: blend between its 256 steps | the later one: smoother bands |
| Ico's shadow laid over the picture | 57 | 3 sizes, 12 reads and more | 2.72 at 960x720 | yes | 3 smoothed reads in one program | a little, at its soft edges |
| Counting the shadow volumes | 57 | stencil at 512x448 | 1.30 | no | Keep | no |
| Glow's small passes | 27 of 61 settings, but only with the sun or a shining model (bright openings) on the screen | RSX, about 20 passes; since 2026-12-30 left out otherwise | 4.57 in room 4, 4.17 in 19, then without sun | no | **SPUs, exact**, if scenes with the sun are too slow | no |
| Dust and particles | many | `dust.fp`, one read, rounds down | 5.27 in room 19 | yes | Keep the program. In heavy frames, a target of half the size | half size: softer, and edges against walls need care |
| Models (solid, blended) | all | about 30 instructions, half of it rounding | 3.84 and 4.93 at 960x720 | yes | A program without rounding: about 5 instructions; near models first, so that Zcull hides more | by 1 or 2 |
| Water: pool, puddles | few | a 256x256 copy, read by its waves | not measured | the copy does not | Same way, larger copy (512x512) by the RSX's own scaling, which smooths | sharper than the PS2's |
| The queen's barrier | 1 or 2 | the same with 512x256, PABE missing | not measured | partly | The same; PABE in its program | first it must look right at all |
| Dark spheres (game over, queen) | few | counted by colour | not measured | yes | Stencil, as for the shadows | no |
| Depth blur | 0 | as sprites | never seen | yes | Nothing until something uses it | |
| Aura (`auraInspire*`) | set in 44, seldom seen | sprites, 128x128 | not measured | only its paste | As the glow, if it turns out slow | |

## Where rounding matters

The PS2 rounds down, the RSX's blending to nearest. Once that is at most 1 of 255. Over many layers it adds up, always towards brighter. Simulated on the PC:

- **Glow**, 20 passes: the soft light would be brighter by 19 of 255 on average (52 to 71), by up to 49 in places. Clearly visible, so it stays exact.
- **Dust**: one weak layer adds 2 instead of 1.5, eight of them 16 instead of 12. So its program must go on rounding down before the RSX adds.
- **Motion blur** feeds on itself, but only a quarter of the last picture stays (setting 32 of 128 in 38 rooms, at most 56), so errors die out within a few frames.

## What the SPUs can take

Five SPUs do the large layers now, one looks for dust. The large layers move whole 720p pictures between the two memories and make the RSX wait for them; the glow moves only 256x128 pixels (128 KB).
**So they should swap: large layers to the RSX, glow to the SPUs.** It must be begun early enough that the RSX has other work meanwhile, else it waits here too.

What the SPUs then have left can help the PPU, whose own part is now the slowest nearly everywhere at 512x448: building the shadow volumes (`clipVolumeEdge`, `shadow_RenderVolume`) first.
Smoothing the edges on the SPUs (as MLAA does in other games) is possible later, for the options, not for the PS2's look.

## Looked at, not worth it

- **Two-sided stencil** for the shadows: our code already sorts the triangles by their side and draws each once. It would save one command.
- **Depth bounds test** for the shadows: might leave out some of the 1.30 ms. Only if that ever matters.
- **Multisampling** (2x, 4x): twice or four times the memory traffic, and it does not replace the game's own softening. An option later.
- **Quincunx and Gaussian texture filters:** the wrong shape for the glow, and they round differently.
- **More than one target at once:** no effect here writes two pictures from the same input.

## Checking without a PS2 picture

1. The 512x448 build stays exact and is compared with the PS2 (PCSX2, recordings), as before.
2. The same replay frame at 1280x720, shrunk to 512x448, is compared with it. Colours and brightness must match closely; edges and fine texture may not. For each effect the mean difference and the largest patch of it.
3. Each new program can also run at 512x448 against the exact one. That shows its own error alone, without the size.
4. Someone looks at moving pictures on a TV: flicker, bands and trails do not show in single pictures.

PCSX2 at a higher resolution is only a second opinion: it has the same trouble with these effects.

**Known difference this brings:** at 1280x720 the colours are no longer the PS2's to the last digit, mostly by 1 or 2 of 255. At 512x448 nothing changes.

## Order

Largest and simplest first. After each: a replay for the times, and the comparison above.

| | Step | Cost at 1280x720 now (scaled up) | After (guess) |
|---|---|---|---|
| 1 | Large layers by fixed functions: motion blur, softening, pastes, one-colour layers, shrinking | about 7.7 + 7.6 + 3.1 + 2.4 | 0.5 to 1 for each layer |
| 2 | Models without rounding | about 6.6 + 5.1 | about half |
| 3 | Ico's shadow with 3 smoothed reads | about 3.6 | about 1.5 |
| 4 | Glow on the SPUs | 4.2 to 4.6 | near 0 on the RSX, if it does not wait |
| 5 | Dust at half size, only if rooms like 19 are still too slow | up to 21 | about a quarter |
| 6 | Water, barrier, dark spheres: right first, then fast | not measured | |

The costs come from different scenes and must not be added up: few frames have them all. The guesses rest on the RSX's limits (8 pixels a cycle at 500 MHz, so 0.23 ms for a full 720p layer at the very best;
blending also reads the picture, so 0.5 or more).

**Done:** motion blur (2026-12-30), 1.4 ms less a frame on the console where it was the SPUs' only layer, 0.8 where softening still goes there; at most 2 of 255 different. Softening too (2026-12-30): no faster, 0.3 ms more of the RSX against 2 ms less of the SPUs; so large layers cost about 1 ms each, the upper end
of the guess. The last step without averaged lines: 1.5 ms less. Lost rounding is taken off once, in `tint.fp`: within 0.6 of 255 of the exact picture in two rooms. Next: glow's large layer or models.

**Motion blur slider (user, 2026-12-30), for later, with the 60 FPS option:**

- 0 to 100%. It sets how long the trail lasts: 100% is as long as on the PS2 and the most there is, 0 is off.
- Until it is moved, it follows the frame rate: 100% at 30 FPS, 50% at 60, which is the room's own setting for each frame. Once moved, its value counts at both. The screen says so (a warning; its words are open).
- A screen of its own, made after the game's brightness slider, with a reset button that goes back to following the frame rate.
- Kept of the last picture each frame: `kept ^ (30 / FPS / s)`, `kept` being the room's setting / 128 and `s` the slider, 1 for 100%. Worked out once a frame for `MotionBlur()`: no cost for the RSX, the same at every size.
- The exact details are still to be decided with the user.

**Anti-aliasing (user, 2026-12-30), for later:** the PS2's averaging of two lines is not used at 480p, 720p and 1080p. Instead a choice of modern methods, and "off". To compare first: MLAA on the SPUs, FXAA on the RSX, 2x MSAA.

**Dark rooms:** each layer that rounds to nearest instead of down adds about 0.5 of 255. In the first room (12.5 on average, 14.0 without the PS2's rounding) that can be seen, so `paste.fp` takes a little off: whole numbers only, as the RSX rounds the colour before it blends (RPCS3 and the console alike).

**Softening switch (user, 2026-12-30), for later, with the other picture options:** the game's softening (`gsb_antiAlias`) gets a switch of its own, on by default. Off: `gsb_antiAlias()` returns at once, as it does in rooms without it.
It is separate from the anti-aliasing choice, although the game's name for it says otherwise.

**512x448 too (user, 2026-12-30), for later:** it should look the same as the PS2 and take the faster way where possible. Then the exact way becomes a choice when building, for comparing with the PS2 and as the reference for larger
sizes. An effect changes over only when pictures of the fast and the exact way look the same: no visible difference in brightness, bands or trails. What cannot (the glow, the dust) stays exact.
