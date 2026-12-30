#!/usr/bin/env python3
"""Records a play session of the PS2 game (PAL disc, 60 Hz mode) in PCSX2, or replays one.

    tools/ps2_record/record.py NAME [--stage N]        opens PCSX2; play, then close its window
    tools/ps2_record/record.py NAME --replay PAD.TXT   plays the script without a window (needs Xvfb and ~/ps2dev)

--stage N starts in that stage (1 to 105) instead of at the title. --seconds S ends after S seconds.

Writes recordings/NAME/ (not in git):
  pad.txt    what was pressed, in the form of ps3/src/controller.c: "READS BUTTONS LX LY RX RY"
  state.txt  one line for each game frame, see HEAD
  N.png      with --shot N[,N...]: the finished picture when about frame N starts (its name has the exact one);
             N.tv.png: the same as shown on the TV. Each save state has frame N and the TV's N-1, so ask for two in a row
Reads the game's memory through PINE, once a frame, while the game waits for the screen. Your PCSX2 settings and memory cards are not
changed: each run has its own copy and an empty card. Your keys work, and also the first controller. Do not load save states.
"""
import argparse, glob, os, re, shutil, signal, socket, struct, subprocess, sys, tempfile, time

import picture

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
USER = os.path.expanduser("~/.config/PCSX2")
MIPS = os.path.expanduser("~/ps2dev/ee/bin/mips64r5900el-ps2-elf-")
HEAD = "# frame screens stage layout seed | boy: x y z motion | girl: x y z motion | buttons lx ly rx ry"
SLOT = 28012
SETTINGS = {"EnablePINE": "true", "PINESlot": str(SLOT), "EnablePatches": "false", "EnableCheats": "false", "EnableGameFixes": "false",
            "EnableWideScreenPatches": "false", "EnableNoInterlacingPatches": "false", "vuThread": "false", "EECycleRate": "0",
            "EECycleSkip": "0", "ManuallySetRealTimeClock": "true", "SaveStateOnShutdown": "false", "ConfirmShutdown": "false",
            "Slot1_Enable": "true", "Slot1_Filename": "Mcd001.ps2", "Slot2_Enable": "false", "StartPaused": "false"}
# addresses of the PAL game (build/pal/ico.syms.elf)
FRAME, SCREENS, READY, STAGE, LAYOUT = 0x639D90, 0x639C80, 0x639C90, 0x639D10, 0x63B60C
BOY, GIRL, STATUS, REENT, PAD = 0x639EA4, 0x639EA8, 0x28F4C0, 0x54CEAC, 0x29BC40
PADREAD, START_STAGE = 0x2681B0, 0x101D44
MOTION = 0x4A0  # ctrl.motion in the object


def patched_elf(stage, script):
    """the disc's program in 60 Hz mode, with a start stage and a pad script if given"""
    elf = bytearray(open(f"{ROOT}/baserom/pal/baseelf.elf", "rb").read())
    off, va, _, size = struct.unpack_from("<4I", elf, 52 + 4)
    assert struct.unpack_from("<H", elf, 44)[0] == 1

    def word(a, new=None):
        assert va <= a < va + size
        if new is not None:
            struct.pack_into("<I", elf, a - va + off, new)
        return struct.unpack_from("<I", elf, a - va + off)[0]

    assert (word(STATUS), word(STATUS + 4)) == (1, 2)
    word(STATUS, 0)
    if stage:
        assert word(START_STAGE) == 0x0C06CBD6
        word(START_STAGE, 0x24020000 | stage)
    if script is not None:
        with tempfile.TemporaryDirectory() as t:
            here = os.path.dirname(os.path.abspath(__file__))
            open(t + "/ld", "w").write("SECTIONS { . = 0xC0000; .all : { *(.first) *(.text*) *(.rodata*) *(.data*) *(.sdata*) *(.bss*) "
                                       "*(.sbss*) *(COMMON) } /DISCARD/ : { *(*) } }")
            subprocess.run([MIPS + "gcc", "-O2", "-G0", "-ffreestanding", "-nostdlib", "-fno-toplevel-reorder", "-T", t + "/ld", "-Wl,-e,hook",
                            here + "/hook.c", "-o", t + "/h.elf"], check=True)
            subprocess.run([MIPS + "objcopy", "-O", "binary", "--set-section-flags", ".all=alloc,load,contents", t + "/h.elf", t + "/h.bin"],
                           check=True)
            at = [int(l.split()[0], 16) for l in subprocess.run([MIPS + "nm", t + "/h.elf"], capture_output=True, text=True).stdout.splitlines()
                  if l.endswith(" original")][0]
            code = bytearray(open(t + "/h.bin", "rb").read())
        struct.pack_into("<2I", code, at - 0xC0000, word(PADREAD), word(PADREAD + 4))
        assert len(code) <= 0x1000
        data = bytes(code).ljust(0x1000, b"\0") + b"".join(struct.pack("<IH4B2x", *l) for l in script) + bytes(12)
        assert len(data) < 0x3F000, "script too long"
        word(PADREAD, 0x08000000 | 0xC0000 >> 2)
        word(PADREAD + 4, 0)
        assert not any(elf[84:116])
        elf += bytes(-len(elf) % 4096)
        struct.pack_into("<8I", elf, 84, 1, len(elf), 0xC0000, 0xC0000, len(data), len(data), 7, 16)
        struct.pack_into("<H", elf, 44, 2)
        elf += data
    return elf


