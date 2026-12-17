#!/usr/bin/env python3
"""Download the pinned AmiiboAPI snapshot and pack amiibo/amiibo.idx + amiibo/figures.pak.

Format (PS5_Longshot_Plus LSAMIIBO v1):
  amiibo.idx:  "LSAMIIBO" (8B) | version=1 (u32 LE) | count (u32 LE) | count * 136B records:
               id[8] | pic_offset (u64 LE) | pic_size (u32 LE) | w (u16 LE) | h (u16 LE) |
               name[48] | series[32] | character[32]  (ASCII NUL-padded)
  figures.pak: independent zstd frames (level 19) of w*h*4 RGBA8 pixels (max 144x180).

Usage:
  python recomp/tools/amiibo_catalogue.py
  python recomp/tools/amiibo_catalogue.py --app dist/PPSA99015 --cache recomp/work/amiibo-cache
  python recomp/tools/amiibo_catalogue.py --ps5-host 192.168.1.177
"""
import argparse
from ftplib import FTP
import hashlib
import json
import os
from pathlib import Path
import shutil
import struct
import sys
import urllib.request
import zipfile

AMIIBOAPI_COMMIT = "6115745c56ff762ce212ced6fbad9ea195d659b3"
AMIIBOAPI_URL = f"https://github.com/N3evin/AmiiboAPI/archive/{AMIIBOAPI_COMMIT}.zip"
MAX_W, MAX_H = 144, 180
MAGIC = b"LSAMIIBO"
VERSION = 1


def ascii_pad(text: str, size: int) -> bytes:
    cleaned = "".join(ch if 0x20 <= ord(ch) < 0x7F else "?" for ch in (text or ""))
    raw = cleaned.encode("ascii", errors="ignore")[: size - 1]
    return raw + b"\x00" * (size - len(raw))


def fetch(cache_dir: Path, expected_sha256: str = "") -> Path:
    cache_dir.mkdir(parents=True, exist_ok=True)
    tree = cache_dir / f"AmiiboAPI-{AMIIBOAPI_COMMIT}"
    marker = tree / ".unpacked"
    if marker.is_file():
        return tree
    zip_path = cache_dir / f"AmiiboAPI-{AMIIBOAPI_COMMIT}.zip"
    if not zip_path.is_file():
        part = zip_path.with_suffix(".zip.part")
        h = hashlib.sha256()
        print(f"[amiibo] downloading {AMIIBOAPI_URL}...", flush=True)
        with urllib.request.urlopen(AMIIBOAPI_URL, timeout=60) as resp, part.open("wb") as out:
            while True:
                chunk = resp.read(1024 * 1024)
                if not chunk:
                    break
                h.update(chunk)
                out.write(chunk)
        digest = h.hexdigest()
        if expected_sha256 and digest != expected_sha256:
            part.unlink(missing_ok=True)
            raise RuntimeError(f"SHA-256 mismatch: got {digest}, expected {expected_sha256}")
        os.replace(part, zip_path)
    tmp_dir = cache_dir / f".unpack-{os.getpid()}"
    shutil.rmtree(tmp_dir, ignore_errors=True)
    try:
        with zipfile.ZipFile(zip_path, "r") as zf:
            zf.extractall(tmp_dir)
    except zipfile.BadZipFile:
        zip_path.unlink(missing_ok=True)
        shutil.rmtree(tmp_dir, ignore_errors=True)
        raise
    extracted = tmp_dir / f"AmiiboAPI-{AMIIBOAPI_COMMIT}"
    if not extracted.is_dir():
        extracted = next(p for p in tmp_dir.iterdir() if p.is_dir())
    shutil.rmtree(tree, ignore_errors=True)
    shutil.move(str(extracted), str(tree))
    shutil.rmtree(tmp_dir, ignore_errors=True)
    marker.write_text("ok\n", encoding="utf-8")
    return tree


def read_figures(tree: Path, first_series: str = "Super Mario"):
    db = json.loads((tree / "database" / "amiibo.json").read_text(encoding="utf-8"))
    series_map = db.get("amiibo_series", {})
    char_map = db.get("characters", {})
    figures = []
    for full_id, info in db.get("amiibos", {}).items():
        clean = full_id.lower().removeprefix("0x")
        if len(clean) != 16:
            continue
        try:
            id_bytes = bytes.fromhex(clean)
        except ValueError:
            continue
        head, tail = clean[:8], clean[8:]
        series_key = "0x" + clean[12:14]
        char_key = "0x" + clean[:4]
        series = series_map.get(series_key, "Other")
        character = char_map.get(char_key, "")
        name = info.get("name", full_id)
        png = tree / "images" / f"icon_{head}-{tail}.png"
        figures.append((id_bytes, name, series, character, png if png.is_file() else None))
    figures.sort(key=lambda r: (0 if r[2] == first_series else 1, r[2].lower(), r[1].lower(), r[0]))
    return figures


