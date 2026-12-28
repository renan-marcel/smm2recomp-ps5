#!/usr/bin/env python3
"""Build the SMM2 PS5 title on Windows, without Docker or WSL2: NSPs in, dist/SMMP20001 out.

    Build-PS5.cmd                 (from the checkout: Rom/, Keys/prod.keys and Firmeware/ are found there)
    Build-PS5.cmd --check         only verify the tools, the dependency pack and the inputs
    ps5/windows/app               the window over this script (--events: what it reads)

The tools are in the checkout's builder/ folder (not in git): Python with capstone, unicorn and lz4; clang, lld,
llvm-nm and ps5-native-tool; and builder/ps5, the dependency pack that ps5/windows/make_pack.sh takes from a Linux
build (RADV, SDL3, shaderc, the SDK, hactool, make). The rules stay where they were: the Makefile compiles the
runtime, build_game.py names the game code's flags, the template's CMakeLists.txt lists the objects of the title.

Every step is skipped when its inputs have not changed. Works in recomp/work; nothing of the game leaves it but dist/.

--events prints one event a line, as games/smm2/setup.py does, and starts when a line comes in on stdin:
    @step <key>\t<text>                      a step starts (STEPS; smm1 only with --smm1; compile is announced once per part)
    @progress <0..1>[\t<done>\t<total>]      how far that step is
    @left <minutes>                          the time left of the step, when it can be told
    @found <text>    @log <text>             what the inputs hold; the text the terminal would show
    @error <code>\t<what>\t<what to do>      then exit code 1
    @done <folder>                           the package is complete; then exit code 0
"""
from __future__ import annotations

import argparse
import concurrent.futures
import contextlib
import ctypes
import hashlib
import importlib.util
import json
import msvcrt
import os
import re
import shutil
import struct
import subprocess
import sys
import threading
import time
import traceback
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import wux

ROOT = Path(__file__).resolve().parents[2]  # recomp/
REPO = ROOT.parent
WORK = ROOT / "work" / "ps5" / "windows"
DATA = ROOT / "work" / "private" / "smm2"
GEN = ROOT / "work" / "generated" / "smm2-ps5"
RUNTIME = ROOT / "work" / "ps5" / "runtime"  # (the Makefile's B)
TITLE_ID = "SMMP20001"
ORIGIN = "0x1000000000"
# The image must end below this, or the console refuses the title (CE-105773-3; ps5/build_game.py)
IMAGE_LIMIT = 0xEC00000
LOW_PRIORITY = 0x4000  # BELOW_NORMAL_PRIORITY_CLASS: the PC stays usable during the long step
# What clang 23 takes to compile a module (measured): 0.1 to 0.25 GB, and 3.5 GB for the table of 6.4 MB
JOB_MEMORY, MEMORY_PER_BYTE = 0.25e9, 550
MEMORY_LEFT = 3e9  # (for the player's other programs)

# What a build from nothing leaves in each folder, and the package (measured, rounded up); setup.py asks for its own
WORK_SIZE = {DATA / "extracted": 5.5e9, GEN: 0.7e9, WORK / "game": 0.9e9, RUNTIME: 0.3e9}
SMM1_SIZE = 0.5e9  # (what is taken out of the disc, then the mods' files)
PACKAGE_SIZE, SPARE = 3.6e9, 0.5e9

TEMPLATE_SOURCES = ["third_party/volk/volk.c", "src/main.cpp", "src/platform.c", "src/smm2_game_probe.c",
                    "src/smm2_game_hook_stubs.c", "src/smm2_vk_host_stubs.c", "src/smm2_shared_mutex.cpp"]


STEPS = ("check", "extract", "firmware", "smm1", "generate", "compile", "link", "package")
# A package being put in place: the new files wait beside the old ones under this ending, then take their names
PART = ".smm2-parcial"
UNFINISHED = "PREPARO-INCOMPLETO.txt"

events = False  # (--events)


# What the mods' generators read of the Super Mario Maker (tools/smm1_subset.sh has the same list for other devices)
SMM1_STREAMS = """BGM_100MarioMap BGM_100MarioMapExpert BGM_100MarioMapSuperExpert BGM_100mario_staffroll_easy
BGM_100mario_staffroll_normal BGM_NetworkMainScene BGM_CourseListScene M1_BGM_Ending M3_BGM_EndingDemo1 M3_BGM_EndingDemo2
MW_BGM_Ending2 WU_STRM_BGM_LAST_BOSS2_HARP WU_STRM_BGM_LAST_BOSS_HARP_Dummy M1_GameOver""".split()
SMM1_FILES = re.compile(r"meta/meta\.xml|content/(?:Layout/[^/]+\.szs|Pack/(?:Layout|Nwk|NormalPlay|Lcl|StaticSkin|Sound|Static)\.pack"
                        r"|Font/BmpFont_(?:US|EU|JP)\.szs|Message/(?:Layout|Common)Msg_(?:US|EU)en\.szs"
                        r"|Model/(?:[^/]*_DV_[^/]*|M1_Player_Chara_[^/]+)\.szs|Sound/CharaMario/CharaMario_[^/]+\.bars"
                        r"|Sound/Resource/Stream/(?:" + "|".join(SMM1_STREAMS) + r")\.bfstm)")
SMM1_MADE = ("romfs-costumes.id", "romfs-lanky.id", "romfs-costumes-lanky.id", "costumes.txt", "smm1-ui-v6/done")


class BuildError(Exception):
    def __init__(self, text: str, code: str = "BUILD", hint: str = ""):
        super().__init__(text)
        self.code, self.hint = code, hint


def posix(path) -> str:
    return str(path).replace("\\", "/")


def emit(kind: str, *fields) -> None:
    if events:
        print(f"@{kind} " + "\t".join(re.sub(r"\s+", " ", str(f)).strip() for f in fields), flush=True)


def say(text: str) -> None:
    if not events:
        print(text, flush=True)
        return
    for line in text.splitlines():
        if line.strip():
            emit("log", line)


def step(text: str, key: str) -> None:
    if events:
        emit("step", key, text)
    else:
        say(f"\n[{time.strftime('%H:%M:%S')}] {text}")


def digest(path: Path) -> str:
    with path.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


def fingerprint(*parts) -> str:
    """One hash of texts and of the contents of files (Path)."""
    h = hashlib.sha256()
    for part in parts:
        if isinstance(part, Path):
            h.update(f"{part.name}\0{digest(part)}\0".encode())
        else:
            h.update(f"{part}\0".encode())
    return h.hexdigest()


def stat_key(path: Path) -> str:
    s = path.stat()
    return f"{path.resolve()}|{s.st_size}|{s.st_mtime_ns}"


class State:
    """What each step was last built from; written only after the step succeeded."""

    def __init__(self, folder: Path):
        self.folder = folder

    def fresh(self, name: str, key: str) -> bool:
        f = self.folder / f"{name}.key"
        return f.is_file() and f.read_text(encoding="ascii") == key

    def done(self, name: str, key: str) -> None:
        self.folder.mkdir(parents=True, exist_ok=True)
        (self.folder / f"{name}.key").write_text(key, encoding="ascii")

    def forget(self, name: str) -> None:
        (self.folder / f"{name}.key").unlink(missing_ok=True)


def insist(action, patience: float = 30.0):
    """Windows refuses to move or delete what another program (an antivirus, the search index) has open; it passes."""
    end = time.monotonic() + patience
    while True:
        try:
            return action()
        except PermissionError:
            if time.monotonic() > end:
                raise
            time.sleep(0.25)


