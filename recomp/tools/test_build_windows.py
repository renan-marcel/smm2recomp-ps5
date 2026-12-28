"""ps5/windows/build.py's own rules, without the game, the tools or a console: what is compiled again, what may be
deleted, what the package keeps.  python -I tools/test_build_windows.py   (Windows)"""
import argparse
import concurrent.futures
import importlib.util
import os
import re
import struct
import subprocess
import tempfile
import threading
import time
from pathlib import Path

spec = importlib.util.spec_from_file_location("build_windows", Path(__file__).resolve().parent.parent / "ps5" / "windows" / "build.py")
mod = importlib.util.module_from_spec(spec)
spec.loader.exec_module(mod)

fails = 0


def check(c, what):
    global fails
    if not c:
        fails += 1
        print("FAIL", what)


def refused(f, what):
    try:
        f()
    except mod.BuildError:
        return
    check(False, what)


with tempfile.TemporaryDirectory() as t:
    root = Path(t).resolve()
    b = mod.Build(argparse.Namespace(jobs=2, builder=root / "builder", template=root / "template", out=root / "dist"))

    # An object is compiled again when its source, its flags or the tools change, and after a failure
    source, obj, runs, code = root / "a.c", root / "o" / "a.o", [], [0]
    source.write_text("int a;")

    def fake(command, **_):
        runs.append(command)
        if not code[0]:
            obj.write_bytes(b"obj")
        return subprocess.CompletedProcess(command, code[0], "", "a.c:1: error: no")
    real, mod.subprocess.run = mod.subprocess.run, fake
    check(b.compile((source, obj, ["-O1"], "t")) and not b.compile((source, obj, ["-O1"], "t")), "same inputs: once")
    check(b.compile((source, obj, ["-O2"], "t")), "other flags: again")
    check(b.compile((source, obj, ["-O2"], "u")), "other tools: again")
    source.write_text("int b;")
    code[0] = 1
    refused(lambda: b.compile((source, obj, ["-O2"], "u")), "a failed compilation stops the build")
    code[0] = 0
    check(b.compile((source, obj, ["-O2"], "u")), "after a failure: again, though the old object is there")
    check(len(runs) == 5, f"{len(runs)} compiler runs, expected 5")
    mod.subprocess.run = real

    # Only the build's own work folder may be deleted
    keep = root / "keep"
    keep.mkdir()
    refused(lambda: mod.wipe(keep), "wipe() refuses a folder outside recomp/work")
    refused(lambda: mod.wipe(mod.ROOT / "work" / ".." / "runtime"), "wipe() refuses a way out of recomp/work")
    check(keep.is_dir() and (mod.ROOT / "runtime").is_dir(), "and leaves it there")

    # The image's end: the highest PT_LOAD, memory size and not file size
    segments = [(1, 0x0, 0x10, 0x20), (6, 0x9000, 0x10, 0x10), (1, 0x4000, 0x10, 0x1234)]
    elf = bytearray(64)
    struct.pack_into("<Q", elf, 32, 64)
    struct.pack_into("<HH", elf, 54, 56, len(segments))
    for kind, address, stored, memory in segments:
        elf += struct.pack("<IIQQQQQQ", kind, 4, 0, address, address, stored, memory, 0x4000)
    (root / "x.elf").write_bytes(elf)
    check(mod.image_end(root / "x.elf") == 0x5234, "image_end")

    # A step's state counts only after done()
    state = mod.State(root / "state")
    check(not state.fresh("s", "k"), "a new step is not fresh")
    state.done("s", "k")
    check(state.fresh("s", "k") and not state.fresh("s", "other"), "fresh for its own key only")
    state.forget("s")
    check(not state.fresh("s", "k"), "forgotten")

