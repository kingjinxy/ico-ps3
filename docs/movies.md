# Movies

Only the title's trailer, `advertise.pss` in `DATA.DF` (decided 2026-12-23): 2:18, 4,123 frames, MPEG-2 720x480 at 29.97, interlaced, upper field first, 4.5 Mbit/s;
sound 48 kHz stereo, 16 bits, not packed. The other two files are 25 fps copies of it. The game's player is `ico2/ito/mpeg/`.

## Decided (user, 2026-12-28)

- **Decoder:** the PS3's own (`libvdec`, runs on SPUs), called from the port. Not the PS2's library on an imitated IPU, and no converting beforehand.
- **Quality:** a movie need not look exactly as on the PS2; better scaling and filling in of lines and colours are welcome.
- **Fields:** one after the other, 60 a second, as the PS2 sends them, but each made whole by bwdif, see "The look".
- **Size:** 480: 640x448, not scaled. 720p: deinterlaced and scaled up (bicubic) to the full height, 960x720; 1080p would be 1440x1080, but the port has no such output yet.
  Always 4:3, never stretched. The film uses all 448 lines in most shots, only a few have bars of their own, so cutting it to 16:9 would lose picture.
- **Part shown:** the 640x448 in which the footage lies (it fills about columns 44 to 679, lines 13 to 460).
  Known difference: the PS2 shows 720 columns from 36 on, so 36 beyond the picture, and leaves the edges to the TV.

## The look

- **Missing lines:** the algorithm of bwdif ("Bob Weaver", as in FFmpeg: yadif with the BBC's Weston filter), written anew as a pixel program (`movie.fp`), so no LGPL code is in here. It looks at the
  pictures before and after; the one after comes from the player's buffer ahead of time, so nothing is shown later than before. Where one of them is not there (first and last picture, or the
  buffer has run empty), only the lines above and below count.
- **Colours:** each half picture only has its own colour lines, placed as MPEG-2 has them, mixed from their neighbours. With all lines for both (as the PS2 has it) moving things got orange stripes.
- **Scaling:** Catmull-Rom over 4x4 pixels (`cubic.fp`), held back by 80% where it would go beyond the 4 pixels around, against halos. Spline36 and Jinc looked the same.
- **Sony's `libvpost`** was looked at: line doubling, linear or an average over time, and simple scalers; PSL1GHT has nothing for it but its number.

How the deinterlacers compare (even half pictures of the trailer taken as whole ones, every second line left out in turns, then filled in and compared; 12 places, 48 pictures each; motion is
twice as fast as in the real thing, so a hard test):

| | Mean, dB |
|---|---|
| bwdif | 32.61 |
| yadif | 32.09 |
| bob, cubic | 32.01 |
| bob, linear (before) | 31.97 |
| estdif | 31.43 |

bwdif gains 1 to 3 dB over bob in calm shots; in fast ones it is level or up to 0.4 dB behind. Not tried: nnedi (a neural network, much heavier).

## Test of the decoder

`ps3/tests/movie.py` builds a program (`movie.c`) that decodes the whole trailer on one SPU as fast as it can and saves 112 pictures, and compares those with ffmpeg's.

| RPCS3, whole trailer | Pictures | Against ffmpeg |
|---|---|---|
| RPCS3's own replacement | 4,123 | The same (it is ffmpeg) |
| Sony's from the firmware (`Libraries Control: libvdec.sprx:lle`) | 4,123 | Brightness differs in 5.7% of the pixels (median of the pictures), at most 4 of 255; colour in 4.5% (median), at most 4 |
| The PS3 itself (2026-12-28) | 4,123 | The 112 pictures are the same bytes as from Sony's in RPCS3 |

- Pictures come in the order to show them, as whole frames with both fields, planes Y, U, V. Sony's reports "upper field first" right, RPCS3's replacement does not.
- It needs 4.7 MB, up to 4 pictures under way, and makes its own threads and SPU group.
- **Speed on the PS3, one SPU:** 4.1 ms a picture on average, of 33.4 allowed. Of these 1.0 is reading, 2.3 fetching the finished picture (`vdecGetPicture`), 0.3 cutting the file into
  pictures. The longest wait for a picture was 198 ms (not looked into), so a few must be ready ahead; the PS2's player also keeps some.
- **Not known yet:** how close either decoder is to the PS2's IPU.

## The player

The game's own player runs unchanged: its buffers, its reading, what it waits for, when it pauses, skipping with start. Only what touched the PS2's hardware is replaced:

