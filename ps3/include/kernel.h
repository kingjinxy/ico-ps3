/* ps3/src/kernel.c: what the PS3 side needs beside the PS2 kernel's own calls (eekernel.h) */
#ifndef PS3_KERNEL_H
#define PS3_KERNEL_H

extern int kernelTicks;  /* screens so far */
void kernelTick(void);   /* the next screen starts */
void kernelIdle(void);   /* waits for the next screen, then lets the threads it woke run */
void kernelPoll(void);   /* the same for the screens that are already due, without waiting */
extern int kernelTimed;  /* tests clear it: a screen then takes as long as the work in it, and every run is the same */

#endif /* PS3_KERNEL_H */