# Through a link inside recomp/work, nothing is deleted
with tempfile.TemporaryDirectory() as t:
    root = Path(t).resolve()
    real_root, mod.ROOT = mod.ROOT, root
    outside = root / "outside"
    outside.mkdir()
    (outside / "keep.txt").write_text("x")
    (root / "work" / "own" / "deep").mkdir(parents=True)
    import _winapi
    _winapi.CreateJunction(str(outside), str(root / "work" / "link"))
    refused(lambda: mod.wipe(root / "work" / "link"), "wipe() refuses a link")
    refused(lambda: mod.wipe(root / "work"), "wipe() refuses recomp/work itself")
    mod.wipe(root / "work" / "own")
    check((outside / "keep.txt").is_file() and not (root / "work" / "own").exists(), "only its own folder went")

    # One build at a time
    real_work, mod.WORK = mod.WORK, root / "work" / "w"
    with mod.only_one():
        try:
            with mod.only_one():
                check(False, "a second build started")
        except mod.BuildError as e:
            check(e.code == "BUSY", "a second build is refused as BUSY")
    with mod.only_one():
        pass

    # The package: what was there stays whole until everything is copied; foreign files stay; stale ones go
    pack, data = root / "pack", root / "work" / "data"
    b = mod.Build(argparse.Namespace(jobs=1, builder=root / "builder", template=root / "template", out=root / "dist",
                                     hundred=1, unlock_all=1, keys=None, source=[], smm1=None, wiiu_keys=None,
                                     costumes=0, lanky=0, title_letters=0))
    real_data, mod.DATA = mod.DATA, data
    real_repo, mod.REPO = mod.REPO, root / "repo"

    def put(path, text="x"):
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text)
    for f in ("assets/a", "deps/framegen/PS5_MihawkGen/framegen/models/network.fgw", "notices/LEGAL.txt", "notices/licenses/l"):
        put(b.pack / f)
    b.notices = lambda: b.pack / "notices"
    b.run = lambda *a, **k: ""
    put(b.vulkan / "runtime/libc.prx")
    put(b.template / "ps5/src/samples.cpp", "\n\tSAMPLE(one, 1)")
    put(b.template / "ps5/sce_sys/param.json", "{}")
    for f in ("exefs/main", "romfs/r1", "romfs/r2"):
        put(data / "extracted" / f)
    put(data / "sysroot/fonts/f"), put(data / "sysroot/sysdata/s")
    put(root / "runtime/nvn/vulkan/crt/NOTICE")
    for f in ("LICENSE", "docs/Splashscreen/logo.png", "docs/Splashscreen/splash.wav.wav"):
        put(root / "repo" / f)
    eboot = root / "eboot"
    put(eboot, "first")
    app = b.package(eboot)
    names = {p.relative_to(app).as_posix() for p in app.rglob("*") if p.is_file()}
    check((app / "eboot.bin").read_text() == "first" and "extracted/romfs/r2" in names, "a package")
    check(not [n for n in names if n.endswith(mod.PART) or n == mod.UNFINISHED or n.startswith("config-inicial")], "nothing of its making left")
    put(app / "mine.txt", "player's")
    put(eboot, "second one")
    (data / "extracted/romfs/r2").unlink()
    copy, copied = mod.shutil.copy2, []

    def cut(source, target):
        copied.append(target)
        raise OSError(28, "full")
    mod.shutil.copy2 = cut
    try:
        b.package(eboot)
        check(False, "a full disk went unnoticed")
    except OSError:
        pass
    check((app / "eboot.bin").read_text() == "first" and (app / "extracted/romfs/r2").is_file(), "a copy cut short: the last package is whole")
    mod.shutil.copy2 = copy
    b.args.hundred = 0
    b.package(eboot)
    check((app / "eboot.bin").read_text() == "second one" and (app / "mine.txt").is_file() and not (app / "extracted/romfs/r2").exists(),
          "the next one: new files in, stale ones out, the player's own kept")
    check((app / "config-inicial/smm2mods.ini").read_text() == "ruleset=smm2\nonline_setup=later\n", "its first settings")
    b.args.hundred = 1
    b.package(eboot)
    check(not (app / "config-inicial/smm2mods.ini").exists(), "back to the game's own: no settings file")

    # The SMM1 mods: with their source, in the package; without it, out of it again
    put(mod.WORK / "smm1/mods-generated/costumes.txt")
    b.args.smm1, b.args.lanky = root / "disc.wux", 1
    b.package(eboot)
    check((app / "mods-generated/costumes.txt").is_file(), "the SMM1 mods' files")
    check((app / "config-inicial/smm2mods.ini").read_text() == "lanky=1\nonline_setup=later\n", "an SMM1 mod on from the start")
    refused(b.find_smm1, "a disc that is not there")
    put(root / "disc.wux")
    refused(b.find_smm1, "a disc without its keys")
    b.args.wiiu_keys = root / "disc.wux"
    b.find_smm1()
    b.args.smm1 = None
    refused(b.find_smm1, "an SMM1 mod without the SMM1")
    b.args.lanky = 0
    b.find_smm1()
    b.package(eboot)
    check(not (app / "mods-generated/costumes.txt").exists(), "no SMM1: its files go")

    # An extracted SMM1: found as the generator finds it (3 levels down), by its title id
    def title(folder, number):
        put(folder / "meta/meta.xml", f'<menu><title_id type="hexBinary">{number}</title_id>'), (folder / "content").mkdir()
    title(root / "wiiu/a/b/base", "000500001018dc00"), title(root / "wiiu/update", "0005000E1018DC00")
    title(root / "wiiu/other", "0005000010101D00"), title(root / "wiiu/a/b/c/deep", "000500001018DC00")
    check(mod.smm1_titles(root / "wiiu") == [root / "wiiu/a/b/base", root / "wiiu/update"], "extracted titles")
    check(mod.smm1_titles(root / "wiiu/update") == [root / "wiiu/update"], "the title's own folder")

    # The player's files, the work and the package keep apart
    def places(source, out):
        b.args.out, b.sources, b.keys, b.firmware = out, [source], None, None
        b.apart()
    put(root / "Rom/a.nsp"), (root / "other").mkdir()
    places(root / "Rom/a.nsp", root / "dist")
    places(root / "Rom", root / "dist")
    refused(lambda: places(app / "extracted", root / "dist"), "a source inside the package")
    refused(lambda: places(root / "Rom", root / "Rom"), "the package inside a source")
    refused(lambda: places(data / "extracted/exefs", root / "other"), "a source inside the work")
    refused(lambda: places(root / "Rom", data / "extracted"), "the package inside the work")
    mod.ROOT, mod.WORK, mod.DATA, mod.REPO = real_root, real_work, real_data, real_repo