| Part | On the PS3 |
|---|---|
| Sony's `libmpeg` | `ps3/src/movie.c`: the same calls on `libvdec`. It takes the packets apart, takes the player's 2048-byte sectors as the PS2's transfer to the decoder did (the registers are plain memory, `ps3/include/eeregs.h`), and cuts out one picture at a time |
| The picture | The decoder's Y, U and V go into the player's buffers instead of RGB. `screen.c` copies each to one of five textures and draws the fields; `movie.fp` fills in the lines and makes the colours with the IPU's numbers |
| Which field when | As the player does it (`mv_disp.c`): even lines, then odd ones, one picture later than it was decoded. The TV gets a new picture at each of the game's screens |
| Reading | `disc.c`: into the game's own buffer of 576 sectors, a quarter at a time, by the system in the background |
| Sound | `mixer.c`: commands 0x46 to 0x4F, see `docs/sound.md` |

Known differences from the PS2, beside those under "Decided":

- The decoder's pictures are not the same to the last bit, see above.
- Lines, colours and size, see "The look". The PS2 sends each half picture's lines as they are, and gives each colour to two pixels and two lines.
- The movie starts once the first quarter of the buffer is there. On the PS2 the player may pause for a moment near the start, when the drive has not delivered enough.
- If the TV falls behind the game's clock, a half picture is dropped once two are waiting; otherwise the picture would lag behind the sound more and more.
- Time stamps are left out; the player stores them but never looks at them.
- Runs that must repeat exactly (`kernelTimed` other than 1) still skip movies.

### Tested in RPCS3 (2026-12-28), with its own decoder and with Sony's

- **Pictures, with the first, simple drawing (bob):** saved half pictures (`MOVIE=N,...` of `ps3/tests/console.sh`) are the expected ones: right picture, right lines, place and colours. Mean difference to ffmpeg's picture with
  the IPU's colours worked out on the PC: about 0.5 of 255; at most 3, with Sony's decoder 6.
- **Sound:** from the first to the last block of the trailer (135.5 s) the same samples as in the file, no gap, with left and right as the PS2's driver has them.
- **Length:** 137.6 s, as the trailer. Then the title. Start ends it early, also to the title.
- **Pictures, with bwdif and bicubic:** 720p and 480, against ffmpeg's bwdif, the colours and the scaling worked out on the PC: mean about 0.5 of 255 (with Sony's decoder up to 0.7),
  always the right half picture; at most 11 of 255, in single pixels. No remains of the wider film beside the title afterwards (720p).
- **Dropped half pictures (bob):** 3.6%, on a busy PC whose emulated TV ran too slowly. With bwdif and bicubic 22%: RPCS3 draws on the processor there. The PS3 drops none, see below.
- **From the title:** real-time scene skipped with start, then no input: the trailer comes by itself, with sound at the game's own volume. The other runs started it directly (`STAGE=57`),
  where the test has to turn the sound up.

### On the PS3 (2026-12-28, 720p, one run of the whole trailer)

- **RSX:** 6.04 ms for each half picture (deinterlacing and scaling), at most 6.71, of 16.7. In 1080p at most about 14, if all of it grew with the size; not measured.
- **Dropped half pictures:** 20 of 8,100, all in the three stretches where the test stopped to save pictures. None otherwise.
- **Decoder in the game's program:** no trouble with the game's SPU threads; no call kept the player waiting for over 20 ms.
- **Sound:** the whole trailer, the same samples as in the file; pieces repeated only at those three stops, the last 86 s in one go.
- **Pictures:** four saved, all the right half picture, mean 0.5 to 0.6 of 255 from the one worked out on the PC (that one from ffmpeg's decoder); at most 27, in single pixels.

## Left

1. The look on a TV, by eye.
2. How close picture and sound are to a real PS2.
3. Low priority (user, 2026-12-28): 480 set to widescreen on the PS3. The TV stretches the whole picture to 16:9, the game's as well; to stay 4:3 it would have to be drawn narrower.

## After the movie: the sun at address 0

- **Seen on the PS3 (2026-12-28):** the trailer started by itself from the title's scene, played to its end, then the screen stayed black; the PS button did nothing.
- **Cause:** the title's scene has a sun (`staticBlur.c`), its two fans of triangles in the scene's memory. The player takes that memory and clears it. `main.c` then draws two
  frames' effects before the next scene is loaded, so the sun is written through a pointer that is now 0. The PS3 stops the thread there. The PS2 is not known to: the game was sold like this.
- **Fix:** `main.c` switches the sun off before a movie (`TARGET_PS3`). Different from the PS2: no sun in the cleared lists of those two frames, which nobody sees.
- **Why no test showed it:** tests that started at the movie had no scene before it, and the one from the title was ended during the trailer.
- **Checked on the PS3:** trailer from the title, start pressed: the title comes back.
