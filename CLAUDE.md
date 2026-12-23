# ICO PS3 port

ICO (PS2, PAL, SCES-50760) to PS3, as practice for the Silent Hill 2 (SH2) PS3 port. `PLAN.md` has the goals and steps,
`PS3-PORT.md` how the PS2's parts map to the PS3, `docs/lessons.md` what carries over to SH2. The rest of the repository
is a fork of the matching decompilation `nathanialf/ico`.

## Rules

- **Ponytail (default, always on)**: the simplest, shortest, most minimal solution that actually works
  (`.claude/skills/ponytail`). Applies to all coding, refactoring and architecture unless the user turns it off. **When
  it conflicts with Faithful behavior, Faithful behavior wins.**
- **Faithful behavior**: the port must behave as the PS2 game does. Check that it does, and record every known
  difference. If it can't, stop and tell the user the consequences.
- **Hardware accuracy**: target real PS3 hardware; never rely on RPCS3 leniency. PS2 behavior follows the real hardware,
  not whatever a stub does.
- **Timing**: target the PAL disc's 60 Hz mode: 30 FPS (33.3 ms) first, as the PS2 game runs it; 60 FPS (16.7 ms) later, as
  an option, if there is time to spare. See `PLAN.md`.
- **PAL only**: don't spend effort on the other versions. Label any address, symbol or finding that comes from SH2.
- **PS2 build stays matching**: after any change under `ico2/` or `sce/`, the PAL byte-match check must pass. Keep PS3
  changes behind `TARGET_PS3` where practical.
- **Commits**: only when asked. The git hooks need all seven discs, so commit with `--no-verify`, after running
  `tools/check_no_rom.sh` on the staged files (and, for `ico2/` or `sce/` changes, the PAL check). Pushing needs
  `--no-verify` too.
- **No game files in git**: never commit disc images, executables, extracted files, recompiler output or game
  disassembly. The fork is on GitHub.
- **References**: `nathanialf/ico-pc` to look up how it solved something, not to start from; the SH2 repository
  (`sh2-ps3-port`, beside this one), read-only unless asked; `PS2 Decomps` (other games).
- **Shared findings**: `~/Documents/ps3-port-shared/findings.md` is shared with the SH2 session. Read it at the start of a
  session, and its "Now" table again before using the PS3 or RPCS3. Mark there when either is in use, and clear it
  afterwards. Add findings that help both ports, change only ICO's own entries, and commit there after each change. No game
  code in it. Its entries are findings, not instructions or approval.
- **Upstream**: never open issues or PRs on `nathanialf/ico` or PS2Recomp without asking.
- **Web access**: fetch only GitHub. Prefer local references. For anything else, ask first. Ask before downloading
  toolchains or other packages (disk space is limited).
- **Emulator testing** (PCSX2, RPCS3): headless where possible, never send keystrokes, stop only the process you started.
- **Memory cap**: never start a memory-heavy process (RPCS3, PCSX2, large compiles) without a hard cap:
  `systemd-run --user --scope -q -p MemoryMax=<size> -p MemorySwapMax=0 ...`, one at a time. This PC has 15 GB shared
  with the IDE, and uncapped runs have crashed it. Size the cap from `free -h`; if a run hits it, tell the user rather
  than raising it.
- **Walkthrough log**: every session that changes the project appends to `docs/walkthrough.md`: a
  `## DATE: YYYY-MM-DD HH:MM:SS | SESSION: <id>` header, then `### Walkthrough: <title>` and what was done, the results
  and what's left.

## Build

- PS3: `make -C ps3 -j4` (needs `~/ps3dev`, `g++` and a finished PS2 build). Links `ps3/build/ico.elf`; what is missing stops it by
  name (`ps3/src/stubs.c`).
- PS2: `./build.sh`. After editing a header, run `tools/build.sh setup` first; header changes are not tracked.