def wipe(folder: Path) -> None:
    """Delete a folder of this build's own output; never through a link, whatever it points to."""
    work = ROOT / "work"
    if not folder.resolve().is_relative_to(work.resolve()) or folder.resolve() == work.resolve():
        raise BuildError(f"recusado: {folder} não fica em {work}")
    inside = Path(os.path.normpath(folder))
    for part in (inside, *inside.parents):
        if part == work:
            break
        if part.is_symlink() or part.is_junction():
            raise BuildError(f"recusado: {part} é um atalho para outra pasta")
    insist(lambda: folder.exists() and shutil.rmtree(folder))


def made_folders() -> list[Path]:
    """What --clean starts over: made from the player's files, by this build."""
    return [DATA / "extracted", DATA / "sysroot", GEN, RUNTIME, *(WORK / n for n in ("game", "title", "link", "notices", "smm1"))]


def overlap(a: Path, b: Path) -> bool:
    a, b = a.resolve(), b.resolve()
    return a.is_relative_to(b) or b.is_relative_to(a)


@contextlib.contextmanager
def only_one():
    """One build at a time in this checkout (the window's or a terminal's): the system frees the lock if we die."""
    WORK.mkdir(parents=True, exist_ok=True)
    with (WORK / "lock").open("a+b") as f:
        f.seek(0)
        try:
            msvcrt.locking(f.fileno(), msvcrt.LK_NBLCK, 1)
        except OSError:
            raise BuildError("outro preparo já está em andamento neste projeto", "BUSY", "Espere ele terminar ou cancele-o.") from None
        try:
            yield
        finally:
            f.seek(0)
            msvcrt.locking(f.fileno(), msvcrt.LK_UNLCK, 1)


def first_options(hundred: bool, unlock_all: bool, costumes: bool = False, lanky: bool = False, letters: bool = False) -> str:
    """smm2mods.ini for a console that has none (runtime/platform/ps5/user_data.h copies it): only what isn't the
    game's default, "" when all of it is. online_setup=later: still a new player, whom the game asks about the online
    service (games/smm2/mods/online_rules.h; without it the file would mean a player from before that page)."""
    lines = [line for line, on in (("ruleset=smm2", not hundred), ("unlock_all=0", not unlock_all), ("costumes=1", costumes),
                                   ("lanky=1", lanky), ("smm1_title_letters=1", letters)) if on]
    return "\n".join([*lines, "online_setup=later", ""]) if lines else ""


def smm1_tool_id() -> str:
    """What gen_smm1_mods.exe --id says when it is of these sources (ps5/windows/make_smm1_tool.sh computes the same)."""
    makefile = (ROOT / "Makefile").read_text(encoding="utf-8")
    listed = re.search(r"^SMM1_SRC :=((?:.*\\\n)*.*)", makefile, re.M)[1].replace("\\\n", " ").split()
    h = hashlib.sha256()
    for name in ("tools/gen_smm1_mods.c", *listed):
        h.update(name.encode() + b"\n" + (ROOT / name).read_bytes().replace(b"\r", b""))
    return h.hexdigest()[:16]


def smm1_titles(folder: Path, depth: int = 3) -> list[Path]:
    """The decrypted Super Mario Maker titles in a folder, as games/smm2/mods/smm1/smm1_data.c looks for them."""
    meta = folder / "meta/meta.xml"
    if (folder / "content").is_dir() and meta.is_file():
        with meta.open("rb") as f:
            title = re.search(rb"<title_id[^>]*>([0-9A-Fa-f]{16})", f.read(1 << 16))
        if title and title[1][8:].upper() in (b"1018DC00", b"1018DD00", b"1014B700"):
            return [folder]
    if not depth:
        return []
    return [t for d in sorted(folder.iterdir()) if d.is_dir() and not d.name.startswith(".") for t in smm1_titles(d, depth - 1)]


def free_memory() -> int:
    class Memory(ctypes.Structure):
        _fields_ = [("length", ctypes.c_ulong), ("load", ctypes.c_ulong)] + \
                   [(n, ctypes.c_ulonglong) for n in ("total", "free", "tp", "fp", "tv", "fv", "xv")]
    m = Memory(length=ctypes.sizeof(Memory))
    ctypes.windll.kernel32.GlobalMemoryStatusEx(ctypes.byref(m))
    return m.free


class Budget:
    """Memory shared by the parallel compilations: each takes its share before it starts and gives it back.
    While the computer itself is short of memory (`short`: other programs take it too) only one runs."""

    def __init__(self, size: float, short=lambda: False):
        self.size = self.left = max(size, 2 * JOB_MEMORY)
        self.short = short
        self.changed = threading.Condition()

    @contextlib.contextmanager
    def share(self, wanted: float):
        wanted = min(wanted, self.size)  # (one larger than everything runs alone)
        with self.changed:
            while not (self.left >= wanted and (self.left >= self.size or not self.short())):
                self.changed.wait(1)
            self.left -= wanted
        try:
            yield
        finally:
            with self.changed:
                self.left += wanted
                self.changed.notify_all()


SWITCH = re.compile(r"switch \(([^{};]+)\) \{((?: case 0x[0-9a-f]+ull: goto \w+;)+) default: break; \}")
CASE = re.compile(r"case (0x[0-9a-f]+)ull:")


def compact_switches(code: str) -> str:
    """The generated code's switches over guest addresses, by instruction number instead of by byte.

    The addresses are multiples of 4. clang 19 finds that and makes jump tables with an entry for each; clang 23 makes
    one for every byte: 9 MB more in the title, past what the console takes (IMAGE_LIMIT). So the step is written out:
    a rotation keeps every value apart from the others, and one that is not a multiple of 4 still reaches the default.
    """
    def shorter(m: re.Match) -> str:
        cases = [int(c, 16) for c in CASE.findall(m[2])]
        base = min(cases)
        if len(cases) < 4 or any((c - base) % 4 for c in cases):
            return m[0]
        body = CASE.sub(lambda c: f"case {(int(c[1], 16) - base) // 4:#x}ull:", m[2])
        return f"switch (__builtin_rotateright64((uint64_t)({m[1]}) - {base:#x}ull, 2)) {{{body} default: break; }}"
    return SWITCH.sub(shorter, code)


def image_end(elf: Path) -> int:
    """The highest address of the PT_LOAD segments."""
    with elf.open("rb") as f:
        head = f.read(64)
        offset, = struct.unpack_from("<Q", head, 32)
        size, count = struct.unpack_from("<HH", head, 54)
        f.seek(offset)
        table = f.read(size * count)
    end = 0
    for i in range(count):
        kind, _, _, address, _, _, memory, _ = struct.unpack_from("<IIQQQQQQ", table, i * size)
        if kind == 1:
            end = max(end, address + memory)
    return end


