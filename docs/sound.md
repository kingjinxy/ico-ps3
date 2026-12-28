# Sound: what the game sends and what the PS2 does with it

For the port's mixer. From the game's source, Sony's library in `sce/libsndn2/sound.c`, the PAL disc's sound driver
(`SNDN2DRV.IRX`, read as machine code on 2026-12-28) and the disc's data. Read, not yet checked against a running PS2.

## The path

1. **Game** (`ico2/fumi/sound/`): which sound, its volume and balance from its place, fades, streams.
2. **Library** (`sce/libsndn2/sound.c`, on the main CPU, so the port can compile it): picks a voice, works out volume and pitch, keeps the
   sound's own small sequence. Once a tick, 60 times a second (`SgSetTickMode(60)`), it sends a list of up to 255 commands of four words:
   number and three values.
3. **Driver** (on the IOP): turns each command into settings of the sound chip, keeps the streams going, and sends 512 bytes back.
4. **Chip** (SPU2): 48 voices in two cores of 24, 48 kHz, 2 MB of memory.

**The port replaces 3 and 4** and takes the command list as it is. The list goes over with call number 0x64; `SgInit` alone uses 0x65, for command 0x1E.

## Commands the game uses

"Voice" is 0 to 47: core = voice / 24. Two masks of 24 bits stand for both cores' voices. In the library's order: a, b, c.

