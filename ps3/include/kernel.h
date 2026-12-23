/* ps3/src/kernel.c: what the PS3 side needs beside the PS2 kernel's own calls (eekernel.h) */
#ifndef PS3_KERNEL_H
#define PS3_KERNEL_H

extern int kernelTicks;  /* screens so far */
void kernelTick(void);   /* the next screen starts */
void kernelIdle(void);   /* the same, then lets the threads it woke run */

#endif /* PS3_KERNEL_H */
