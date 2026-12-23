#!/bin/bash
# Builds ps3/build/console/ico.elf, the game with the log in console.c. It needs the pad script /dev_hdd0/ico/pad.txt.
cd "$(dirname "$0")/.."; P=${PS3DEV:-$HOME/ps3dev}; O=build/console
mkdir -p $O
$P/ppu/bin/powerpc64-ps3-elf-gcc -O2 -mcpu=cell -std=gnu99 -I$P/ppu/include -c tests/console.c -o $O/console.o || exit 1
W=; for f in write main scePadRead swapFile sceCdRead; do W=$W,--wrap=$f; done
make -s -j${JOBS:-4} OUT=$O CHECKLINK="$O/console.o -Wl$W -llv2"
