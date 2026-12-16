#!/usr/bin/env python3
"""Send local files to paths under the PS5 title folder over FTP, each checked by its size and read back.

Each file goes to <remote>.upload first, is read back and compared byte for byte, and only then takes its name; the
folders on the way are made (MKD). eboot.bin has its own script (deploy_eboot.py: the server stores the SELF's ELF).

Confirm first that no title is in the foreground (ps5debug's ps5_foreground_app: PID 0).

  python -I deploy_files.py LOCAL=REMOTE [LOCAL=REMOTE ...] [--host 192.168.1.177] [--port 2121]
  e.g. python -I deploy_files.py C:/.../dist/PPSA99015/framegen/network.fgw=framegen/network.fgw
A LOCAL folder sends every file under it, to the same places under REMOTE (LOCAL_DIR=REMOTE_DIR), each checked:
  e.g. python -I deploy_files.py C:/.../mods-generated=mods-generated
"""
import argparse
import hashlib
import os
from ftplib import FTP, error_perm
from pathlib import Path, PurePosixPath


def pair(text):
    local, sep, remote = text.rpartition("=")
    if not sep or not local or not remote:
        raise argparse.ArgumentTypeError(f"{text!r}: LOCAL=REMOTE")
    r = PurePosixPath(remote)
    if r.is_absolute() or ".." in r.parts:
        raise argparse.ArgumentTypeError(f"{remote!r}: a path inside the title folder")
    return Path(local), r


def expand(pairs):
    """Each (LOCAL, REMOTE): a file as it is; a folder as its files (sorted), at the same places under REMOTE."""
    out = []
    for local, rel in pairs:
        if local.is_dir():
            for p in sorted(x for x in local.rglob("*") if x.is_file()):
                out.append((p, rel.joinpath(*p.relative_to(local).parts)))
        else:
            out.append((local, rel))
    return out


def make_dirs(f, root, rel, made):
    at = root
    for part in rel.parent.parts:
        at = f"{at}/{part}"
        if at in made:
            continue
        try:
            f.mkd(at)
        except error_perm:  # (there already)
            pass
        made.add(at)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("files", nargs="+", type=pair, help="LOCAL=REMOTE, REMOTE relative to the title folder")
    ap.add_argument("--host", default=os.environ.get("PS5_HOST", "192.168.1.177"))
    ap.add_argument("--port", type=int, default=int(os.environ.get("FTP_PORT", "2121")))
    ap.add_argument("--title", default="PPSA99015")
    a = ap.parse_args()

    root = f"/data/homebrew/{a.title}"
    files = expand(a.files)
    made = set()
    total = 0
    with FTP() as f:
        f.connect(a.host, a.port, timeout=60)
        f.login()
        f.voidcmd("TYPE I")
        for local, rel in files:
            data = local.read_bytes()
            dest = f"{root}/{rel}"
            up = f"{dest}.upload"
            make_dirs(f, root, rel, made)
            with local.open("rb") as s:
                f.storbinary(f"STOR {up}", s, blocksize=1 << 20)
            got = bytearray()
            f.retrbinary(f"RETR {up}", got.extend, blocksize=1 << 20)
            if bytes(got) != data:
                raise SystemExit(f"{rel}: stored {len(got)} B differs from the {len(data)} B sent: left as {up}")
            try:
                f.delete(dest)
            except error_perm:
                pass
            f.rename(up, dest)
            size = f.size(dest)
            if size != len(data):
                raise SystemExit(f"{rel}: {size} B after the rename, not {len(data)} B: check the folder")
            total += size
            if len(files) <= 8:
                print(f"sent {local.name} -> {dest}: {size} B, sha256 {hashlib.sha256(data).hexdigest()}")
    if len(files) > 8:
        print(f"sent {len(files)} files, {total} B, each read back and its size checked")


if __name__ == "__main__":
    main()
