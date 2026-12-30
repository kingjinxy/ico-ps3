#!/usr/bin/python3
"""The PS2 game (PAL disc, 60 Hz mode) plays its cutscenes by itself in PCSX2, as movie mode does on the PS3 (docs/cutscenes.md).

    tools/ps2_record/scenes.py NAME [--from N] [--seconds S] [--shot FRAME[,...]] [--speed X]

Writes recordings/NAME/scenes.log (not in git): SCENE, BEGIN, END lines as on the PS3, and for each game frame
    FRAME SCREENS STAGE LAYOUT | boy x z | work MS      work: the EE's time for the frame before; PCSX2 leaves out waiting for memory, so the PS2 needs more
--shot: up to 9 save states, FRAME.p2s: all of the PS2's memory, for picture.py and the drawing lists. Named as SHOT with SCENES on the PS3: scene * 1000000 +
    stage * 10000 + frame since the scene came to that room. The game waits at that frame until the state is saved, with all drawing done.
It always draws, in software: without (Renderer 11) PCSX2 2.8.2 quits in the second room. The original program runs; only the calls listed in CALLS go to scenes.c, and only from other source files."""
import argparse, glob, os, re, shutil, signal, struct, subprocess, sys, tempfile, time

import record

ROOT = record.ROOT
CC, SYMS, MAP = f"{ROOT}/tools/cc/ee-gcc2.9-991111", f"{ROOT}/build/pal/ico.syms.elf", f"{ROOT}/build/pal/ico.pal.map"
PLACE, OUT, ROWS, TEXT = 0xC0000, 0xC8000, 4096, 16384
HELD = OUT + 8 + 32 * ROWS + TEXT
HZ = 0x1B97C4  # kanbanBoot.c, the answer "50 Hz" at the start: systemStatus[0] = 1, here 0 as well
ROW = struct.Struct("<6I2f")
# numbers as the PS2 has them: with PCSX2's normal settings a huge number times 0 isn't 0, and a lightning bolt of room 43 is then drawn without end
ACCURATE = ["fpuExtraOverflow", "fpuFullMode", "vu0ExtraOverflow", "vu0SignOverflow", "vu1ExtraOverflow", "vu1SignOverflow"]


def run(*a, **k):
    return subprocess.run(a, check=True, capture_output=True, text=True, **k).stdout


def program(first, shots):
    """the hook as bytes, and the addresses of its functions"""
    env = dict(os.environ, PATH=CC + "/bin:" + os.environ["PATH"])
    game = {}
    for l in run("nm", SYMS).splitlines():
        a, _, n = l.split()
        game.setdefault(n, []).append(int(a, 16))
    here = os.path.dirname(os.path.abspath(__file__))
    calls = ["scePadRead", "gsb_TakeSnap", "GetRootPosition"] + re.findall(r"^ANSWER\([^,]*, (\w+), \(", open(f"{ROOT}/ps3/tests/scenes.c").read(), re.M)
    with tempfile.TemporaryDirectory() as t:
        run(CC + "/ee-gcc", "-B", CC + "/gcc-lib/ee/2.9-ee-991111-01/", "-S", "-O2", "-mips3", "-EL", "-G", "0", f"-DSCENES_FROM={first - 1}", "-DSHOTS=" + (",".join(map(str, shots)) or "-1"),
            here + "/scenes.c", "-o", t + "/h.s", env=env, cwd=here)
        run(CC + "/bin/as", "-EL", "-mcpu=5900", "-mabi=eabi", "-G", "0", "-o", t + "/h.o", t + "/h.s", env=env)
        need = [l.split()[-1] for l in run("nm", "-u", t + "/h.o").splitlines()]
        script = f"out = {OUT};\n"
        for n in need:
            if n != "out":
                at = game.get(n.removeprefix("__real_"), [])
                assert len(at) == 1, f"{n}: {len(at)} in the game"
                script += f"{n} = {at[0]};\n"
        open(t + "/ld", "w").write(script + f"SECTIONS {{ . = {PLACE}; .all : {{ *(.text*) *(.rodata*) *(.data*) *(.sdata*) *(.bss*) *(.sbss*) "
                                   "*(COMMON) } /DISCARD/ : { *(*) } }\n")
        run(f"{ROOT}/tools/cc/binutils-2.10-ee/bin/ld", "-EL", "-T", t + "/ld", "-o", t + "/h.elf", t + "/h.o")
        run(record.MIPS + "objcopy", "-O", "binary", "--set-section-flags", ".all=alloc,load,contents", t + "/h.elf", t + "/h.bin")
        mine = {l.split()[2]: int(l.split()[0], 16) for l in run("nm", t + "/h.elf").splitlines()}
        code = open(t + "/h.bin", "rb").read()
    assert len(code) <= OUT - PLACE, len(code)
    return code, [(n, game[n][0], mine["__wrap_" + n]) for n in calls]


