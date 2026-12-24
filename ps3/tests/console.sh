#!/bin/bash
# Builds ps3/build/console/ico.elf, the game with the log in console.c. It needs the pad script /dev_hdd0/ico/pad.txt.
# TIMED=1: at 59.94 Hz, ended after 100 s, in the first room; otherwise as fast as it can, and the same every time.
# STEP=1: at 60 FPS. STAGE=N: starts there. STATE=1: a line for each frame, to compare with tools/ps2_record.
# RECORD=1: somebody plays, see console.c and replay.py. SECONDS_MAX=N: how long at most.
# FROM=N: draws nothing before game frame N, to get there sooner.
# SHOT=N[,N...]: saves the pictures of those game frames.
cd "$(dirname "$0")/.."; P=${PS3DEV:-$HOME/ps3dev}; O=build/console
mkdir -p $O
$P/ppu/bin/powerpc64-ps3-elf-gcc -O2 -mcpu=cell -std=gnu99 -DTIMED=${TIMED:-0} -DSTEP=${STEP:-2} -DSTAGE=${STAGE:-0} -DSTATE=${STATE:-0} -DSHOT=${SHOT:--1} -DRECORD=${RECORD:-0} -DFROM=${FROM:-0} ${BEEP:+-DBEEP=$BEEP} ${SECONDS_MAX:+-DSECONDS=$SECONDS_MAX} -I$P/ppu/include -c tests/console.c -o $O/console.o || exit 1
rm -f $O/ico.elf # make does not know console.o
W=; for f in write main scePadRead swapFile sceCdRead debug_TryToGetStartStage screenShrink sceDmaSend sceGsSwapDBuff sysUtilRegisterCallback; do W=$W,--wrap=$f; done
make -s -j${JOBS:-4} OUT=$O CHECKLINK="$O/console.o -Wl$W -llv2"