def read_script(path):
    lines = []
    for l in open(path):
        f = l.split()
        if f:
            lines.append((int(f[0]), int(f[1], 16), *[int(x) for x in f[2:]], *[128] * (6 - len(f))))
    return lines


def private_config(home, headless):
    p = home + "/PCSX2"
    for d in ("inis", "memcards", "sstates", "snaps", "logs", "gamesettings", "cache"):
        os.makedirs(f"{p}/{d}")
    os.symlink(USER + "/bios", p + "/bios")
    want = dict(SETTINGS, OutputMuted="true", Renderer="13") if headless else SETTINGS
    out, section, seen = [], "", set()
    sdl = """Up=DPadUp Right=DPadRight Down=DPadDown Left=DPadLeft Triangle=FaceNorth Circle=FaceEast Cross=FaceSouth Square=FaceWest
        Select=Back Start=Start L1=LeftShoulder L2=+LeftTrigger R1=RightShoulder R2=+RightTrigger L3=LeftStick R3=RightStick LUp=-LeftY
        LRight=+LeftX LDown=+LeftY LLeft=-LeftX RUp=-RightY RRight=+RightX RDown=+RightY RLeft=-RightX"""
    sdl = dict(x.split("=") for x in sdl.split())
    for l in open(USER + "/inis/PCSX2.ini"):
        k = l.split("=", 1)[0].strip()
        if l.startswith("["):
            section = l.strip()
        if k in want:
            l = f"{k} = {want[k]}\n"
            seen.add(k)
        out.append(l)
        if section == "[Pad1]" and k in sdl and "SDL-" not in l:
            out.append(f"{k} = SDL-0/{sdl[k]}\n")
    missing = set(want) - seen
    assert not missing, f"not in PCSX2.ini: {missing}"
    open(p + "/inis/PCSX2.ini", "w").writelines(out)


class Pine:
    def __init__(self):
        self.s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        self.s.settimeout(5)
        self.s.connect(os.path.join(os.environ.get("XDG_RUNTIME_DIR", "/tmp"), f"pcsx2.sock.{SLOT}"))

    def words(self, *addresses):
        """32-bit words, or None while no game runs"""
        m = b"".join(struct.pack("<BI", 2, a) for a in addresses)
        self.s.sendall(struct.pack("<I", 4 + len(m)) + m)
        r = b""
        while len(r) < 4 or len(r) < struct.unpack_from("<I", r)[0]:
            b = self.s.recv(65536)
            if not b:
                raise ConnectionError
            r += b
        return struct.unpack(f"<{len(addresses)}I", r[5:]) if r[4] == 0 else None


    def save(self, slot):
        """a save state, written while the game goes on"""
        self.s.sendall(struct.pack("<IBB", 6, 9, slot))
        self.s.recv(5)

    def write(self, address, word):
        self.s.sendall(struct.pack("<IBII", 13, 6, address, word))
        self.s.recv(5)


def number(w):
    return struct.unpack("<f", struct.pack("<I", w))[0]


def place(p, sub):
    """position and motion of an object, as GetRootPosition gives it"""
    if not sub:
        return "- - - -"
    w = p.words(sub, sub + 4, *[sub + 0xA0 + 4 * i for i in range(4)], sub + MOTION, sub + 0x160)
    v = [number(x) for x in w[2:6]]
    if w[0]:  # held by another object: through its matrix
        o = p.words(w[0] + 0x15C)[0]
        m = p.words(o + 12)[0] + 64 * w[1]
        m = [number(x) for x in p.words(*[m + 4 * i for i in range(16)])]
        v = [sum(m[4 * j + i] * v[j] for j in range(4)) for i in range(3)]
    v[1] += number(w[7])  # the root's height
    return "%.3f %.3f %.3f %d" % (*v[:3], w[6])


def frame(p, count):
    """one line of state.txt, or None if the game went on meanwhile"""
    w = p.words(SCREENS, STAGE, LAYOUT, REENT, BOY, GIRL, PAD + 0xC, PAD + 0x194, STATUS)
    subs = p.words(*[(g or BOY - 0x15C) + 0x15C for g in w[4:6]])
    seed = p.words(w[3] + 88)[0] if w[3] else 0
    b = struct.pack("<2I", *p.words(PAD + 0x10 + 32 * (w[6] & 1), PAD + 0x14 + 32 * (w[6] & 1)))
    held = ((b[2] << 8 | b[3]) ^ 0xFFFF) if not w[7] else 0
    rx, ry, lx, ly = b[4:8] if not w[7] else (128,) * 4
    text = "%d %d %d %d %08x | %s | %s | %04x %d %d %d %d" % (count, w[0], w[1], w[2], seed, place(p, w[4] and subs[0]),
                                                          place(p, w[5] and subs[1]), held, lx, ly, rx, ry)
    if p.words(FRAME, READY) != (count, 1):
        return None
    return text, (held, lx, ly, rx, ry), w[8], w[7]


