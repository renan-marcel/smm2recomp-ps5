#!/usr/bin/env python3
"""Compile the generated SMM2 C modules for the PS5 Prospero target.

This creates a static archive of the translated game functions. The PS5 host
runtime and final SELF link are separate steps; this archive alone is not a
launchable title.
"""
from __future__ import annotations

import argparse
import concurrent.futures
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys


ROOT = Path(__file__).resolve().parents[1]
DEFAULT_SDK = ROOT / ".local" / "ps5-deps" / "ps5-payload-sdk"
DEFAULT_GEN = ROOT / "work" / "generated" / "smm2-ps5"
DEFAULT_OUT = ROOT / "work" / "ps5" / "smm2-game"
WRAPPER = ROOT / "ps5" / "deps" / "PS5_Vulkan" / "tooling" / "prospero-clang18"

FLAGS = [
    "-O1",
    "-fno-strict-aliasing",
    "-Wno-return-type",
    "-Wno-unused-label",
    "-fvisibility=hidden",
    "-ffunction-sections",
    "-fdata-sections",
    "-fno-omit-frame-pointer",
    # (no unwind tables: guest threads end with longjmp and the crash log walks rbp, so nothing unwinds through game
    # code; they were ~6.5 MB of an image that must end below 0xEC00000, CE-105773-3. Validated on the console
    # 2026-12-15 with the same objects stripped of .eh_frame)
    "-fno-asynchronous-unwind-tables",
    "-fno-unwind-tables",
    "-ffp-contract=off",
    "-mcx16",
    "-march=znver2",
    "-D__PROSPERO__",
    "-Iruntime",
]


def digest(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as source:
        for block in iter(lambda: source.read(1024 * 1024), b""):
            h.update(block)
    return h.hexdigest()


def compile_one(job: tuple[str, str, str, str, str, list[str]]) -> tuple[Path, bool]:
    source_s, output_s, key_s, wrapper_s, sdk_s, flags = job
    source, output, key = Path(source_s), Path(output_s), Path(key_s)
    cache_key = hashlib.sha256(
        ("\0".join(flags) + "\0" + sdk_s + "\0" + digest(source)).encode()
    ).hexdigest()
    if output.is_file() and key.is_file() and key.read_text(encoding="ascii") == cache_key:
        return output, False
    output.parent.mkdir(parents=True, exist_ok=True)
    command = [wrapper_s, *flags, "-c", str(source), "-o", str(output)]
    result = subprocess.run(command, cwd=ROOT, env={**os.environ, "PS5_PAYLOAD_SDK": sdk_s})
    if result.returncode:
        raise RuntimeError(f"compile failed ({result.returncode}): {source.relative_to(ROOT)}")
    key.write_text(cache_key, encoding="ascii")
    return output, True


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--sdk", type=Path, default=DEFAULT_SDK)
    parser.add_argument("--gen", type=Path, default=DEFAULT_GEN)
    parser.add_argument("--out", type=Path, default=DEFAULT_OUT)
    parser.add_argument("--jobs", type=int, default=min(4, os.cpu_count() or 1))
    args = parser.parse_args()
    sdk = args.sdk.resolve()
    gen = args.gen.resolve()
    out = args.out.resolve()
    if not (sdk / "target" / "include").is_dir() or not (sdk / ".ps5-sdk-revision").is_file():
        parser.error(f"PS5_PayloadSDK not installed at {sdk}; run ps5/builder/setup_sdk.sh first")
    if not WRAPPER.is_file():
        parser.error(f"PS5_Vulkan submodule is missing: {WRAPPER}")
    stamps = sorted(gen.glob(".gen-*"))
    if not stamps:
        parser.error(f"generated game code is missing or stale in {gen}; generate it for the 64 GiB guest base first")
    sources = sorted((gen / "main").glob("*.c")) + sorted((gen / "sdk").glob("*.c"))
    if not sources:
        parser.error(f"no generated C sources found under {gen}")

    jobs = []
    for source in sources:
        group = source.parent.name
        obj = out / "obj" / group / (source.stem + ".o")
        jobs.append((str(source), str(obj), str(obj) + ".key", str(WRAPPER), str(sdk),
                     [*FLAGS, f"-I{ROOT / 'runtime'}", f"-I{gen}", f"-I{gen / group}"]))

    # The runtime is linked into the same ELF for a PS5 title, so its static
    # game-library entry point has to be part of this archive as well.
    gamelib_id = stamps[-1].name.removeprefix(".gen-")
    entry = ROOT / "tools" / "gamelib_entry.c"
    entry_obj = out / "obj" / "tools" / "gamelib_entry.o"
    jobs.append((str(entry), str(entry_obj), str(entry_obj) + ".key", str(WRAPPER), str(sdk),
                 [*FLAGS, f'-DGAMELIB_ID="{gamelib_id}"', "-DGAME_ID=\"smm2\"",
                  f"-I{ROOT / 'runtime'}", f"-I{gen}"]))

    print(f"PS5 SDK revision: {(sdk / '.ps5-sdk-revision').read_text(encoding='ascii').strip()}", flush=True)
    print(f"Compiling {len(jobs)} generated C modules with {args.jobs} workers", flush=True)
    compiled = 0
    objects = []
    with concurrent.futures.ThreadPoolExecutor(max_workers=max(1, args.jobs)) as pool:
        futures = [pool.submit(compile_one, job) for job in jobs]
        for done, future in enumerate(concurrent.futures.as_completed(futures), 1):
            output, changed = future.result()
            objects.append(output)
            compiled += changed
            if done % 25 == 0 or done == len(futures):
                print(f"progress: {done}/{len(futures)} modules ({compiled} compiled, {done-compiled} cached)",
                      flush=True)

    archive = out / "libsmm2game.ps5.a"
    archive.parent.mkdir(parents=True, exist_ok=True)
    ar = sdk / "bin" / "llvm-ar"
    subprocess.run([str(ar), "rcs", str(archive), *map(str, sorted(objects))], check=True)
    ranlib = sdk / "bin" / "llvm-ranlib"
    if ranlib.exists():
        subprocess.run([str(ranlib), str(archive)], check=True)

    manifest = {
        "target": "x86_64-sie-ps5",
        "sdk_revision": (sdk / ".ps5-sdk-revision").read_text(encoding="ascii").strip(),
        "guest_base": "0x1000000000",
        "generated_source_count": len(sources),
        "archive_object_count": len(objects),
        "gamelib_id": gamelib_id,
        "generator_stamp": stamps[-1].name,
        "flags": FLAGS,
        "archive": archive.name,
        "archive_sha256": digest(archive),
        "launchable_title": False,
        "note": "Game code and static table entry point only; PS5 runtime/link/package still required.",
    }
    (out / "build.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
    print(f"archive: {archive} ({archive.stat().st_size:,} bytes)", flush=True)
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except RuntimeError as error:
        print(f"build_game: {error}", file=sys.stderr)
        raise SystemExit(1)
