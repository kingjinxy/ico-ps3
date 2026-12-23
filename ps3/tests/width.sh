#!/bin/bash
# Builds ps3/build/width/ico.elf, the game with the check in width.c. Run it, then: ps3/tests/width.py TTY.log
cd "$(dirname "$0")/.."; P=${PS3DEV:-$HOME/ps3dev}; G=$P/ppu/bin/powerpc64-ps3-elf; O=build/width
mkdir -p $O
$G-gcc -O2 -mcpu=cell -std=gnu99 -c tests/width.c -o $O/width.o || exit 1
make -s -j${JOBS:-4} OUT=$O CHECK="-DWIDTH_CHECK -fsanitize=kernel-address --param asan-instrumentation-with-call-threshold=0 --param asan-stack=0 --param asan-globals=0 -g1 -gdwarf-3" \
    CHECKLINK="$O/width.o -Wl,--wrap=memcpy,--wrap=memset"
