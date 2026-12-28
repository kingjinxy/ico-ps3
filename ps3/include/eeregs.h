/* The PS2's hardware registers that the game uses. The others keep their PS2 addresses and stop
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

/* the drawing channel, which GsBase.c and the movie player start themselves: nothing happens, as with sceDmaSend */
#undef D2_TADR
#define D2_TADR ((volatile int *)&eeDraw[3])
#undef D2_CHCR
#undef D2_MADR
#undef D2_QWC
#define D2_CHCR (&eeDraw[0])
#define D2_MADR (&eeDraw[1])
#define D2_QWC (&eeDraw[2])
extern volatile unsigned int eeDraw[4];

/* the channel to the movie decoder: movie.c goes through its list */
#undef D4_CHCR
#undef D4_MADR
#undef D4_TADR
#undef D4_QWC
#define D4_CHCR ((volatile int *)&eeMovie[0])
#define D4_MADR ((volatile int *)&eeMovie[1])
#define D4_TADR ((volatile int *)&eeMovie[2])
#define D4_QWC ((volatile int *)&eeMovie[3])
extern volatile unsigned int eeMovie[4];

/* all channels: memory that nobody reads */
#undef D_CTRL
#undef D_STAT
#undef D_ENABLER
#undef D_ENABLEW
#define D_CTRL ((volatile int *)&eeControl[0])
#define D_STAT ((volatile int *)&eeControl[1])
#define D_ENABLER ((volatile int *)&eeControl[2])
#define D_ENABLEW ((volatile int *)&eeControl[3])
extern volatile unsigned int eeControl[4];

/* bit 13: odd or even screen */
#undef GS_CSR
#define GS_CSR (&(unsigned long){(unsigned long)kernelTicks << 13})

#endif /* PS3_EEREGS_H */