def record(alive, out, shots):
    """follows the game until it ends"""
    p, last, run, frames, missed = None, None, None, 0, 0
    with open(out + "/state.txt", "w") as state, open(out + "/pad.txt", "w") as pad:
        print(HEAD, file=state)
        try:
            while alive():
                time.sleep(0.001)
                try:
                    p = p or Pine()
                    w = p.words(FRAME, READY)
                    if w is None or w[1] != 1 or w[0] == last or w[0] == 0:
                        continue
                    f = frame(p, w[0])
                except OSError:
                    p = None
                    time.sleep(0.2)
                    continue
                except (TypeError, struct.error):  # no game yet, or a pointer that is not set up
                    continue
                if f is None:
                    continue
                if f[2] and not frames % 600:
                    print("The game is in 50 Hz mode: choose 60 Hz, or the recording cannot be compared.", flush=True)
                gap = w[0] - last - 1 if last else 0
                if gap:
                    print(f"frame {w[0]}: {gap} missed", flush=True)
                    missed += abs(gap)
                last, frames = w[0], frames + 1
                if shots and w[0] >= shots[0]:
                    p.save(10 - len(shots))
                    del shots[0]
                print(f[0], file=state, flush=frames % 30 == 0)
                if not run and f[3]:  # the game does not read the controller yet
                    pass
                elif run and run[1] == f[1]:
                    run[0] += 1 + max(gap, 0)
                else:
                    if run:
                        print(run[0], "%04x %d %d %d %d" % run[1], file=pad, flush=True)
                    run = [1 + max(gap, 0), f[1]]
        finally:
            if run:
                print(run[0], "%04x %d %d %d %d" % run[1], file=pad)
    print(f"{frames} frames, {missed} missed: {out}")


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("name")
    a.add_argument("--stage", type=int, default=0)
    a.add_argument("--replay", metavar="PAD.TXT")
    a.add_argument("--seconds", type=float, default=1e9)
    a.add_argument("--shot", default="", metavar="N[,N...]")
    a.add_argument("--headless", action="store_true", help=argparse.SUPPRESS)
    a.add_argument("--pcsx2", default=os.path.expanduser("~/Downloads/pcsx2-v2.8.2-linux-appimage-x64-Qt.AppImage"))
    a = a.parse_args()
    headless = a.headless or a.replay is not None
    if not re.fullmatch(r"[\w.-]+", a.name) or not 0 <= a.stage <= 105:
        sys.exit("NAME: letters, digits, . _ - only; stage: 1 to 105")
    shots = sorted(int(x) for x in a.shot.split(",") if x)
    if shots and (len(shots) > 9 or not headless):
        sys.exit("--shot: at most 9, and only with --replay")
    out = f"{ROOT}/recordings/{a.name}"
    if os.path.exists(out):
        sys.exit(f"{out} exists already")
    elf = patched_elf(a.stage, read_script(a.replay) if a.replay else None)
    home = tempfile.mkdtemp(prefix="ico_record_")
    unit = f"icorecord{os.getpid()}"
    xvfb = None
    try:
        private_config(home, headless)
        open(home + "/ico.elf", "wb").write(elf)
        env = dict(os.environ, XDG_CONFIG_HOME=home)
        if headless:
            r, w = os.pipe()
            xvfb = subprocess.Popen(["Xvfb", "-displayfd", str(w), "-screen", "0", "800x600x24"], pass_fds=[w], stderr=subprocess.DEVNULL)
            env.update(DISPLAY=":" + os.read(r, 9).decode().strip(), QT_QPA_PLATFORM="xcb")
            env.pop("WAYLAND_DISPLAY", None)
        os.makedirs(out)
        open(out + "/info.txt", "w").write(f"PAL, 60 Hz, stage {a.stage or 'title'}, replay of {a.replay}\n")
        proc = subprocess.Popen(["systemd-run", "--user", "--scope", "-q", f"--unit={unit}", "-p", "MemoryMax=2500M", "-p", "MemorySwapMax=0",
                                 a.pcsx2, "-batch", "-fastboot", "-nofullscreen", "-elf", home + "/ico.elf", "--",
                                 ROOT + "/baserom/Ico_PAL.iso"],
                                env=env, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        end = time.time() + a.seconds
        signal.signal(signal.SIGTERM, lambda *_: sys.exit(1))
        try:
            record(lambda: proc.poll() is None and time.time() < end, out, shots)
        except KeyboardInterrupt:
            pass
    finally:
        subprocess.run(["systemctl", "--user", "stop", f"{unit}.scope"], stderr=subprocess.DEVNULL)
        if xvfb:
            xvfb.terminate()
        for f in glob.glob(home + "/PCSX2/sstates/*.p2s"):
            image, n = picture.from_state(f)
            image.save(f"{out}/{n}.png")
            picture.from_state(f, picture.SHOWN)[0].save(f"{out}/{n - 1}.tv.png")
        shutil.rmtree(home, ignore_errors=True)


if __name__ == "__main__":
    main()
