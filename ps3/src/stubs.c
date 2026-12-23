/*
 * Every Sony function the game calls that has no PS3 version yet, so that the game links (PLAN.md, step 1).
 *
 * TODO     stops the program and names the function: nothing may go on with an invented result.
 * NOTHING  has no job on the PS3 and stays like this; returns what the caller waits for.
 *
 * To write one for real, define it in its own file and delete its line here.
 */
#include <stdio.h>
#include <string.h>

extern long write(int fd, const void *buf, unsigned long n);

static void say(const char *s)
{
    write(1, s, strlen(s));
}

void debug_assertMessage(const char *file, int line, const char *mes)
{
    char no[32];
    sprintf(no, ":%d: ", line);
    say(file), say(no), say(mes), say("\n");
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

/* ---- threads, semaphores, interrupts (step 2) ---- */
TODO(CreateThread) TODO(DeleteThread) TODO(StartThread) TODO(ExitThread) TODO(TerminateThread)
TODO(ChangeThreadPriority) TODO(RotateThreadReadyQueue) TODO(GetThreadId) TODO(ReferThreadStatus)
TODO(SleepThread) TODO(WakeupThread) TODO(iWakeupThread) TODO(CancelWakeupThread)
TODO(SuspendThread) TODO(ResumeThread)
TODO(CreateSema) TODO(DeleteSema) TODO(SignalSema) TODO(WaitSema) TODO(ReferSemaStatus)
TODO(DIntr) TODO(EIntr)
TODO(AddIntcHandler) TODO(RemoveIntcHandler) TODO(EnableIntc) TODO(DisableIntc)
TODO(AddDmacHandler) TODO(RemoveDmacHandler) TODO(EnableDmac) TODO(DisableDmac)

/* ---- disc and files (step 2) ---- */
TODO(sceCdInit) TODO(sceCdMmode) TODO(sceCdDiskReady) TODO(sceCdGetDiskType) TODO(sceCdGetError)
TODO(sceCdStatus) TODO(sceCdSync) TODO(sceCdBreak) TODO(sceCdSearchFile) TODO(sceCdRead) TODO(sceCdReadIOPm)
TODO(sceCdReadClock)
TODO(sceCdStInit) TODO(sceCdStStart) TODO(sceCdStRead) TODO(sceCdStStat) TODO(sceCdStStop)
TODO(sceOpen) TODO(sceClose) TODO(sceRead) TODO(sceWrite) TODO(sceLseek)
/* the console's language setting; starting another program (demo discs only) */
TODO(sceScfGetLanguage) TODO(LoadExecPS2)

/* ---- controller (step 2) ---- */
TODO(scePadInit) TODO(scePadPortOpen) TODO(scePadRead) TODO(scePadGetState) TODO(scePadGetReqState)
TODO(scePadInfoAct) TODO(scePadInfoMode) TODO(scePadInfoPressMode) TODO(scePadEnterPressMode)
TODO(scePadSetActAlign) TODO(scePadSetActDirect) TODO(scePadSetMainMode)

/* ---- drawing: replaced by RSX code (step 5) ---- */
TODO(sceGsResetPath) TODO(sceGsResetGraph) TODO(sceGsSyncPath) TODO(sceGsSyncV)
TODO(sceGsGetIMR) TODO(sceGsPutIMR) TODO(sceGsPutDispEnv) TODO(sceGsSwapDBuff)
TODO(sceGsSetDefDBuff) TODO(sceGsSetDefDispEnv) TODO(sceGsSetHalfOffset)
TODO(sceGsSetDefStoreImage) TODO(sceGsExecStoreImage)
TODO(sceDmaReset) TODO(sceDmaGetChan) TODO(sceDmaSend)

/* ---- memory card: saves (step 6) ---- */
TODO(sceMcInit) TODO(sceMcSync) TODO(sceMcGetInfo) TODO(sceMcGetDir) TODO(sceMcChdir) TODO(sceMcMkdir)
TODO(sceMcOpen) TODO(sceMcClose) TODO(sceMcRead) TODO(sceMcWrite) TODO(sceMcSeek) TODO(sceMcFlush)
TODO(sceMcDelete) TODO(sceMcFormat) TODO(sceMcUnformat)

/* ---- sound (step 6) ---- */
/* copies to the sound memory */
TODO(sceSifSetDma) TODO(sceSifDmaStat) TODO(sceSifAllocIopHeap) TODO(sceSifFreeIopHeap)
TODO(SgInit) TODO(SgSndn2RemoteInit) TODO(SgSndn2RemoteSync) TODO(SgSetTickMode) TODO(SgCalledTickProc)
TODO(SgSetMasterVol) TODO(SgSetOutputMode) TODO(SgSetDigitalOutputMode)
TODO(SgSetReverbType) TODO(SgSetReverbDepth) TODO(SgSetReverbEndAddr)
TODO(SgDmaWrite) TODO(SgGetDmaTransferStatus) TODO(SgGetSlotStatus) TODO(SgGetSpuSlotMalloc)
TODO(SgVabOpenFakeBody) TODO(SgVabClose)
TODO(SgSePlay) TODO(SgSeStop) TODO(SgSetSeMasterVol) TODO(SgSetSePitchDirect) TODO(SgSetSeVolDirect)
TODO(SgBgmOpen) TODO(SgBgmClose) TODO(SgBgmPlay) TODO(SgBgmStop) TODO(SgSetBgmVol)
TODO(SgStAdpcmInit) TODO(SgStAdpcmOpen) TODO(SgStAdpcmClose) TODO(SgStAdpcmPlay) TODO(SgStAdpcmStop)
TODO(SgStAdpcmIopReadAddr) TODO(SgStAdpcmChannelPitch) TODO(SgStAdpcmChannelVolume)
TODO(SgStPcmInit) TODO(SgStPcmQuit) TODO(SgStPcmOpen) TODO(SgStPcmClose) TODO(SgStPcmPlay) TODO(SgStPcmStop)
TODO(SgStPcmIopReadAddr) TODO(SgStPcmLseek) TODO(SgStPcmVolume) TODO(SgStPcmSetEffect)

/* ---- movies (step 6) ---- */
TODO(sceMpegInit) TODO(sceMpegCreate) TODO(sceMpegDelete) TODO(sceMpegReset) TODO(sceMpegAddCallback)
TODO(sceMpegAddStrCallback) TODO(sceMpegDemuxPssRing) TODO(sceMpegGetPicture) TODO(sceMpegIsEnd)
TODO(sceMpegIsRefBuffEmpty)
