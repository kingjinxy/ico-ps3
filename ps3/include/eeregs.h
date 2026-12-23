/* The PS2's hardware registers that code outside drawing and movies reads. The others keep their PS2 addresses and stop
 * the program when touched. */
#ifndef PS3_EEREGS_H
#define PS3_EEREGS_H

#include "../../sce/libkernl/eeregs.h"
#include "kernel.h"

/* timers: only for the developers' time measurements, which nobody sees */
#undef T0_COUNT
#undef T0_MODE
#undef T1_COUNT
#undef T1_MODE
#define T0_COUNT (&eeTimer[0])
#define T0_MODE (&eeTimer[3])
#define T1_COUNT (&eeTimer[1])
#define T1_MODE (&eeTimer[2])
extern volatile int eeTimer[4];

/* bit 13: odd or even screen */
#undef GS_CSR
#define GS_CSR (&(unsigned long){(unsigned long)kernelTicks << 13})

#endif /* PS3_EEREGS_H */