def patched_elf(first, shots):
    elf = record.patched_elf(0, None)
    off, va, _, size = struct.unpack_from("<4I", elf, 52 + 4)
    at = HZ - va + off
    assert struct.unpack_from("<I", elf, at)[0] == 0x24020001
    struct.pack_into("<I", elf, at, 0x24020000)
    files = [(int(m[1], 16), int(m[2], 16)) for m in re.finditer(r"^ \.text +0x(\w+) +0x(\w+) build", open(MAP).read(), re.M)]
    code, calls = program(first, shots)
    for name, old, new in calls:
        home = next((a, a + n) for a, n in files if a <= old < a + n)
        count = 0
        for a, n in files:
            if (a, a + n) != home:
                for at in range(a, a + n, 4):
                    if struct.unpack_from("<I", elf, at - va + off)[0] == 0x0C000000 | old >> 2:
                        struct.pack_into("<I", elf, at - va + off, 0x0C000000 | new >> 2)
                        count += 1
        print(f"{name}: {count} calls")
        assert count
    data = code.ljust(OUT - PLACE, b"\0") + bytes(HELD + 4 - OUT)
    elf += bytes(-len(elf) % 4096)
    struct.pack_into("<8I", elf, 84, 1, len(elf), PLACE, PLACE, len(data), len(data), 7, 16)
    struct.pack_into("<H", elf, 44, 2)
    return elf + data