def picture_pixels(png_path: Path):
    from PIL import Image
    with Image.open(png_path) as img:
        rgba = img.convert("RGBA")
        w, h = rgba.size
        if w > MAX_W or h > MAX_H:
            scale = min(MAX_W / w, MAX_H / h)
            w = max(1, int(round(w * scale)))
            h = max(1, int(round(h * scale)))
            rgba = rgba.resize((w, h), Image.Resampling.LANCZOS)
        return w, h, rgba.tobytes()


def write_catalogue(out_dir: Path, figures):
    import zstandard as zstd
    out_dir.mkdir(parents=True, exist_ok=True)
    pak_part = out_dir / "figures.pak.part"
    idx_part = out_dir / "amiibo.idx.part"
    cctx = zstd.ZstdCompressor(level=19)
    records = []
    offset = 0
    with pak_part.open("wb") as pak:
        for id_bytes, name, series, character, png in figures:
            pic_off, pic_sz, w, h = 0, 0, 0, 0
            if png is not None:
                try:
                    w, h, raw = picture_pixels(png)
                    frame = cctx.compress(raw)
                    pak.write(frame)
                    pic_off, pic_sz = offset, len(frame)
                    offset += pic_sz
                except Exception:
                    pic_off, pic_sz, w, h = 0, 0, 0, 0
            records.append(struct.pack(
                "<8sQIHH48s32s32s",
                id_bytes, pic_off, pic_sz, w, h,
                ascii_pad(name, 48), ascii_pad(series, 32), ascii_pad(character, 32),
            ))
    with idx_part.open("wb") as idx:
        idx.write(struct.pack("<8sII", MAGIC, VERSION, len(records)))
        for rec in records:
            idx.write(rec)
    os.replace(pak_part, out_dir / "figures.pak")
    os.replace(idx_part, out_dir / "amiibo.idx")
    print(f"[amiibo] wrote {len(records)} figures ({offset} bytes in figures.pak) to {out_dir}", flush=True)


def upload_to_ps5(out_dir: Path, host: str, port: int, title: str):
    remote_dir = f"/data/homebrew/{title}/amiibo"
    print(f"[amiibo] uploading to {host}:{port}{remote_dir}...", flush=True)
    with FTP() as ftp:
        ftp.connect(host, port, timeout=60)
        ftp.login()
        ftp.voidcmd("TYPE I")
        try:
            ftp.mkd(remote_dir)
        except Exception:
            pass
        for name in ("figures.pak", "amiibo.idx"):
            local = out_dir / name
            size = local.stat().st_size
            remote = f"{remote_dir}/{name}"
            staged = remote + ".upload"
            with local.open("rb") as f:
                ftp.storbinary(f"STOR {staged}", f, blocksize=1024 * 1024)
            got = ftp.size(staged)
            if got != size:
                raise RuntimeError(f"{remote}: size mismatch local={size} remote={got}")
            try:
                ftp.delete(remote)
            except Exception:
                pass
            ftp.rename(staged, remote)
            final = ftp.size(remote)
            print(f"[amiibo] OK {remote}: {final} bytes", flush=True)


def main():
    repo_root = Path(__file__).resolve().parents[2]
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--app", type=Path, default=repo_root / "dist" / "PPSA99015",
                   help="title folder (writes <app>/amiibo/amiibo.idx and figures.pak)")
    p.add_argument("--cache", type=Path, default=repo_root / "recomp" / "work" / "amiibo-cache",
                   help="download/unpack cache directory")
    p.add_argument("--first-series", default="Super Mario", help="series sorted first (default: Super Mario)")
    p.add_argument("--ps5-host", default="", help="optional PS5 IP to upload amiibo/ over FTP (e.g. 192.168.1.177)")
    p.add_argument("--ps5-port", type=int, default=2121, help="PS5 FTP port (default: 2121)")
    p.add_argument("--title", default="PPSA99015", help="PS5 title ID (default: PPSA99015)")
    args = p.parse_args()
    try:
        import PIL  # noqa: F401
        import zstandard  # noqa: F401
    except ModuleNotFoundError as exc:
        sys.exit(f"Missing dependency ({exc.name}). Install with: python -m pip install pillow zstandard")
    tree = fetch(args.cache)
    figures = read_figures(tree, first_series=args.first_series)
    out_dir = args.app / "amiibo"
    write_catalogue(out_dir, figures)
    if args.ps5_host:
        upload_to_ps5(out_dir, args.ps5_host, args.ps5_port, args.title)


if __name__ == "__main__":
    main()
