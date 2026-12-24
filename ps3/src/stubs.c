/*
 * Every Sony function the game calls that has no PS3 version yet, so that the game links (PLAN.md, step 1).
 *
 * TODO     stops the program and names the function: nothing may go on with an invented result.
 * NOTHING  has no job on the PS3 and stays like this; returns what the caller waits for.
 * LATER    not written yet, but the game can run without: does nothing, and says so once in the log. A known gap each.
 *
 * To write one for real, define it in its own file and delete its line here.
 */
#include <stdio.h>
#include <string.h>

extern void effectsEnd(void);
extern long write(int fd, const void *buf, unsigned long n);

static void say(const char *s)
{
    write(1, s, strlen(s));
}

void debug_assertMessage(const char *file, int line, const char *mes)
{
    unsigned long *sp;
    char no[32];
    sprintf(no, ":%d: ", line);
    effectsEnd(); /* else the RSX could wait for the SPUs for good */
    say(file), say(no), say(mes), say("\ncalled from:");
    /* the return addresses, for: powerpc64-ps3-elf-addr2line -fe ps3/build/ico.elf ADDRESS... */
    for (sp = __builtin_frame_address(0); sp; sp = (unsigned long *)sp[0]) {
        sprintf(no, " %lx", sp[2]);
        say(no);
    }
    say("\nSTOPPED\n");
    __asm__ __volatile__("trap");
}

void debug_assert(const char *file, int line)
{
    debug_assertMessage(file, line, "assertion failed");
}

static int todo(const char *name)
{
    debug_assertMessage("ps3/src/stubs.c", 0, name);
    return 0;
}

#define TODO(f) int f() { return todo(#f); }
#define NOTHING(f, result) int f() { return result; }
#define LATER(f, result) int f() { static int said; if (!said++) say("later: " #f "\n"); return result; }

/* thread start parameter; the PS3 has no such register to set */
int _gp;

/* ---- nothing to do on the PS3 ---- */
/* data cache: the PPU and RSX see the same memory (check again when the RSX draws) */
NOTHING(FlushCache, 0)
/* the PS2's second processor and its modules */
NOTHING(sceSifInitRpc, 0)
NOTHING(sceSifRebootIop, 1)
NOTHING(sceSifSyncIop, 1)
NOTHING(sceSifLoadFileReset, 0)
NOTHING(sceSifLoadModule, 0)
NOTHING(sceSifInitIopHeap, 0)
NOTHING(sceFsReset, 0)
/* VU0 is in C */
NOTHING(sceVpu0Reset, 0)

/* ---- threads and interrupts are in kernel.c; these are for movies (step 6) ---- */
LATER(AddDmacHandler, 0) LATER(EnableDmac, 0)
LATER(RemoveDmacHandler, 0) LATER(DisableDmac, 0)

/* ---- the disc is in disc.c; these open single files ---- */
TODO(sceOpen) TODO(sceClose) TODO(sceRead) TODO(sceWrite) TODO(sceLseek)
/* the console's language setting: the first eight have the PS2's numbers, the others become English */
extern int sysUtilGetSystemParamInt(int id, int *value);
int sceScfGetLanguage(void)
{
    int lang;
    return sysUtilGetSystemParamInt(0x111, &lang) == 0 && lang < 8 ? lang : 1;
}
/* starting another program (demo discs only) */
TODO(LoadExecPS2)

/* ---- drawing: replaced by RSX code (step 5) ---- */
LATER(sceGsResetPath, 0) LATER(sceGsResetGraph, 0) LATER(sceGsSyncPath, 0) LATER(sceGsPutDispEnv, 0)
LATER(sceGsSetDefDBuff, 0) LATER(sceGsSetDefDispEnv, 0) LATER(sceGsSetHalfOffset, 0)
LATER(sceGsPutIMR, 0) LATER(sceGsGetIMR, 0) LATER(sceDmaReset, 0)

TODO(sceGsSetDefStoreImage) TODO(sceGsExecStoreImage)

/* a channel's registers, as memory nobody reads */
void *sceDmaGetChan(int i)
{
    static int channel[10][32];
    return channel[i];
}

/* ---- memory card: saves (step 6) ---- */
LATER(sceMcInit, 0)
/* no card */
LATER(sceMcGetInfo, 0)
int sceMcSync(int mode, int *cmd, int *result)
{
    *cmd = 1; /* GetInfo */
    *result = -12;
    return 1;
}
TODO(sceMcGetDir) TODO(sceMcChdir) TODO(sceMcMkdir)
TODO(sceMcOpen) TODO(sceMcClose) TODO(sceMcRead) TODO(sceMcWrite) TODO(sceMcSeek) TODO(sceMcFlush)
TODO(sceMcDelete) TODO(sceMcFormat) TODO(sceMcUnformat)

/* ---- sound (step 6) ---- */
LATER(SgInit, 0) LATER(SgSndn2RemoteInit, 0) LATER(SgSndn2RemoteSync, 0) LATER(SgSetTickMode, 0)
LATER(SgCalledTickProc, 0) LATER(SgSetMasterVol, 0) LATER(SgSetOutputMode, 0) LATER(SgSetDigitalOutputMode, 0)
LATER(SgSetReverbType, 0) LATER(SgSetReverbDepth, 0) LATER(SgSetReverbEndAddr, 0) LATER(SgDmaWrite, 0)
LATER(SgGetDmaTransferStatus, 0) LATER(SgStAdpcmInit, 0)
/* copies to the sound memory */
NOTHING(sceSifDmaStat, -1) /* finished */

LATER(SgGetSpuSlotMalloc, 0) LATER(SgGetSlotStatus, 0)
LATER(SgVabOpenFakeBody, 0) LATER(SgVabClose, 0)
/* no free voice; the game goes on without, and also without the vibration that comes with a sound */
LATER(SgSePlay, -1) LATER(SgBgmOpen, -1)
LATER(SgSeStop, 0) LATER(SgSetSeMasterVol, 0) LATER(SgSetSePitchDirect, 0) LATER(SgSetSeVolDirect, 0)
LATER(SgBgmClose, 0) LATER(SgBgmPlay, 0) LATER(SgBgmStop, 0) LATER(SgSetBgmVol, 0)
/* music and speech: never move on, so they also never end */
LATER(SgStAdpcmOpen, 0) LATER(SgStAdpcmClose, 0) LATER(SgStAdpcmPlay, 0) LATER(SgStAdpcmStop, 0)
LATER(SgStAdpcmIopReadAddr, 0) LATER(SgStAdpcmChannelPitch, 0) LATER(SgStAdpcmChannelVolume, 0)
/* the sound of movies */
TODO(SgStPcmInit) TODO(SgStPcmQuit) TODO(SgStPcmOpen) TODO(SgStPcmClose) TODO(SgStPcmPlay) TODO(SgStPcmStop)
TODO(SgStPcmIopReadAddr) TODO(SgStPcmLseek) TODO(SgStPcmVolume) TODO(SgStPcmSetEffect)

/* ---- movies (step 6); the game's mv_main.c skips them ---- */
TODO(sceMpegInit) TODO(sceMpegCreate) TODO(sceMpegDelete) TODO(sceMpegReset) TODO(sceMpegAddCallback)
TODO(sceMpegAddStrCallback) TODO(sceMpegDemuxPssRing) TODO(sceMpegGetPicture) TODO(sceMpegIsEnd)
TODO(sceMpegIsRefBuffEmpty)