class Build:
    def __init__(self, args):
        self.args = args
        self.jobs = args.jobs or max(2, (os.cpu_count() or 4) - 2)
        self.builder = args.builder.resolve()
        self.bin = self.builder / "tools" / "bin"
        self.pack = self.builder / "ps5"
        self.python = self.builder / "python" / "python.exe"
        self.template = args.template.resolve()
        self.sdk = self.pack / "sdk"
        self.vulkan = self.pack / "vulkan"
        self.state = State(WORK / "state")
        # PS5_Vulkan's tooling/prospero-clang18, as a command line
        self.cc = [posix(self.bin / "clang.exe"), "-target", "x86_64-sie-ps5", "-fvisibility-nodllstorageclass=default",
                   "-isysroot", posix(self.sdk), "-isystem", posix(self.sdk / "target/include/c++/v1"),
                   "-isystem", posix(self.sdk / "target/include"),
                   "-fno-stack-protector", "-fno-plt", "-femulated-tls", "-fdenormal-fp-math=ieee"]
        self.env = {k: v for k, v in os.environ.items()
                    if k.upper() not in ("PATH", "MAKEFLAGS", "MAKELEVEL", "PYTHONHOME", "PYTHONPATH")}
        system = os.environ.get("SystemRoot", r"C:\Windows")
        self.env["PATH"] = os.pathsep.join([str(self.pack / "bin"), str(self.bin), str(Path(system) / "System32"), system])
        self.env["PYTHONUTF8"] = "1"

    # ---------------------------------------------------------------- tools
    def run(self, command, log: str, show=None) -> str:
        """Run a command, its output to work/ps5/windows/logs/<log>.log; `show` picks the lines to print meanwhile."""
        path = WORK / "logs" / f"{log}.log"
        path.parent.mkdir(parents=True, exist_ok=True)
        lines, told = [], None
        with path.open("w", encoding="utf-8") as out:
            p = subprocess.Popen([str(c) for c in command], cwd=ROOT, env=self.env, stdin=subprocess.DEVNULL,
                                 stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, encoding="utf-8",
                                 errors="replace", creationflags=LOW_PRIORITY)
            for line in p.stdout:
                out.write(line)
                lines.append(line)
                if line.startswith("@error "):  # (setup.py, sysdata.py)
                    told = [*line[7:].rstrip().split("\t"), "", ""][:3]
                if show and (text := show(line.rstrip())):
                    say(f"    {text}")
            code = p.wait()
        if code and told:
            raise BuildError(f"{told[1]}. {told[2]}\nLog completo: {path}", *told[::2])
        if code:
            errors = [l for l in lines if re.search(r"error[:\s]|undefined|\*\*\*", l)] or lines[-15:]
            raise BuildError(f"{Path(str(command[0])).name} falhou (código {code}):\n{''.join(errors[:20])}\nLog completo: {path}")
        return "".join(lines)

    def compile(self, job) -> bool:
        """One object, unless it was made from the same source, flags and tools. Returns whether it compiled."""
        source, obj, flags, tools = job
        key_file = obj.with_name(obj.name + ".key")
        key = fingerprint(source, *flags, tools)
        if obj.is_file() and key_file.is_file() and key_file.read_text(encoding="ascii") == key:
            return False
        obj.parent.mkdir(parents=True, exist_ok=True)
        key_file.unlink(missing_ok=True)
        r = subprocess.run([*self.cc, *flags, "-c", posix(source), "-o", posix(obj)], cwd=ROOT, env=self.env,
                           capture_output=True, text=True, encoding="utf-8", errors="replace", creationflags=LOW_PRIORITY)
        if r.returncode:
            raise BuildError(f"erro ao compilar {source}:\n{(r.stderr or r.stdout)[:3000] or f'clang terminou com o código {r.returncode}'}")
        key_file.write_text(key, encoding="ascii")
        return True

    def make(self, *args, log: str) -> str:
        python = posix(os.path.relpath(self.python, ROOT))  # (the rules run ../$(PY) from tools/)
        cc = " ".join(self.cc)
        return self.run([self.pack / "bin/make.exe", f"SHELL={posix(self.pack / 'bin/sh.exe')}", f"-j{self.jobs}",
                         "TARGET=ps5-x86_64", "GAME=smm2", f"GUEST_ORIGIN={ORIGIN}", "DATA=work/private/smm2", f"PY={python}",
                         f"DEPS={posix(self.pack / 'sdl')}", f"CROSS_CC={cc}", f"CROSS_CXX={cc}", "EMBED_SERVER=0", *args], log)

    # ---------------------------------------------------------------- steps
    def check(self) -> None:
        step("Conferindo ferramentas e pacote do PS5", "check")
        for path in (self.builder, ROOT, self.template):
            if " " in str(path):
                raise BuildError(f"o make não aceita espaços no caminho: {path}\nUse uma pasta sem espaços, como C:\\Dev\\smm2recomp-ps5.")
        if ROOT.drive.lower() != self.python.drive.lower():
            raise BuildError("a pasta builder precisa ficar no mesmo disco do projeto")
        needed = [self.python, *(self.bin / n for n in ("clang.exe", "ld.lld.exe", "llvm-nm.exe", "ps5-native-tool.exe"))]
        if missing := [str(p) for p in needed if not p.is_file()]:
            raise BuildError("faltam ferramentas em builder:\n  " + "\n  ".join(missing))
        manifest = self.pack / "PACK.json"
        if not manifest.is_file():
            raise BuildError(f"falta o pacote de dependências do PS5 em {self.pack} (recomp/ps5/windows/make_pack.sh o gera)")
        pack = json.loads(manifest.read_text(encoding="utf-8"))
        bad = [f for f, size in pack["files"].items() if not (self.pack / f).is_file() or (self.pack / f).stat().st_size != size]
        key = fingerprint(manifest, *(stat_key(self.pack / f) for f in pack["sha256"] if f not in bad))
        if not bad and not self.state.fresh("pack", key):
            bad = [f for f, want in pack["sha256"].items() if digest(self.pack / f) != want]
        if bad:
            raise BuildError(f"pacote do PS5 incompleto ou alterado ({len(bad)} arquivos), por exemplo:\n  " + "\n  ".join(bad[:5]))
        self.state.done("pack", key)
        if not (self.template / "ps5/CMakeLists.txt").is_file():
            raise BuildError(f"template do título não encontrado em {self.template} (use --template ou SMM2_TEMPLATE)")
        # The pack must be of the versions the sources ask for
        remake = "gere o pacote de novo (recomp/ps5/windows/make_pack.sh)"
        for script in (self.template / "ps5/tools/setup-sdk.sh", ROOT / "ps5/builder/setup_sdk.sh"):
            if pack["sdk"] not in script.read_text(encoding="utf-8"):
                raise BuildError(f"{script} pede outra versão do PS5_PayloadSDK; o pacote tem {pack['sdk'][:7]}: {remake}")
        if json.loads((self.template / "ps5/assets.json").read_text(encoding="utf-8")) != \
                json.loads((self.pack / "assets.json").read_text(encoding="utf-8")):
            raise BuildError(f"os assets do template mudaram desde o pacote: {remake}")
        version = self.run([self.bin / "clang.exe", "--version"], "clang-version").splitlines()[0]
        # (what every object depends on besides its source: the compiler, the wrapper's flags and the pack)
        self.tools = fingerprint(version, *self.cc, manifest)
        say(f"    {version.split(' (')[0]}; SDK {pack['sdk'][:7]}, PS5_Vulkan {pack['vulkan'][:7]}, PS5_Mesa {pack['mesa'][:7]}; "
            f"{self.jobs} tarefas em paralelo")

    def find_inputs(self) -> bool:
        a = self.args

        if a.source:
            return self.find_sources()

        def nsp(title: str):
            found = sorted(p for p in a.rom.glob("*.nsp") if title in p.name.upper()) if a.rom.is_dir() else []
            return found[0] if found else None
        self.base, self.update = nsp("01009B90006DC000"), nsp("01009B90006DC800")
        self.sources = [self.base, self.update] if self.base and self.update else []
        self.find_system()
        inputs = (("NSP do jogo base (01009B90006DC000)", self.base, a.rom),
                  ("NSP da atualização 3.0.3 (01009B90006DC800)", self.update, a.rom),
                  ("prod.keys", self.keys, a.keys), ("firmware (arquivos .nca)", self.firmware, a.firmware))
        for name, value, where in inputs:
            say(f"    {name}: {'encontrado' if value else f'não encontrado em {where}'}")
        return all(value for _, value, _ in inputs)

    def find_smm1(self) -> None:
        a = self.args
        if not a.smm1:
            if a.costumes or a.lanky or a.title_letters:
                raise BuildError("os trajes, o Mario Esquisito e as letras do título precisam de --smm1", "SMM1_FOLDER")
            return
        if not a.smm1.exists():
            raise BuildError(f"não encontrado: {a.smm1}", "NOT_FOUND", "Escolha os arquivos de novo.")
        if a.smm1.is_file() and not (a.wiiu_keys and a.wiiu_keys.is_file()):
            raise BuildError("para abrir o .wux é preciso o keys.txt do Wii U (--wiiu-keys)", "WIIU_KEYS", "Escolha o keys.txt.")
        say(f"    Super Mario Maker de Wii U: {a.smm1}")

    def find_system(self) -> None:
        a = self.args
        self.keys = a.keys if a.keys.is_file() else None
        folders = {p.parent for p in a.firmware.rglob("*.nca")} if a.firmware.is_dir() else set()
        self.firmware = max(folders, key=lambda d: sum(1 for _ in d.glob("*.nca")), default=None)

    def find_sources(self) -> bool:
        """--source: the files and folders as chosen; setup.py tells what they are by their contents."""
        self.sources = self.args.source
        if missing := [p for p in self.sources if not p.exists()]:
            raise BuildError(f"não encontrado: {missing[0]}", "NOT_FOUND", "Escolha os arquivos de novo.")
        self.find_system()
        if not self.keys:
            raise BuildError(f"prod.keys não encontrado: {self.args.keys}", "NO_KEYS", "Escolha o prod.keys do seu console.")
        if not self.firmware:
            raise BuildError(f"nenhum arquivo .nca em {self.args.firmware}", "NO_FIRMWARE", "Escolha a pasta da firmware.")
        for p in self.sources:
            say(f"    {p}")
        return True

    def apart(self) -> None:
        """The player's files, the work folders and the package never inside one another."""
        app, a = self.args.out.resolve() / TITLE_ID, self.args
        inputs = [*self.sources, *(p for p in (self.keys, self.firmware, a.smm1, a.wiiu_keys) if p)]
        for p in inputs:
            if overlap(p, app) or any(overlap(p, m) for m in made_folders()):
                raise BuildError(f"{p} fica numa pasta que o preparo altera", "OVERLAP", "Mova esse arquivo para outra pasta.")
        if any(overlap(app, m) for m in made_folders()) or any(p.is_dir() and app.is_relative_to(p.resolve()) for p in inputs):
            raise BuildError(f"{a.out} não pode receber o pacote: fica entre os arquivos de origem ou de trabalho", "OVERLAP",
                             "Escolha outra pasta de destino.")
        if app.is_symlink() or app.is_junction():
            raise BuildError(f"{app} é um atalho para outra pasta", "OVERLAP", "Escolha outra pasta de destino.")

    def clean(self) -> None:
        """Start over: what this build made, never the package or the player's files."""
        for key in (WORK / "state").glob("*.key"):  # (first: cut short here, nothing counts as ready)
            key.unlink()
        for folder in made_folders():
            wipe(folder)
        say("    arquivos de trabalho apagados: tudo será refeito")

    def deps(self) -> None:
        """The Makefile reads its sources in recomp/.local: junctions to the pack (no administrator rights needed)."""
        import _winapi
        for link, target in ((".local/deps", "deps"), (".local/ps5-build-20261208/radv-release", "radv")):
            path, want = ROOT / link, self.pack / target
            if path.is_junction():
                if path.exists() and path.samefile(want):
                    continue
                path.rmdir()  # (removes the junction, not what it points to)
            elif path.exists():
                raise BuildError(f"{path} já existe e não é deste build: mova essa pasta e tente de novo")
            path.parent.mkdir(parents=True, exist_ok=True)
            _winapi.CreateJunction(str(want), str(path))

    def extract(self) -> None:
        hactool = self.pack / "bin/hactool.exe"

        def progress(line: str):
            if line.startswith("@progress "):
                emit("progress", line.split(" ", 1)[1])
            elif line.startswith("@found ") and events:
                emit("found", line.split(" ", 1)[1])
            elif line.startswith(("@step ", "@error ")):
                return line.split(" ", 1)[1].replace("\t", ": ")

        def stamps(source: Path):
            return [stat_key(p) for p in sorted(source.rglob("*")) if p.is_file()] if source.is_dir() else [stat_key(source)]

        step("Arquivos do jogo 3.0.3", "extract")
        out = DATA / "extracted"
        ready = all((out / p).exists() for p in ("exefs/main", "exefs/sdk", "romfs/Pack", "setup.json"))
        if self.sources:
            key = fingerprint(*(k for p in self.sources for k in stamps(p)), ROOT / "games/smm2/setup.py")
            if ready and self.state.fresh("extract", key):
                say("    já extraídos")
            else:
                self.need_keys()
                self.state.forget("extract")
                self.run([self.python, "games/smm2/setup.py", *(x for p in self.sources for x in ("--source", p)), "--keys", self.keys,
                          "--hactool", hactool, "--out", out], "extract", show=progress)
                self.state.done("extract", key)
        elif ready:
            say("    NSPs ausentes: usando os arquivos já extraídos")
        else:
            raise BuildError(f"coloque em {self.args.rom} os NSPs do jogo base e da atualização 3.0.3")

        step("Fontes e dados de sistema da firmware", "firmware")
        sysroot = DATA / "sysroot"
        ready = (sysroot / "sysdata/0100000000000802").is_dir() and any((sysroot / "fonts").glob("*.bfttf"))
        if self.firmware:
            key = fingerprint(*sorted(stat_key(p) for p in self.firmware.glob("*.nca")), ROOT / "games/smm2/sysdata.py")
            if ready and self.state.fresh("sysdata", key):
                say("    já extraídos")
            else:
                self.need_keys()
                self.state.forget("sysdata")
                self.run([self.python, "games/smm2/sysdata.py", "--firmware", self.firmware, "--keys", self.keys,
                          "--data", sysroot, "--hactool", hactool], "sysdata", show=progress)
                self.state.done("sysdata", key)
        elif ready:
            say("    firmware ausente: usando os dados já extraídos")
        else:
            raise BuildError(f"coloque em {self.args.firmware} a firmware (arquivos .nca): sem as fontes dela o jogo não passa do início")

    def smm1(self) -> None:
        """The SMM1 (Wii U) mods' files, from the player's own disc image or extracted folder (tools/gen_smm1_mods.c)."""
        source, tool, out = self.args.smm1, self.pack / "bin/gen_smm1_mods.exe", WORK / "smm1"
        if not source:
            return
        step("Arquivos do SMM1 de Wii U", "smm1")
        want = smm1_tool_id()
        if not tool.is_file() or self.run([tool, "--id"], "smm1-id").strip() != want:
            raise BuildError("o gerador dos mods do SMM1 não é o destes fontes: refaça-o (recomp/ps5/windows/make_smm1_tool.sh, no Git Bash)")
        disc = source.is_file()
        titles = [] if disc else smm1_titles(source)
        if not disc and not titles:
            raise BuildError(f"nenhum Super Mario Maker de Wii U extraído em {source}", "SMM1_FOLDER", "Escolha a pasta que tem meta e content.")
        if not disc and ";" in str(source):  # (the generator's separator)
            raise BuildError(f"o caminho não pode ter ponto e vírgula: {source}", "SMM1_FOLDER", "Mude o nome da pasta.")
        stamps = [stat_key(source), stat_key(self.args.wiiu_keys)] if disc else \
            [stat_key(p) for t in titles for p in sorted(t.rglob("*")) if p.is_file() and SMM1_FILES.fullmatch(p.relative_to(t).as_posix())]
        pack = DATA / "extracted/romfs/Pack"
        key = fingerprint(want, SMM1_FILES.pattern, Path(wux.__file__), *stamps, *(stat_key(p) for p in sorted(pack.glob("M1_*"))))
        made = out / "mods-generated"
        if self.state.fresh("smm1", key) and all((made / f).is_file() for f in SMM1_MADE):
            say("    já preparados")
            return
        self.state.forget("smm1")
        wipe(out)
        out.mkdir(parents=True)
        told = 0.0

        def progress(part: float) -> None:
            nonlocal told
            if time.time() - told > 0.2:
                told = time.time()
                emit("progress", f"{part * 0.6:.4f}")
        try:
            if disc:
                opened = wux.Disc(source, self.args.wiiu_keys)
                try:
                    count = wux.extract(opened, lambda p: bool(SMM1_FILES.fullmatch(p)), out / "disco", progress)
                finally:
                    opened.close()
                say(f"    disco aberto com as suas chaves: {count} arquivos conferidos")
                source = out / "disco"
        except wux.WuxError as error:
            raise BuildError(str(error), error.code, error.hint) from None
        text = self.run([tool, "--dump", source, "--romfs", DATA / "extracted/romfs", "--out", out], "smm1")
        if disc:
            wipe(out / "disco")
        if missing := [f for f in SMM1_MADE if not (made / f).is_file()]:
            raise BuildError(f"os mods do SMM1 saíram incompletos: falta {missing[0]}", "SMM1_INCOMPLETE")
        self.state.done("smm1", key)
        count = re.search(r"^costumes: (\d+)", text, re.M)
        say(f"    {count[1] if count else '?'} trajes, Mario Esquisito e letras do título prontos")

    def need_keys(self) -> None:
        if not self.keys:
            raise BuildError(f"prod.keys não encontrado: {self.args.keys}", "NO_KEYS")

    def generate(self) -> None:
        step("Convertendo o código do jogo para C", "generate")
        listed = self.make("--no-print-directory", "--eval=ps5-win-list: ; @echo $(GAMELIB_SRCS)", "ps5-win-list", log="gen-inputs")
        sources = [ROOT / f for f in listed.splitlines()[-1].split()]
        if len(sources) < 8 or not all(f.is_file() for f in sources):
            raise BuildError(f"lista de fontes do gerador inesperada: {listed[-300:]}")
        exefs = DATA / "extracted/exefs"
        key = fingerprint(ORIGIN, "switches 1", *sources, exefs / "main", exefs / "sdk")
        if self.state.fresh("generate", key) and len(list(GEN.glob(".gen-*"))) == 1:
            say("    já convertido")
        else:
            self.state.forget("generate")
            wipe(GEN)
            GEN.mkdir(parents=True)
            self.make("gen", log="gen")
            for source in [*(GEN / "main").glob("*.c"), *(GEN / "sdk").glob("*.c")]:
                code = source.read_text(encoding="utf-8")
                if (compact := compact_switches(code)) != code:
                    source.write_text(compact, encoding="utf-8", newline="\n")
            self.state.done("generate", key)
        stamps = list(GEN.glob(".gen-*"))
        if len(stamps) != 1:
            raise BuildError(f"o gerador não deixou o seu carimbo em {GEN}")
        self.gamelib_id = stamps[0].name.removeprefix(".gen-")

    def compile_game(self) -> list[Path]:
        sources = sorted((GEN / "main").glob("*.c")) + sorted((GEN / "sdk").glob("*.c"))
        if not sources:
            raise BuildError(f"nenhum código gerado em {GEN}")
        step(f"Compilando o jogo ({len(sources)} módulos; na primeira vez, é a etapa demorada)", "compile")
        spec = importlib.util.spec_from_file_location("build_game", ROOT / "ps5/build_game.py")
        build_game = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(build_game)
        flags = [*build_game.FLAGS, "-I" + posix(GEN)]
        # (the headers the generated code includes: the runtime's few, and the generator's own)
        headers = [ROOT / "runtime" / n for n in ("cpu.h", "simd.h", "simd_fp.h", "gamelib.h")]
        tools = fingerprint(self.tools, *headers, *sorted(GEN.rglob("*.h")))
        out = WORK / "game"
        jobs = [(s, out / s.parent.name / (s.stem + ".o"), [*flags, "-I" + posix(s.parent)], tools) for s in sources]
        jobs.append((ROOT / "tools/gamelib_entry.c", out / "gamelib_entry.o",
                     [*flags, f'-DGAMELIB_ID="{self.gamelib_id}"', '-DGAME_ID="smm2"'], tools))
        sizes = {j[0]: j[0].stat().st_size for j in jobs}
        compiled, started, shown, told = 0, time.time(), time.time(), 0.0
        budget = Budget(free_memory() - MEMORY_LEFT, lambda: free_memory() < MEMORY_LEFT)

        def work(job) -> bool:
            with budget.share(max(JOB_MEMORY, MEMORY_PER_BYTE * sizes[job[0]])):
                return self.compile(job)
        pool = concurrent.futures.ThreadPoolExecutor(self.jobs)
        try:
            # (largest first: no long one left alone at the end)
            futures = [pool.submit(work, j) for j in sorted(jobs, key=lambda j: -sizes[j[0]])]
            for n, future in enumerate(concurrent.futures.as_completed(futures), 1):
                compiled += future.result()
                if events and (time.time() - told > 0.3 or n == len(jobs)):
                    told = time.time()
                    emit("progress", f"{n / len(jobs):.4f}", n, len(jobs))
                if time.time() - shown > 20 and compiled:
                    shown = time.time()
                    left = (shown - started) * (len(jobs) - n) / compiled  # (those already made took no time)
                    emit("left", max(1, round(left / 60)))
                    say(f"    {n}/{len(jobs)} módulos ({100 * n // len(jobs)}%), faltam uns {max(1, round(left / 60))} min")
        finally:
            pool.shutdown(wait=True, cancel_futures=True)
        say(f"    {compiled} compilados, {len(jobs) - compiled} sem mudança, {time.time() - started:.0f} s")
        return [j[1] for j in jobs]

    def compile_runtime(self) -> list[Path]:
        step("Compilando o runtime", "compile")
        cmake = (self.template / "ps5/CMakeLists.txt").read_text(encoding="utf-8")
        listed = re.findall(r'^\s*"\$\{SMM2_RUNTIME_OBJECT_DIR\}/([\w./-]+\.o)"', cmake, re.M)
        if len(listed) < 100:
            raise BuildError("a lista de objetos do runtime não foi reconhecida em ps5/CMakeLists.txt do template")
        # (make compares dates only: other tools, flags or game code id start over)
        key = fingerprint(self.tools, self.gamelib_id, ROOT / "Makefile", ROOT / "games/smm2/game.mk")
        if not self.state.fresh("runtime", key):
            wipe(RUNTIME)
        self.state.done("runtime", key)
        started = time.time()
        self.make("ps5-runtime-objects", log="runtime")
        objects = [RUNTIME / f for f in listed] + sorted((RUNTIME / "mbedtls").glob("*.o"))
        if missing := [str(o) for o in objects if not o.is_file()]:
            raise BuildError("objetos do runtime que o título pede e o Makefile não fez:\n  " + "\n  ".join(missing[:5]))
        made = sum(1 for o in RUNTIME.rglob("*.o") if o.stat().st_mtime >= started - 1)
        say(f"    {made} compilados, {len(objects)} entram no título, {time.time() - started:.0f} s")
        return objects

    def compile_title(self) -> list[Path]:
        """The template's own sources (its CMakeLists.txt: definitions, include folders and options), the CRT and stubs."""
        t = self.template
        cmake = (t / "ps5/CMakeLists.txt").read_text(encoding="utf-8")
        for source in TEMPLATE_SOURCES:
            if source not in cmake:
                raise BuildError(f"o CMakeLists.txt do template não usa mais {source}: atualize TEMPLATE_SOURCES em build.py")
        name = json.loads((t / "ps5/sce_sys/param.json").read_text(encoding="utf-8"))["localizedParameters"]["en-US"]["titleName"]
        flags = ["-DGUEST_ORIGIN=" + ORIGIN + "ull", "-DNDEBUG", f'-DPS5_TITLE_NAME="{name}"', "-DSMM2_GAME_LINKED=1",
                 "-DSMM2_RUNTIME_LINKED=1", '-DVK_EXAMPLE_ASSETS_DIR="/app0/assets/"', "-DVK_EXAMPLE_PS5",
                 '-DVK_EXAMPLE_SHADERS_DIR="/app0/shaders/"', "-DVK_NO_PROTOTYPES", "-D_DIRECT2DISPLAY"]
        flags += ["-I" + posix(t / d) for d in ("external", "external/glm", "external/imgui", "external/tinygltf",
                                                "external/ktx/include", "external/ktx/other_include", "base",
                                                "ps5/third_party/volk", "ps5/src")]
        flags += ["-I" + posix(ROOT / "runtime"), "-fPIC", "-O2", "-g1", "-ffunction-sections", "-fdata-sections",
                  "-fno-omit-frame-pointer", "-include", posix(t / "ps5/third_party/volk/volk.h")]
        headers = sorted((t / "ps5/src").glob("*.h*")) + sorted((ROOT / "runtime").rglob("*.h"))
        tools = fingerprint(self.tools, *headers)
        jobs = []
        for source in TEMPLATE_SOURCES:
            own = ["-std=gnu++20" if source.endswith(".cpp") else "-std=gnu11"] + (["-w"] if "third_party" in source else [])
            jobs.append((t / "ps5" / source, WORK / "title" / (Path(source).name + ".o"), own + flags, tools))
        native, stubs = self.vulkan / "tooling/native", self.vulkan / "vendor/ps5/sdk/stubs"
        jobs += [(native / "app_crt.cpp", WORK / "title/app_crt.o", ["-std=c++20", "-O2", "-fno-exceptions", "-fno-rtti"], self.tools),
                 (stubs / "agc_canary_link_stub.c", WORK / "title/libSceAgc_stub.o", ["-std=c11", "-O2", "-fPIC"], self.tools),
                 (stubs / "agc_driver_canary_link_stub.c", WORK / "title/libSceAgcDriver_stub.o", ["-std=c11", "-O2", "-fPIC"], self.tools)]
        with concurrent.futures.ThreadPoolExecutor(self.jobs) as pool:
            list(pool.map(self.compile, jobs))
        return [j[1] for j in jobs]

    def nm(self, *args) -> list[str]:
        r = subprocess.run([str(self.bin / "llvm-nm.exe"), *map(str, args)], capture_output=True, text=True, encoding="utf-8", errors="replace")
        if r.returncode:
            raise BuildError(f"llvm-nm falhou: {r.stderr[:500]}")
        return [line for line in r.stdout.splitlines() if line.strip()]

    def link(self, title: list[Path], game: list[Path], runtime: list[Path]) -> Path:
        """The template's link-title.sh with PS5_Vulkan's recipe (tools/radv-link.sh, evaluated into link-flags.txt)."""
        step("Gerando e assinando o eboot.bin", "link")
        out, lib = WORK / "link", self.sdk / "target/lib"
        out.mkdir(parents=True, exist_ok=True)
        own, crt, stub_objects = title[:len(TEMPLATE_SOURCES)], title[-3], title[-2:]
        archives = [self.pack / "sdl/lib/libSDL3.a", self.pack / "shaderc/libshaderc_combined.a"]
        eboot, elf = out / "eboot.bin", out / "eboot.elf"
        key = fingerprint(self.tools, Path(__file__), *(stat_key(o) for o in [*title, *game, *runtime]))
        if eboot.is_file() and elf.is_file() and self.state.fresh("link", key):
            say("    já gerado")
            return eboot
        self.state.forget("link")
        lld = [self.bin / "ld.lld.exe", "-m", "elf_x86_64"]
        # (what the SDK's prospero-lld adds to every link)
        common = ["--eh-frame-hdr", "-z", "max-page-size=0x4000", "-mllvm", "-emulated-tls"]
        stubs = []
        for name, obj in zip(("libSceAgc", "libSceAgcDriver"), stub_objects):
            stubs.append(out / f"{name}.so")
            self.run([*lld, "-T", self.sdk / "ldscripts/elf_x86_64.x", *common, "--shared", "-soname", f"{name}.prx",
                      "-o", stubs[-1], obj, "--hash-style=gnu"], f"link-{name}")
        flags = (self.pack / "link-flags.txt").read_text(encoding="ascii").split()
        bound = [f.removeprefix("--defsym=").split("=")[0] for f in flags if f.startswith("--defsym=")]
        (out / "local.map").write_text("{\n local:\n" + "".join(f"  {b};\n" for b in bound) + "};\n", encoding="ascii")
        native, modules = self.vulkan / "tooling/native", sorted(lib.glob("*.so"))
        pie = out / "llvm-pie.elf"
        arguments = ["-pie", "-T", self.vulkan / "tooling/psbc/ps5-pie-unwind.ld", "-L", native, *common, *flags,
                     "--version-script", out / "local.map", "--version-script", native / "app-symbols.map", "--exclude-libs=ALL",
                     "-e", "_start", "-o", pie, crt, *own,
                     "--start-lib", *game, "--end-lib",  # (an archive's rules, without llvm-ar)
                     *runtime, *archives, *stubs, "-L", lib,
                     "--whole-archive", self.pack / "radv/lib/libvulkan_radeon.ps5.a", "--no-whole-archive",
                     "--start-group", lib / "libc++.a", lib / "libc++abi.a", lib / "libunwind.a",
                     self.pack / "rt/libclang_rt.builtins-x86_64.a", lib / "libps5platform.a", "--end-group",
                     "--as-needed", *modules, "--hash-style=gnu"]
        response = out / "link.rsp"
        response.write_text("\n".join(f'"{posix(a)}"' for a in arguments), encoding="utf-8")
        self.run([*lld, f"@{posix(response)}"], "link")

        # The checks of link-title.sh: here rather than on the console
        undefined = {line.split()[-1].split("@")[0] for line in self.nm("-D", "--undefined-only", pie) if line.split()[0] == "U"}
        exported = set()
        for module in [m for m in modules if m.name not in ("libkernel_sys.so", "libScePosixForWebKit.so")] + stubs:
            exported |= {line.split()[-1] for line in self.nm("-D", "--defined-only", module)}
        if not undefined or "localeconv" in undefined:
            raise BuildError("localeconv não foi ligado à camada de plataforma" if undefined else "o executável não importa nada: link inválido")
        if nulls := sorted(undefined - exported):
            raise BuildError("funções que nenhum módulo do console fornece (nulas ao rodar): " + " ".join(nulls[:20]))
        end = image_end(pie)
        if end >= IMAGE_LIMIT:
            raise BuildError(f"o executável termina em {end:#x}, além do limite do console ({IMAGE_LIMIT:#x})")

        tool = self.bin / "ps5-native-tool.exe"
        self.run([tool, "link", "--in", pie, "--out", elf, "--stub-dir", lib, "--stub", stubs[0], "--stub", stubs[1],
                  "--module-sdk", "0x02000009", "--companion-sdk", "0x08050001", "--file-name", "eboot.elf"], "convert")
        self.run([tool, "self", "--sign", "--in", elf, "--out", eboot, "--magic", "0x1D3D154F"], "sign")
        if not re.search(r"integrity:\s*valid", self.run([tool, "self", "--inspect", "--file", eboot], "inspect")):
            raise BuildError("a conferência do eboot.bin assinado falhou")
        self.state.done("link", key)
        say(f"    assinatura válida; {len(undefined)} importações, todas presentes no console; "
            f"fim da imagem {end:#x} (limite {IMAGE_LIMIT:#x})")
        return eboot

    def notices(self) -> Path:
        """The pack's LEGAL.txt and licenses/, with the template revision this title is built from."""
        out = WORK / "notices"
        wipe(out)
        shutil.copytree(self.pack / "notices", out)
        parts = json.loads((out / "licenses/components.json").read_text(encoding="utf-8"))
        source = next(p for p in parts if p["id"] == "title")["source"]
        git = shutil.which("git")

        def ask(*a) -> str:
            return subprocess.run([git, "-C", str(self.template), *a], capture_output=True, text=True).stdout.strip() if git else ""
        if revision := ask("rev-parse", "HEAD"):
            readme = out / "licenses/README.txt"
            readme.write_text(readme.read_text(encoding="utf-8").replace(source["revision"], revision), encoding="utf-8", newline="\n")
            source.update(revision=revision, dirty=bool(ask("status", "--porcelain", "--untracked-files=no")))
            (out / "licenses/components.json").write_text(json.dumps(parts, indent=1, ensure_ascii=False) + "\n", encoding="utf-8", newline="\n")
        return out

    def package(self, eboot: Path) -> Path:
        step("Montando o pacote", "package")
        t, app = self.template, self.args.out.resolve() / TITLE_ID
        samples = re.findall(r"\n[ \t]*SAMPLE\(([a-z0-9_]+),", (t / "ps5/src/samples.cpp").read_text(encoding="utf-8"))
        files: dict[str, Path] = {}

        def tree(folder: Path, dest: str, required=True, pattern="*"):
            found = [f for f in folder.rglob(pattern) if f.is_file()] if folder.is_dir() else []
            if required and not found:
                raise BuildError(f"nada para empacotar em {folder}")
            for f in found:
                files[f"{dest}/{f.relative_to(folder).as_posix()}"] = f

        notices = self.notices()
        tree(self.pack / "assets", "assets")
        tree(notices / "licenses", "licenses")
        files["LEGAL.txt"] = notices / "LEGAL.txt"
        files["licenses/CRT-NOTICE.txt"] = ROOT / "runtime/nvn/vulkan/crt/NOTICE"
        files["licenses/GPL-3.0.txt"] = REPO / "LICENSE"
        param = WORK / "param.json"  # (with the line ends it has in git, whatever this checkout's)
        text = (t / "ps5/sce_sys/param.json").read_text(encoding="utf-8")
        if not param.is_file() or param.read_bytes() != text.encode():
            param.write_text(text, encoding="utf-8", newline="\n")
        files["sce_sys/param.json"] = param
        for name in ("icon0.png", "pic0.dds", "pic1.dds", "snd0.at9"):
            if (t / "ps5/sce_sys" / name).is_file():
                files[f"sce_sys/{name}"] = t / "ps5/sce_sys" / name
        files["sce_module/libc.prx"] = self.vulkan / "runtime/libc.prx"
        for name in ("base", *samples):
            tree(t / "shaders/glsl" / name, f"shaders/glsl/{name}", required=False, pattern="*.spv")
        for part in ("exefs", "romfs"):  # (not setup.json: this PC's own paths)
            tree(DATA / "extracted" / part, f"extracted/{part}")
        tree(DATA / "sysroot/fonts", "fonts")
        tree(DATA / "sysroot/sysdata", "sysdata")
        files["assets/splash/logo.png"] = REPO / "docs/Splashscreen/logo.png"
        files["assets/splash/splash.wav"] = REPO / "docs/Splashscreen/splash.wav.wav"
        files["framegen/network.fgw"] = self.pack / "deps/framegen/PS5_MihawkGen/framegen/models/network.fgw"
        a = self.args
        if a.smm1:
            tree(WORK / "smm1/mods-generated", "mods-generated")
        if options := first_options(a.hundred, a.unlock_all, a.costumes, a.lanky, a.title_letters):
            (WORK / "smm2mods.ini").write_text(options, encoding="ascii", newline="\n")
            files["config-inicial/smm2mods.ini"] = WORK / "smm2mods.ini"
        files["eboot.bin"] = eboot  # (last: a package cut short has no new executable)

        listing = WORK / "state" / f"package-{fingerprint(str(app).lower())[:12]}.json"
        before = set(json.loads(listing.read_text(encoding="utf-8"))) if listing.is_file() else set()
        # The package that was there stays whole while the new files are copied beside it, then they take their names
        # at once, the executable last. Cut short in between, UNFINISHED says so and the next run goes on.
        app.mkdir(parents=True, exist_ok=True)
        for left in app.rglob("*" + PART):
            left.unlink()
        new = []
        for rel, source in files.items():
            target, s = app / rel, source.stat()
            if target.is_file():
                d = target.stat()
                if d.st_size == s.st_size and abs(d.st_mtime - s.st_mtime) < 2:
                    continue
            new.append((target, source, s.st_size))
        size, done, told = sum(n[2] for n in new), 0, 0.0
        if (free := shutil.disk_usage(app).free) < size + SPARE:
            raise BuildError(f"faltam {(size + SPARE - free) / 1e9:.1f} GB em {app.drive} para o pacote", "DISK", "Libere espaço ou escolha outro disco.")
        for target, source, length in new:
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(source, target.with_name(target.name + PART))
            done += length
            if time.time() - told > 0.3:
                told = time.time()
                emit("progress", f"{done / max(size, 1):.4f}")
        old = before - set(files)
        if new or old or (app / UNFINISHED).exists():
            (app / UNFINISHED).write_text("O preparo desta pasta foi interrompido. Prepare de novo antes de copiar para o PS5.\n", encoding="utf-8")
            listing.parent.mkdir(parents=True, exist_ok=True)
            listing.write_text(json.dumps(sorted(before | set(files))), encoding="utf-8")  # (known as ours even if cut short)
            for target, _, _ in new:
                insist(lambda t=target: os.replace(t.with_name(t.name + PART), t))
            # Only what an earlier run put there is taken out; any other file stays
            for rel in old:
                (app / rel).unlink(missing_ok=True)
        listing.parent.mkdir(parents=True, exist_ok=True)
        listing.write_text(json.dumps(sorted(files)), encoding="utf-8")
        if wrong := [rel for rel, source in files.items() if not (app / rel).is_file() or (app / rel).stat().st_size != source.stat().st_size]:
            raise BuildError(f"{len(wrong)} arquivos do pacote não conferem, por exemplo {wrong[0]}")
        if digest(app / "eboot.bin") != digest(eboot):
            raise BuildError("a cópia do eboot.bin não confere")
        self.run([self.bin / "ps5-native-tool.exe", "self", "--inspect", "--file", app / "sce_module/libc.prx"], "inspect-libc")
        (app / UNFINISHED).unlink(missing_ok=True)
        present = (p.relative_to(app).as_posix() for p in app.rglob("*") if p.is_file())
        others = [f for f in present if f not in files]
        say(f"    {len(files)} arquivos, {len(new)} copiados agora")
        if others:
            say(f"    aviso: {len(others)} arquivos que não são deste build ficaram na pasta, por exemplo {others[0]}")
        return app

    def room(self) -> None:
        """Free space for what is still to be made, before an hour of work ends for want of it."""
        need = sum(size for folder, size in WORK_SIZE.items() if not folder.exists())
        if self.args.smm1 and not (WORK / "smm1/mods-generated").exists():
            need += SMM1_SIZE
        app = self.args.out.resolve() / TITLE_ID
        disks = {ROOT.drive.upper(): need}
        if not (app / "eboot.bin").is_file():
            disks[app.drive.upper()] = disks.get(app.drive.upper(), 0) + PACKAGE_SIZE
        for drive, wanted in disks.items():
            free = shutil.disk_usage(drive + "\\").free
            if free < wanted + SPARE:
                raise BuildError(f"faltam {(wanted + SPARE - free) / 1e9:.1f} GB livres em {drive}", "DISK", "Libere espaço ou escolha outro disco.")

    def all(self) -> None:
        started = time.time()
        self.check()
        complete = self.find_inputs()
        self.find_smm1()
        if self.args.check:
            say("\nTudo pronto para compilar." if complete else "\nFaltam arquivos de entrada (veja acima).")
            return
        self.apart()
        if self.args.clean:
            if not complete:
                raise BuildError("para refazer do zero são necessários todos os arquivos de entrada (veja acima)", "NOT_FOUND")
            self.clean()
        self.room()
        self.deps()
        self.extract()
        self.smm1()
        self.generate()
        # (the runtime first: an error in the code people edit shows in seconds, not after the long step)
        runtime = self.compile_runtime()
        title = self.compile_title()
        eboot = self.link(title, self.compile_game(), runtime)
        app = self.package(eboot)
        minutes, seconds = divmod(round(time.time() - started), 60)
        emit("done", app)
        say(f"\nPronto em {minutes} min {seconds} s: {app}")
        say(f"  eboot.bin  {(app / 'eboot.bin').stat().st_size:,} bytes, sha256 {digest(app / 'eboot.bin')}")
        say("Para enviar só o executável ao PS5, com o jogo fechado:")
        say(f"  {self.python} -I {ROOT / 'ps5/deploy_eboot.py'} {app / 'eboot.bin'} {eboot.with_name('eboot.elf')} "
            "--label anterior --host IP_DO_PS5")