def follow(alive, log, shots, states, home):
    p, rows, text, last = None, 0, 0, time.time()
    events, done = b"", False
    while alive():
        time.sleep(0.05)
        try:
            p = p or record.Pine()
            w = p.words(OUT, OUT + 4, HELD)
            if w and w[2]:
                p.save(len(states) + 1)
                states.append(w[2])
                while alive() and not glob.glob(f"{home}/PCSX2/sstates/*.{len(states):02}.p2s"):
                    time.sleep(0.1)
                time.sleep(1)
                p.write(HELD, 0)
                last = time.time()
                if states == shots:
                    return
            if not w or w[0] == rows:
                if rows and time.time() - last > 30:
                    print("no new frame for 30 s; screens", p.words(record.SCREENS)[0], file=log)
                    p.save(1)  # to see what it waits for
                    time.sleep(3)
                    print("screens", p.words(record.SCREENS)[0], file=log)
                    return
                continue
            last = time.time()
            if w[0] - rows > ROWS - 50 or w[1] - text > TEXT - 200:
                sys.exit("the game was faster than this script")
            if w[1] != text:
                a = [(text // 4 * 4 + 4 * i) for i in range((w[1] - text // 4 * 4 + 3) // 4)]
                b = struct.pack(f"<{len(a)}I", *p.words(*[OUT + 8 + ROW.size * ROWS + x % TEXT for x in a]))
                events = b[text % 4:][:w[1] - text]
                done = b"DONE" in events
            for i in range(rows, w[0], 32):
                n = range(i, min(i + 32, w[0]))
                v = p.words(*[OUT + 8 + ROW.size * (j % ROWS) + 4 * k for j in n for k in range(8)])
                for j in range(len(n)):
                    r = ROW.unpack(struct.pack("<8I", *v[8 * j:8 * j + 8]))
                    ready = r[5] - text  # events written before this frame
                    if ready > 0:
                        log.write(events[:ready].decode())
                        events, text = events[ready:], r[5]
                    print("%d %d %d %d | %.3f %.3f | work %.2f" % (*r[:4], r[6], r[7], r[4] / 294912), file=log)
            rows = w[0]
            log.flush()
            if r[3] == 55 and p.words(record.STATUS)[0]:
                sys.exit("the game is in 50 Hz mode")
            if done:
                log.write(events.decode())
                return
        except OSError:
            if rows and time.time() - last > 30:
                return
            p = None


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("name")
    a.add_argument("--from", type=int, default=1, dest="first")
    a.add_argument("--seconds", type=float, default=1e9)
    a.add_argument("--shot", default="")
    a.add_argument("--speed", type=float, default=10)
    a.add_argument("--pcsx2", default=os.path.expanduser("~/Downloads/pcsx2-v2.8.2-linux-appimage-x64-Qt.AppImage"))
    a = a.parse_args()
    shots = sorted(int(x) for x in a.shot.split(",") if x)
    if not re.fullmatch(r"[\w.-]+", a.name) or len(shots) > 9:
        sys.exit("NAME: letters, digits, . _ - only; at most 9 shots")
    free = int(re.search(r"MemAvailable: +(\d+)", open("/proc/meminfo").read())[1]) >> 10
    if free < 4000:
        sys.exit(f"only {free} MB of memory free, 4000 needed: not started")
    elf = patched_elf(a.first, shots)
    out = f"{ROOT}/recordings/{a.name}"
    os.makedirs(out)
    record.SETTINGS.update(NominalScalar=str(a.speed), **dict.fromkeys(ACCURATE, "true"))
    home = tempfile.mkdtemp(prefix="ico_record_", dir="/var/tmp")  # /tmp is in memory on some PCs
    unit, xvfb, states = f"icoscenes{os.getpid()}", None, []
    try:
        record.private_config(home, True)
        open(home + "/ico.elf", "wb").write(elf)
        r, w = os.pipe()
        xvfb = subprocess.Popen(["Xvfb", "-displayfd", str(w), "-screen", "0", "800x600x24"], pass_fds=[w], stderr=subprocess.DEVNULL)
        env = dict(os.environ, XDG_CONFIG_HOME=home, DISPLAY=":" + os.read(r, 9).decode().strip(), QT_QPA_PLATFORM="xcb")
        env.pop("WAYLAND_DISPLAY", None)
        proc = subprocess.Popen(["systemd-run", "--user", "--scope", "-q", f"--unit={unit}", "-p", "MemoryMax=2000M", "-p", "MemorySwapMax=0",
                                 "choom", "-n", "1000", "--", a.pcsx2, "-batch", "-fastboot", "-nofullscreen", "-elf", home + "/ico.elf", "--",
                                 ROOT + "/baserom/Ico_PAL.iso"],
                                env=env, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        until = time.time() + a.seconds
        signal.signal(signal.SIGTERM, lambda *_: sys.exit(1))
        with open(out + "/scenes.log", "w") as log:
            follow(lambda: proc.poll() is None and time.time() < until, log, shots, states, home)
        print("PCSX2 quit by itself" if proc.poll() is not None else "ended")
    finally:
        subprocess.run(["systemctl", "--user", "stop", f"{unit}.scope"], stderr=subprocess.DEVNULL)
        if xvfb:
            xvfb.terminate()
        for f in glob.glob(home + "/PCSX2/sstates/*.p2s"):
            slot = int(f[-6:-4])
            shutil.move(f, f"{out}/{states[slot - 1] if slot <= len(states) else 'stuck'}.p2s")
        shutil.rmtree(home, ignore_errors=True)


if __name__ == "__main__":
    main()