check(mod.first_options(True, True) == "", "the game's defaults: no settings")
check(mod.first_options(True, False) == "unlock_all=0\nonline_setup=later\n", "one changed")
check(mod.first_options(True, True, True, False, True) == "costumes=1\nsmm1_title_letters=1\nonline_setup=later\n", "the SMM1 mods")

# What is taken out of a disc: what the generators read
for name in ("meta/meta.xml", "content/Pack/Static.pack", "content/Layout/A.szs", "content/Model/M1_Player_Chara_X.szs", "content/Model/MW_DV_sky.szs",
             "content/Sound/CharaMario/CharaMario_X.bars", "content/Font/BmpFont_US.szs", "content/Message/CommonMsg_USen.szs"):
    check(mod.SMM1_FILES.fullmatch(name), f"needed: {name}")
for name in ("code/Block.rpx", "content/Sound/Resource/Stream/Other.bfstm", "content/Course/x", "meta/meta.xml/x"):
    check(not mod.SMM1_FILES.fullmatch(name), f"not needed: {name}")
sources = (mod.ROOT / "games/smm2/mods/smm1/smm1_data.c").read_text(encoding="utf-8")
listed = re.search(r"streams\[\] = \{(.*?)NULL", sources, re.S)[1]
check(sorted(re.findall(r'"(\w+)"', listed)) == sorted(mod.SMM1_STREAMS), "the music smm1_data.c reads")
check(re.fullmatch("[0-9a-f]{16}", mod.smm1_tool_id()), "the generator's sources are found")

# The events: one a line, whatever the text holds
import contextlib
import io
heard = io.StringIO()
with contextlib.redirect_stdout(heard):
    mod.say("quiet")
    mod.emit("progress", 1)
    mod.events = True
    mod.step("Um passo", "check")
    mod.say("\nduas\nlinhas\tjuntas")
    mod.emit("error", "BUILD", "a\nb", "c")
    mod.events = False
check(heard.getvalue() == "quiet\n@step check\tUm passo\n@log duas\n@log linhas juntas\n@error BUILD\ta b\tc\n", "events")

