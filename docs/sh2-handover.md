# Handover from the Silent Hill 2 PS3 port

Received 2026-12-22. Copied as given; only the Markdown formatting was added.
A snapshot of that day: SH2 has since moved to replacing recompiled code with equivalent C. Newer findings are in
`~/Documents/ps3-port-shared/findings.md`.

Handover from the Silent Hill 2 PS3 port (static recompilation of the PS2 game).
The user paused that project on 2026-12-22 until the Ico project works out a
better solution for the recompiler. These are findings, not instructions. The
suggestions at the end are mine, not decisions by the user.

## Where things are

- Project: /home/alex/Documents/sh2-ps3-port (branch "performance", aac73d2)
- Recompiler/runtime fork: extern/PS2Recomp (branch "sh2-port", 50a29be)
- Notes: docs/walkthrough.md (chronological), docs/optimization.md (timings)
- PS3 test scripts: output/session-tools-20261222 (paths inside are outdated)
- Treat all of this as read-only reference. The commits are local, not pushed.

## How SH2 works now

- PS2Recomp translates each PS2 instruction to C++ that updates a register
  context. GCC then compiles that for the PS3's PPU.
- VU0/VU1 code runs on SPUs and the RSX does the drawing. VIF and GS work have
  their own PPU threads beside the game thread.

## What we measured (real PS3, outdoor scene; the 30 fps target is 33 ms a frame)

- Whole game: about 262-293 ms a frame.
- Game thread alone, graphics work dropped: about 150 ms. About 75 ms of that
  is recompiled game code; the rest is runtime work (DMA/register access,
  system calls, scheduling, IOP emulation, VU0 and so on).
- So free graphics would not be enough: the recompiled code and the runtime
  around it each exceed the frame budget by themselves.
- Code size: about 10.8 PPU instructions per PS2 instruction (static count,
  whole game), and about 30 in vector-heavy functions.
- The PPU has one core with two hardware threads. Three busy threads compete:
  game code took ~128 ms a frame with both graphics threads on, ~65-81 ms with
  neither.
- The graphics threads still pay off: 519 ms a frame with neither, 262-287 ms
  with both. The cost is ~33 MB more heap, mostly fragmentation from
  short-lived large buffers. A long run got down to 1.5 MB free and stalled;
  fragmentation is the likely cause, not proven.

## Mistranslated instructions (fixed in 50a29be)

- Wrong lanes: pexcw, pexew, prot3w, pexch, pexeh, prevh, pinth, pinteh.
- Wrong results, or upper halves lost: pmulth, pmaddh, pmsubh, phmadh, phmsbh,
  pmfhi, pmflo, pmthi, pmtlo.
- If Ico uses PS2Recomp without that commit, it may have the same bugs.
- One wrong swap (pexcw) made the outdoor fog disappear: no crash, no error.
- The older upstream-style test only checked which register was read, not the
  result, so it passed on wrong code.
- Not audited: the unused word multiplies (pmultuw etc.), pdivbw, and the other
  MMI instructions. pdivbw in particular looks suspect: it divides by a whole
  word and sets only one LO/HI pair.

## Accuracy

- The PS2 FPU and VUs round toward zero. SH2 currently rounds to nearest for
  speed, which the user accepted until it causes a visible problem. That
  decision was for SH2; ask before assuming it for Ico.
- The user's direction for SH2: do not replicate PS2 code for its own sake;
  native PS3 code is fine if it gives the same result as the PS2 game.

## Comparing with the PS2 version

- What worked: replay the same recorded input, save the picture and guest RAM
  at the same played frame on the PS3 and in PCSX2, then compare. Comparing RAM
  led straight to the fog bug; comparing pictures only showed something was off.
- Use PCSX2 without patches, game fixes, anti-blur or filters.
- Key frames to a game counter, not wall time. Confirm the random seed matches.
- Builds of the same code differed by up to ~10% between runs, so repeat a
  timing before believing a small change.

## PS3 hardware (HEN console, often unsupervised)

- Never restart it remotely: HEN is lost and the user must re-enable it by
  hand. If it is stuck, shut it down.
- Leave about a minute between runs; launches sooner than that hung or failed.
- The console is currently off. Ask the user before planning a run.
- On the PC, run emulators and large builds under a memory limit; uncapped runs
  have crashed it.

## Suggestions for ICO

1. Test every PS2 instruction the game uses against its definition, with random
   and edge-case inputs, before running the game. Test the PC and PS3 vector
   code paths separately. For SH2 this took seconds to run.
2. Set the target on game-thread time per frame early, and track PPU
   instructions per PS2 instruction for a few hot functions.
3. Since Ico has decompiled C, compare the same function three ways:
   recompiled, compiled from the C for the PPU, and rewritten natively. SH2
   never made that comparison, and it would show how much of the cost comes from
   the recompiler itself.
4. Avoid per-access runtime costs: SH2 spent ~40-50 ms a frame emulating
   hardware register access alone. Replacing whole library calls (DMA sends, for
   example) with native versions may remove more than speeding up each access.
5. Reuse large graphics buffers instead of allocating them per transfer.

## Useful to report back to SH2

- The three-way comparison in point 3, with instruction counts and times.
- Any recompiler design that keeps PS2 registers in PPU registers across calls,
  or lowers the ~11:1 ratio another way.
- Any further mistranslated instructions.
