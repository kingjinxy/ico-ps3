# Movies

Only the title's trailer, `advertise.pss` in `DATA.DF` (decided 2026-12-23): 2:18, 4,123 frames, MPEG-2 720x480 at 29.97, interlaced, upper field first, 4.5 Mbit/s;
sound 48 kHz stereo, 16 bits, not packed. The other two files are 25 fps copies of it. The game's player is `ico2/ito/mpeg/`; the port skips it for now (`mv_main.c`).

## Decided (user, 2026-12-28)

- **Decoder:** the PS3's own (`libvdec`, runs on SPUs), called from the port. Not the PS2's library on an imitated IPU, and no converting beforehand.
- **Fields:** one after the other, 60 a second, as the PS2 sends them. The RSX takes a field's 240 lines and makes the missing ones, every second field moved by half a line ("bob").
  About 19% of the frames would show combs if both fields were put together (rough measure). Later option, off by default: together where nothing moves, bob elsewhere.
- **Part shown:** the 640x448 in which the footage lies (it fills about columns 44 to 679, lines 13 to 460), in the same 4:3 area as the game. The rest is black.
  Known difference: the PS2 shows 720 columns from 36 on, so 36 beyond the picture, and leaves the edges to the TV.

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

## Left

1. Reading from the disc file steadily; splitting into picture and sound.
2. The sound: commands 0x46 to 0x4F of the driver, see `docs/sound.md`.
3. Showing it on the RSX, with the IPU's way from YCbCr to RGB.
4. Keeping picture and sound together, skipping with a button, and back to the title.
