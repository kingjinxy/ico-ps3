# Movies

Only the title's trailer, `advertise.pss` in `DATA.DF` (decided 2026-12-23): 2:18, 4,123 frames, MPEG-2 720x480 at 29.97, interlaced, upper field first, 4.5 Mbit/s;
sound 48 kHz stereo, 16 bits, not packed. The other two files are 25 fps copies of it. The game's player is `ico2/ito/mpeg/`.

## Decided (user, 2026-12-28)

- **Decoder:** the PS3's own (`libvdec`, runs on SPUs), called from the port. Not the PS2's library on an imitated IPU, and no converting beforehand.
- **Fields:** one after the other, 60 a second, as the PS2 sends them. The RSX takes a field's 240 lines and makes the missing ones, every second field moved by half a line ("bob").
  About 19% of the frames would show combs if both fields were put together (rough measure). Later option, off by default: together where nothing moves, bob elsewhere.
- **Part shown:** the 640x448 in which the footage lies (it fills about columns 44 to 679, lines 13 to 460), in the same 4:3 area as the game. The rest is black.
  Known difference: the PS2 shows 720 columns from 36 on, so 36 beyond the picture, and leaves the edges to the TV.

- **Quality:** a movie need not look exactly as on the PS2; better scaling and filling in of lines and colours are welcome. So the colours stay mixed sideways.
  Ideas, none built: full lines where nothing moves; a sharper filter than bilinear for the stretch to 720p; each half picture with only its own colour lines, and colours placed as MPEG-2 has them.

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
- **Not known yet:** whether it gets along with the game's own SPU threads, which hold all six; how close either decoder is to the PS2's IPU.

## The player

The game's own player runs unchanged: its buffers, its reading, what it waits for, when it pauses, skipping with start. Only what touched the PS2's hardware is replaced:

| Part | On the PS3 |
|---|---|
| Sony's `libmpeg` | `ps3/src/movie.c`: the same calls on `libvdec`. It takes the packets apart, takes the player's 2048-byte sectors as the PS2's transfer to the decoder did (the registers are plain memory, `ps3/include/eeregs.h`), and cuts out one picture at a time |
| The picture | The decoder's Y, U and V go into the player's buffers instead of RGB. `screen.c` copies each to one of three textures and draws the fields; `movie.fp` makes the colours with the IPU's numbers |
| Which field when | As the player does it (`mv_disp.c`): even lines, then odd ones, one picture later than it was decoded. The TV gets a new picture at each of the game's screens |
| Reading | `disc.c`: into the game's own buffer of 576 sectors, a quarter at a time, by the system in the background |
| Sound | `mixer.c`: commands 0x46 to 0x4F, see `docs/sound.md` |

Known differences from the PS2, beside those under "Decided":

- The decoder's pictures are not the same to the last bit, see above.
- The colours have half the width of the picture. The PS2 gives each to two pixels; here they are mixed from their neighbours.
- The movie starts once the first quarter of the buffer is there. On the PS2 the player may pause for a moment near the start, when the drive has not delivered enough.
- If the TV falls behind the game's clock, a half picture is dropped once two are waiting; otherwise the picture would lag behind the sound more and more.
- Time stamps are left out; the player stores them but never looks at them.
- Runs that must repeat exactly (`kernelTimed` other than 1) still skip movies.

### Tested in RPCS3 (2026-12-28), with its own decoder and with Sony's

- **Pictures:** saved half pictures (`MOVIE=N,...` of `ps3/tests/console.sh`) are the expected ones: right picture, right lines, place and colours. Mean difference to ffmpeg's picture with
  the IPU's colours worked out on the PC: about 0.5 of 255; at most 3, with Sony's decoder 6.
- **Sound:** from the first to the last block of the trailer (135.5 s) the same samples as in the file, no gap, with left and right as the PS2's driver has them.
- **Length:** 137.6 s, as the trailer. Then the title. Start ends it early, also to the title.
- **Dropped half pictures:** 3.6%, on a busy PC whose emulated TV ran too slowly. On the PS3 it should be next to none; not measured yet.
- **From the title:** real-time scene skipped with start, then no input: the trailer comes by itself, with sound at the game's own volume. The other runs started it directly (`STAGE=57`),
  where the test has to turn the sound up.

## Left

1. A run on the PS3: does the decoder get along with the game's SPU threads, which hold all six (the decoder has the higher priority); half pictures dropped; the look on a TV.
2. How close picture and sound are to a real PS2.