# The memory budget: never over its size, a job larger than all of it runs alone, nothing stays taken after an error
budget, used, peak, lock = mod.Budget(1e9), [0.0], [0.0], threading.Lock()


def job(wanted):
    with budget.share(wanted):
        with lock:
            used[0] += min(wanted, 1e9)
            peak[0] = max(peak[0], used[0])
        time.sleep(0.002)
        with lock:
            used[0] -= min(wanted, 1e9)
        if wanted == 0.3e9:
            raise ValueError


with concurrent.futures.ThreadPoolExecutor(12) as pool:
    results = [pool.submit(job, w) for w in [0.25e9, 5e9, 0.3e9, 0.6e9] * 15]
    concurrent.futures.wait(results, timeout=30)
check(all(f.done() for f in results), "every job ran")
check(0.9e9 < peak[0] <= 1e9 and budget.left == budget.size, f"peak {peak[0]:.2e}, left {budget.left:.2e}")

# Short of memory: one at a time, never none
budget, used, peak = mod.Budget(1e9, lambda: True), [0.0], [0.0]
with concurrent.futures.ThreadPoolExecutor(4) as pool:
    list(pool.map(job, [0.2e9] * 4))
check(peak[0] == 0.2e9 and budget.left == budget.size, "one at a time while memory is short")

# The rewritten switches go where the generated ones went, for any value; the others are left as they were


def targets(code, value):
    """Where the switch in code sends value (x9 or c->pc), None: default."""
    base = re.search(r"\) - (0x[0-9a-f]+)ull, 2\)\)", code)
    if base:
        value = (value - int(base[1], 16)) % 2**64
        value = value >> 2 | (value & 3) << 62
    return {int(c, 16): t for c, t in re.findall(r"case (0x[0-9a-f]+)ull: goto (\w+);", code)}.get(value)


def switch(addresses, on="c->pc"):
    return f"    switch ({on}) {{ {' '.join(f'case {a:#x}ull: goto L_{a:x};' for a in addresses)} default: break; }}"


every, some = switch(range(0x1000000400, 0x1000000800, 4)), switch([0x1001935c9c, 0x1001935b80, 0x1001935bec, 0x1001935b80 + 0x4000], "c->x[9]")
for code in (every, some):
    new = mod.compact_switches(code)
    check("__builtin_rotateright64" in new and new != code, "rewritten")
    values = {*range(0x10000003f0, 0x1000000810), *range(0x1001935b70, 0x1001935ca0), 0x1001939b80, 0, 3, 2**64 - 4, 2**64 - 1, 2**63}
    check(all(targets(new, v) == targets(code, v) for v in values), "same destination for every value")
    check(mod.compact_switches(new) == new, "rewritten once only")
odd = switch([0x1000000400, 0x1000000404, 0x1000000406, 0x1000000408])
check(mod.compact_switches(odd + every) == odd + mod.compact_switches(every), "addresses that are not of instructions: left alone")

# A file another program has open for a while (an antivirus): moving and deleting its folder wait for it
spec = importlib.util.spec_from_file_location("setup_py", mod.ROOT / "games/smm2/setup.py")
setup = importlib.util.module_from_spec(spec)
spec.loader.exec_module(setup)
(mod.ROOT / "work").mkdir(exist_ok=True)
with tempfile.TemporaryDirectory(dir=mod.ROOT / "work") as tmp:
    a, b = Path(tmp, "a"), Path(tmp, "b")

    def held(folder, seconds):
        (folder / "x").mkdir(parents=True)
        f = (folder / "x/file").open("w")
        threading.Timer(seconds, f.close).start()

    held(a, 1)
    try:
        os.replace(a, b)
        check(False, "Windows refuses to move a folder in use")
    except PermissionError:
        pass
    setup.move(a, b)
    check((b / "x/file").is_file() and not a.exists(), "moved once it was free")
    held(a, 1)
    mod.wipe(a)
    check(not a.exists(), "deleted once it was free")
    held(a, 2)
    try:
        setup.move(a, Path(tmp, "c"), 0.5)
        check(False, "a folder still in use is an error in the end")
    except PermissionError:
        pass
    time.sleep(2)

print(f"{fails} FAILED" if fails else "all passed")
raise SystemExit(bool(fails))
