#!/bin/bash
# Builds ps3/build/console/ico.elf, the game with the log in console.c. It needs the pad script /dev_hdd0/ico/pad.txt.
# TIMED=1: at 59.94 Hz, ended after 100 s, in the first room; otherwise as fast as it can, and the same every time.
# STEP=1: at 60 FPS. STAGE=N: starts there. STATE=1: a line for each frame, to compare with tools/ps2_record.
# RECORD=1: somebody plays, see console.c and replay.py. SECONDS_MAX=N: how long at most.
# FROM=N: draws nothing before game frame N, to get there sooner.
# PART=N: draws only the first N of each 80 frames, and with STATE=1 logs the RSX's times. BIG=1: draws 1280x720, see size.h.
# EFFECTS=0: full-screen effects on the RSX, not the SPUs, see src/effects.h. EFFECTS_ALL=1: each way for 80 frames in turn.
# WORK=N: with PART and STATE, logs what the PPU did for each list and each disc read, and each draw of frames N to N+7 and N+664 to N+671; PART=80 leaves out no frame. With SCENES the 24 frames from WORK, named as for SHOT.
# ROOMS=1: with PART, draws the last of each PART frames in 7 ways and logs times and pixels, see gs.c; ROOMS=3: only 3 ways. Both log each sprite once.
# COUNT=0: shadow volumes without the stencil, see src/gs.c.
# SOUNDS=1: logs the sounds the game starts and the commands to the sound driver.
# SILENT=1: mixes nothing, to see what mixing costs; sounds then never end and music does not move on.
# MOVIE=N[,N...]: saves what the TV gets in those half pictures of a movie, see console.c.
# SCENES=1: the cutscenes one after the other, see scenes.c; SCENES=N starts with the Nth. With TIMED=1 SECONDS_MAX=14400 STATE=1 PART=80 WORK=99999999 for tests/scenes.py; without TIMED as fast as the PS3 can, not held at 30.
# LATE=1, without TIMED: each list is only read when the game waits for it; pictures and STATE must be the same as without.
# SHOT=N[,N...]: saves the pictures and the drawing lists of those game frames; with SCENES scene * 1000000 + stage * 10000 + frame since the scene came to that room.
# PROFILE=1: with SCENES, which of the game's functions take the time, a file for each scene, see profile.py; PROFILE=ROOM: only that room, a file for each 300 frames. Its own folder, as all is compiled anew.
cd "$(dirname "$0")/.."; P=${PS3DEV:-$HOME/ps3dev}; O=build/console
[ "$PROFILE" ] && O=build/profile && export CHECK="-finstrument-functions -finstrument-functions-exclude-file-list=vu0.h,vu0game.h,swap,mixer,/include/"
mkdir -p $O
$P/ppu/bin/powerpc64-ps3-elf-gcc -O2 -mcpu=cell -std=gnu99 -DTIMED=${TIMED:-0} -DSTEP=${STEP:-2} -DSTAGE=${STAGE:-0} -DSTATE=${STATE:-0} -DSHOT=${SHOT:--1} -DRECORD=${RECORD:-0} -DFROM=${FROM:-0} -DPART=${PART:-0} ${BIG:+-DBIG} ${EFFECTS_ALL:+-DEFFECTS_ALL} ${ROOMS:+-DROOMS=$ROOMS} ${WORK:+-DWORK=$WORK} ${SOUNDS:+-DSOUNDS} ${SILENT:+-DSILENT} ${MOVIE:+-DMOVIE=$MOVIE} ${SCENES:+-DSCENES -DSCENES_FROM=$((SCENES-1))} ${BEEP:+-DBEEP=$BEEP} ${PROFILE:+-DPROFILE=$PROFILE} ${SECONDS_MAX:+-DSECONDS=$SECONDS_MAX} -I$P/ppu/include -c tests/console.c -o $O/console.o || exit 1
rm -f $O/ps3/src/{gs,screen}.o $O/strips.o # nor BIG, EFFECTS and COUNT
rm -f $O/ico.elf # make does not know console.o; -W: nor that BIG changes the SPU program
W=; for f in write main scePadRead swapFile sceCdRead sceCdReadIOPm debug_TryToGetStartStage screenShrink sceDmaSend gsList sceGsSwapDBuff sysUtilRegisterCallback mixer_mix ${SOUNDS:+mixer_tick SgSePlay} ${MOVIE:+gcmSetWaitFlip movieField moviePicture vdecGetPicture vdecDecodeAu sceCdStRead} ${SCENES:+gcmSetFlipMode sceGsSyncPath GetRootPosition scePadGetState scePadSetActDirect $(sed -n 's/^ANSWER([^,]*, \([a-zA-Z_]*\), (.*/\1/p' tests/scenes.c)}; do W=$W,--wrap=$f; done
EXTRA="${BIG:+-DBIG} ${LATE:+-DLATE} -DEFFECTS=${EFFECTS:-1} -DCOUNT=${COUNT:-1} ${ROOMS:+-DCOMMANDS=0x400000}" make -W spu/effects.c -s -j${JOBS:-4} OUT=$O CHECKLINK="$O/console.o -Wl$W -llv2"