def main() -> int:
    parser = argparse.ArgumentParser(prog="Build-PS5.cmd", description="Compila o SMM2 3.0.3 para PS5 no Windows, sem Docker nem WSL2.")
    parser.add_argument("--rom", type=Path, default=REPO / "Rom", help="pasta dos NSPs (jogo base e atualização 3.0.3)")
    parser.add_argument("--keys", type=Path, default=REPO / "Keys/prod.keys", help="arquivo prod.keys")
    parser.add_argument("--firmware", type=Path, default=REPO / "Firmeware", help="pasta da firmware do Switch (.nca)")
    parser.add_argument("--out", type=Path, default=REPO / "dist", help=f"onde fica a pasta {TITLE_ID}")
    parser.add_argument("--source", type=Path, action="append", default=[], metavar="ARQUIVO",
                        help="NSP, XCI ou pasta extraída do jogo, em vez de procurar em --rom (repita para cada um)")
    parser.add_argument("--hundred", type=int, choices=(0, 1), default=1, help="opção inicial: Desafio 100 Mario (padrão: 1)")
    parser.add_argument("--unlock-all", type=int, choices=(0, 1), default=1, help="opção inicial: todas as dificuldades abertas (padrão: 1)")
    parser.add_argument("--smm1", type=Path, metavar="DISCO", help="Super Mario Maker de Wii U para os mods do SMM1: o .wux ou a pasta extraída")
    parser.add_argument("--wiiu-keys", type=Path, metavar="KEYS.TXT", help="chaves do Wii U, para abrir o .wux")
    for name, text in (("costumes", "Trajes do Cogumelo Misterioso"), ("lanky", "Mario Esquisito"), ("title-letters", "Letras do título do SMM1")):
        parser.add_argument(f"--{name}", type=int, choices=(0, 1), default=0, help=f"opção inicial, com --smm1: {text} (padrão: 0)")
    parser.add_argument("--clean", action="store_true", help="refaz tudo do zero (apaga só os arquivos de trabalho do build)")
    parser.add_argument("--events", action="store_true", help=argparse.SUPPRESS)
    parser.add_argument("--jobs", type=int, default=0, help="compilações em paralelo (padrão: conforme o processador e a memória livre)")
    parser.add_argument("--builder", type=Path, default=Path(os.environ.get("SMM2_BUILDER", REPO / "builder")), help="pasta das ferramentas")
    parser.add_argument("--template", type=Path, default=Path(os.environ.get("SMM2_TEMPLATE", REPO.parent / "SMM2-Template-smm2")),
                        help="checkout do template do título")
    parser.add_argument("--check", action="store_true", help="só confere ferramentas e arquivos de entrada")
    args = parser.parse_args()
    for name in ("rom", "keys", "firmware"):  # (the steps run in recomp/, not where the player typed)
        setattr(args, name, getattr(args, name).resolve())
    args.source = [p.resolve() for p in args.source]
    for name in ("smm1", "wiiu_keys"):
        if value := getattr(args, name):
            setattr(args, name, value.resolve())
    sys.stdout.reconfigure(encoding="utf-8")
    global events
    events = args.events
    if events:
        sys.stdin.readline()  # (the window has us in its job by then: it can end all we start)
    try:
        with only_one():
            Build(args).all()
    except BuildError as error:
        say(f"\nERRO: {error}")
        emit("error", error.code, str(error).splitlines()[0], error.hint)
        return 1
    except OSError as error:
        if not events:
            raise
        say(f"ERRO: {error}")
        emit("error", {13: "DENIED", 28: "DISK"}.get(error.errno, "IO"), error.strerror or "erro de disco", "")
        return 1
    except Exception:
        if not events:
            raise
        (WORK / "logs").mkdir(parents=True, exist_ok=True)
        (WORK / "logs/python.log").write_text(traceback.format_exc(), encoding="utf-8")
        emit("error", "INTERNAL", "erro interno do build", "")
        return 1
    except KeyboardInterrupt:
        say("\nInterrompido. Rode de novo para continuar de onde parou.")
        return 130
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
