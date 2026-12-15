#!/usr/bin/env python3
"""Send a built eboot.bin to the PS5 title folder over FTP, checked, keeping the one it replaces.

The console's FTP server stores the signed SELF as the ELF it carries: the stored file is as long as the build's
eboot.elf and equal to it but for its tail (the section names, not loaded: zeroed). So the check is against the
ELF: the staged copy is read back and compared, every byte up to the last differing tail. Only then the staged
file takes eboot.bin's place, the previous one kept as eboot.bin.<label>.

Confirm first that no title is in the foreground (ps5debug's ps5_foreground_app: PID 0).

  python -I deploy_eboot.py eboot.bin eboot.elf --label before-cursor [--host 192.168.1.177] [--port 2121]
"""
import argparse
import hashlib
import os
from ftplib import FTP
from pathlib import Path

TAIL = 4096  # bytes at the end that may differ (the section-name data the server zeroes)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("eboot", type=Path, help="the built eboot.bin (signed SELF)")
    ap.add_argument("elf", type=Path, help="the build's eboot.elf (what the console stores)")
    ap.add_argument("--label", required=True, help="suffix for the replaced eboot.bin (eboot.bin.<label>)")
    ap.add_argument("--host", default=os.environ.get("PS5_HOST", "192.168.1.177"))
    ap.add_argument("--port", type=int, default=int(os.environ.get("FTP_PORT", "2121")))
    ap.add_argument("--title", default="PPSA99015")
    a = ap.parse_args()

    d = f"/data/homebrew/{a.title}/"
    up = f"{d}eboot.bin.upload-{a.label}"  # (a name of its own: another send at the same time cannot take it)
    elf = a.elf.read_bytes()
    with FTP() as f:
        f.connect(a.host, a.port, timeout=60)
        f.login()
        f.voidcmd("TYPE I")
        with a.eboot.open("rb") as s:
            f.storbinary(f"STOR {up}", s, blocksize=1 << 20)
        got = bytearray()
        f.retrbinary(f"RETR {up}", got.extend, blocksize=1 << 20)
        if len(got) != len(elf):
            raise SystemExit(f"stored {len(got)} B, the ELF is {len(elf)} B: not replacing eboot.bin")
        diff = [i for i in range(len(elf) - TAIL, len(elf)) if got[i] != elf[i]]
        head_ok = got[: len(elf) - TAIL] == elf[: len(elf) - TAIL]
        if not head_ok:
            raise SystemExit("the stored copy differs from the ELF before its tail: not replacing eboot.bin")
        try:
            f.delete(f"{d}eboot.bin.{a.label}")
        except Exception:
            pass
        try:
            f.rename(f"{d}eboot.bin", f"{d}eboot.bin.{a.label}")
        except Exception as e:
            print(f"(no previous eboot.bin kept: {e})")
        f.rename(up, f"{d}eboot.bin")
        size = f.size(f"{d}eboot.bin")
        if size != len(elf):  # (something else renamed in between: say so, do not guess)
            raise SystemExit(f"eboot.bin is {size} B after the rename, not the ELF's {len(elf)} B: check the folder")
    print(f"sent {a.eboot.name}: {a.eboot.stat().st_size} B -> stored {size} B (the ELF's size; "
          f"{len(diff)} tail bytes differ), sha256 stored {hashlib.sha256(got).hexdigest()}; "
          f"previous kept as eboot.bin.{a.label}")


if __name__ == "__main__":
    main()
