/* The sound driver and the sound chip (docs/sound.md). */
#ifndef MIXER_H
#define MIXER_H

/* iop: where the PS2's IOP memory would start; the commands have the low 24 bits of addresses in the 16 MB from here.
 * pitches: Sony's table of 620 pitches, as it lies in the disc's SNDN2DRV.IRX, from MIXER_PITCHES on */
#define MIXER_PITCHES 0x3900
void mixer_init(void *iop, const unsigned char *pitches);

/* one tick (call number 0x64): the commands, 4 words each; returns the 512 bytes for the game */
int *mixer_tick(const int *cmd, int count);

/* the next samples, 48 kHz, left and right in turns */
void mixer_mix(short *out, int count);

#endif