| Command | From | Values | What the driver does |
|---|---|---|---|
| 0x01 | sounds | voice, left, right | The voice's volume |
| 0x02 | sounds | voice, two envelope words | The voice's envelope (ADSR1, ADSR2). 0, 0 when a voice is cut off |
| 0x03 | sounds | voice, address | Where its sample starts, in the chip's memory |
| 0x04 | sounds | voice, notes and bend | The voice's pitch, see below |
| 0x0A, 0x0B | sounds | 0, two masks | Start, release these voices. Sent last in a tick |
| 0x0C | sounds | 0, two masks | Which voices go to the reverb, left and right alike. Only when it changes |
| 0x0D | sounds | 0, two masks | Which voices are noise. Only when it changes; no sound of the disc asks for it |
| 0x14 | start | core, end | Where the reverb's work memory ends: 0x1FFFFF and 0x1DFFFF |
| 0x15 | start | core, kind | Kind of reverb: 4 for both cores (libsd's third studio), depth 0, then turns it on |
| 0x16 | each area | core, left, right | Depth of the reverb: the area's percentage of 32767 |
| 0x1E, 0x1F | start, end | hot or not | Start: chip on, no voice to the reverb. End |
| 0x20 | loading | number, from, to, size | Copies a bank's samples to the chip. The number comes back when it is done |
| 0x28 | start, areas | core, left, right | Main volume: 0 at the start, 0x3FFF from the first area on |
| 0x32 | start | 10, mode | Digital output, of no use here. With 8 the noise's speed, only with noise |
| 0x3C | start | | Forgets all streams |
| 0x3E, 0x3F | streams | packed, see below; voice | Opens, closes a stream's voice |
| 0x40 | streams | two masks, left and right | Volume of these voices |
| 0x41 | streams | two masks, Hz | Pitch of these voices: Hz * 4096 / 48000. Sent each tick; 0 pauses |
| 0x42, 0x43 | streams | two masks | Start, stop |

0x46 to 0x4F are the sound of movies, see below. The driver also knows 0x17, 0x18 (reverb time and feedback), 0x21, 0x22 (copy back, ask); the game never sends them.

**Not used at all:** music from notes. The library has it (`SgBgm...`), but the disc has no such file. Of about 5,500 sample entries in the disc's banks none asks for
noise or vibrato; nearly all go to the reverb.

## Pitch (0x04)

The second value holds the sample's own note, the note wanted, a fine step (signed) and a bend (64 is none); the third a bend range and the sample's own pitch
(4096 is as recorded). The driver looks up 2 to the power of 1/192 steps in a table, then multiplies by 441/480 (samples count from 44100 Hz) and by the own pitch / 4096.

The table is not quite a formula. Entries are rounded down or to the nearest, and two are off by more: 64 is 0x938 where 0x983 belongs (3% low), 172 is 0xD0C
where 0xE0C belongs (7% low). Probably typing mistakes in Sony's table: the digits say so, their neighbours and the same notes an octave up are right, and the
chip never gets these numbers themselves, only after the multiplications above. PCSX2 has no special case for a pitch either. No sound of the game
lands on them: the 3,526 in the disc's banks, played one by one, use entries 182 to 428. To sound the same the port should read the table from the user's own `SNDN2DRV.IRX`.

## Streams

101 `.int` files on the disc (104 in the game's table), 53 minutes, all stereo and nearly all at 44100 Hz; 9 loop from a later place than their start.

- The game reads a file into one of two rings of 0x5C000 bytes. Left and right take turns every 1024 bytes in each 2048-byte sector.
- Each voice has a small buffer in the chip's memory that loops. When the voice plays its first half, the driver fills the second, and the other way round. It looks once a tick, one
  copy at a time, up to 128 waiting.
- The driver sets the loop marks itself in each half it copies: start of the loop at the first block of the first half, end at the last block of the second.
- Starting a stream fills only the first half, then starts its voices together.
- 0x3E packs: voice (8 bits), channels (8), buffer size (16, a multiple of 256), buffer in the chip (24), ring size (24), ring (24).

## What goes back to the game

512 bytes in two copies in turn. The game's behaviour depends on these, so the mixer must give them:

| Place | What | Used for |
|---|---|---|
| 0x000 | Each voice's envelope now, 48 words | A voice under 2 is free again, and its sound over (`_SgSeqSeRrEnd`) |
| 0x0C0 | How far each stream voice has read its ring, 48 words | Reading on from the disc, loops, the end of a stream (`SgStAdpcmIopReadAddr`) |
| 0x180 | The same for movies | |
| 0x1C0 | Number of the last finished copy | Loading waits for it (`SgGetDmaTransferStatus`) |

## What the mixer needs

- 48 voices: PS2 ADPCM with loop marks, the chip's pitch steps with its own smoothing between samples (4 points), the envelope, volume left and right.
- One reverb of the "studio" kind for each core, 2 stereo sums, main volume. Core 0 goes into core 1.
- 48 kHz out, which the PS3 takes directly.
- Four voices are kept for two streams; 44 at most for sounds.

## The mixer

`ps3/src/mixer.c` is the driver and the chip in plain C: `mixer_tick` takes a tick's commands and returns the 512 bytes, `mixer_mix` makes 48 kHz stereo. Its chip rules are from psx-spx, not from PCSX2's code (another licence).

`ps3/tests/mixer.py OUT` runs Sony's library, unchanged, on it on the PC and writes sound files (`list`, `stream NAME SECONDS`, `bank NAME PROGRAM:TONE...`). Without
more it checks a stream at 48000 Hz: every sample must be the decoded one put through smoothing and volumes, with nothing lost where the buffers wrap around.

Known differences from the chip:

- A voice starts at once; the chip needs a few samples.
- Copies to the chip's memory take no time, so the game may hear that one is finished a tick earlier.
- A command takes effect at the next 256 samples, up to 5 ms later.
- Noise, vibrato, volume slides and pitch from another voice are missing. No sound of the disc uses them.

## In the game

`ps3/src/audio.c` takes the library's calls to the driver and has the thread that mixes, 256 samples at a time (5.33 ms), two blocks ahead. Runs that must repeat
exactly mix in each tick instead. `ps3/src/disc.c` gives the driver's side 2 MB in one piece, because the commands carry only 24 bits of an address.

- **Needs `SNDN2DRV.IRX` from the user's disc** in `/dev_hdd0/ico/`, for the pitch table. Without it the program stops with a message.
- **Byte order:** headers of sound banks (`.hd`) are turned in `swap.c`. The library reads the low byte of larger numbers in places: `LOW` in `sound.c`.
- **Loading waits for copies to finish**, as on the PS2. Without sound it did not, so recordings run one or two frames later than in logs from before.
- **Test:** `SOUNDS=1` with `ps3/tests/console.sh` logs the sounds started and the commands; everything mixed goes to `/dev_hdd0/tmp/ico_sound.raw`.

Checked in RPCS3 with recording 2 (464 s of sound): one piece of music matches the PC mixer to 0.9999, the others come in the right order; all 24 sound effects start, their
47 tones match the PC's, and in 8 of 10 looked at the sound itself is found at its place (one has volume 0, one is a quiet loop among three like it).
Two runs give the same sound, byte for byte.

On the PS3 (2026-12-28, recording 2 at real speed, 505 s): the same sound as in RPCS3 where the two can be compared (most stretches 0.94 to 1.0), nothing clipped, 1 of 94,536 blocks
late. **Mixing takes 0.46 ms for each 5.33 ms of sound, at most 1.01:** about 9% of one PPU thread, and
the game is as fast as without mixing (`SILENT=1`). The first version took 1.54, and stages 42, 43 and 45 fell to 15 to 24 FPS for stretches.

| 256 samples on the PS3, ms | First version | Now |
|---|---|---|
| Reverb alone (both) | 1.20 | 0.26 |
| 8 voices and reverb | 1.51 | 0.42 |
| 24 | 2.14 | 0.77 |
| 48 | 3.12 | 1.34 |

## Open

- Where the mixer runs: on the PPU now, at 9% of a thread, up to 25% with all 48 voices. An SPU may be worth it for 60 FPS. The graphics use all six SPUs for a part of each frame.
- How the chip rounds: after psx-spx (the PS1's chip) for now, to be compared with the real PS2. The smoothing table is the same there and in PCSX2, the reverb's settings
  are the same there and in the disc's `LIBSD.IRX`.
- The reverb and the envelope have no check of their own yet, only by ear and against a real PS2 or PCSX2 later.
- Vibration that starts with a sound, and what scripts wait for, come back by themselves once 0x000 and 0x0C0 are right. To be checked.

## The sound of movies

The driver mixes it itself, not the chip's voices: up to 16 channels of plain 16-bit samples in the IOP's memory, 256 samples (512 bytes) at a time.

| Command | What |
|---|---|
| 0x46, 0x47 | Begin, end: forgets all channels |
| 0x48 | Opens channel `w1 >> 24`: buffer w2, its size w3; `w1 & 0xFFFF` bytes to go on after each 512; bits 16 to 23 the pitch, 1 for 48 kHz |
| 0x49 | Closes channel w1 |
| 0x4A | Volume of the channels in w1: left w2, right w3 |
| 0x4B, 0x4C | Plays, stops the channels in w1 |
| 0x4D | Channel w1 goes to byte w2 |
| 0x4E | Which core and whether with reverb. The movie player always asks for 8: core 1, without |
| 0x4F | An end to stop at; the game never sends it |

The table for the game has each channel's place at 0x180. The result goes through core 1's main volume. The trailer has left and right in turns of 512 bytes, so two channels
with a step of 1024. The player puts the first of the two on the right side.
