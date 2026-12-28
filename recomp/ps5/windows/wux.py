"""The files of a Super Mario Maker (Wii U) disc image, .wux, that the SMM1 mods are made from (build.py).

The image is encrypted: the disc key opens its table of contents and the system partitions, and the console's common
key opens the tickets that hold the key of each title. Both are looked for in the player's own key file by trying what
it has on the disc itself: a name written beside a key proves nothing. No key is ever shown, logged or stored, and
every block taken out is checked against the hashes on the disc.

    WUX     "WUX0", sector size, disc size; a table with the stored sector of each disc sector (equal ones share one)
    disc    0x18000: the table of contents: partitions SI (tickets), GM<title id> (games) and others
    FST     a partition's (or a title's) files: clusters, then entries as a tree
    hashed clusters: blocks of 0x10000: 0x400 of hashes, 0xFC00 of data whose IV is its own hash
"""
from __future__ import annotations

import ctypes
import hashlib
import re
import struct
import sys
from collections.abc import Callable
from pathlib import Path

SECTOR = 0x8000
BLOCK, HASHES = 0x10000, 0x400
TITLES = ("000500001018DC00", "000500001018DD00", "000500001014B700")  # Super Mario Maker: US, EU, JP
ZERO = bytes(16)


class WuxError(Exception):
    def __init__(self, text: str, code: str, hint: str = ""):
        super().__init__(text)
        self.code, self.hint = code, hint


class AES:
    """AES-128-CBC decryption, by Windows itself (bcrypt.dll)."""
    algorithm = None

    def __init__(self, key: bytes):
        lib = self.lib = ctypes.WinDLL("bcrypt")
        lib.BCryptDecrypt.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_ulong, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_ulong,
                                      ctypes.c_void_p, ctypes.c_ulong, ctypes.c_void_p, ctypes.c_ulong]
        if not AES.algorithm:
            h, mode = ctypes.c_void_p(), "ChainingModeCBC"
            self.good(lib.BCryptOpenAlgorithmProvider(ctypes.byref(h), ctypes.c_wchar_p("AES"), None, 0))
            self.good(lib.BCryptSetProperty(h, ctypes.c_wchar_p("ChainingMode"), ctypes.c_wchar_p(mode), 2 * len(mode) + 2, 0))
            AES.algorithm = h
        self.key = ctypes.c_void_p()
        self.good(lib.BCryptGenerateSymmetricKey(AES.algorithm, ctypes.byref(self.key), None, 0, key, len(key), 0))

    def __del__(self):
        if getattr(self, "key", None):
            self.lib.BCryptDestroyKey(self.key)

    @staticmethod
    def good(status: int) -> None:
        if status:
            raise OSError(f"bcrypt: {status & 0xffffffff:#x}")

    def decrypt(self, data: bytes, iv: bytes = ZERO) -> bytes:
        out, done = ctypes.create_string_buffer(len(data)), ctypes.c_ulong()
        chain = ctypes.create_string_buffer(iv, 16)  # (changed by the call)
        self.good(self.lib.BCryptDecrypt(self.key, data, len(data), None, chain, 16, out, len(data), ctypes.byref(done), 0))
        return out.raw


def u32(b: bytes, at: int) -> int:
    return struct.unpack_from(">I", b, at)[0]


def text(b: bytes) -> str:
    return b.split(b"\0")[0].decode("latin-1")


class Image:
    """The disc a .wux holds."""

    def __init__(self, path: Path):
        self.f = path.open("rb")
        head = self.f.read(32)
        self.sector, self.size = (struct.unpack_from("<I", head, 8)[0], struct.unpack_from("<Q", head, 16)[0]) if len(head) == 32 else (0, 0)
        if head[:4] != b"WUX0" or not 0x100 <= self.sector <= 1 << 28 or not 0 < self.size <= 1 << 36:
            raise WuxError("este arquivo não é uma imagem WUX válida", "WUX")
        count = -(-self.size // self.sector)
        table = self.f.read(4 * count)
        if len(table) != 4 * count:
            raise WuxError("a imagem WUX está incompleta", "WUX", "Refaça a cópia do disco.")
        self.table = struct.unpack(f"<{count}I", table)
        self.data = -(-(32 + 4 * count) // self.sector) * self.sector

    def close(self) -> None:
        self.f.close()

    def read(self, at: int, size: int) -> bytes:
        out = bytearray()
        while size > 0:
            index, inside = divmod(at, self.sector)
            n = min(size, self.sector - inside)
            if index >= len(self.table):
                raise WuxError("a imagem WUX está danificada", "WUX")
            self.f.seek(self.data + self.table[index] * self.sector + inside)
            part = self.f.read(n)
            if len(part) != n:
                raise WuxError("a imagem WUX está incompleta", "WUX", "Refaça a cópia do disco.")
            out += part
            at, size = at + n, size - n
        return bytes(out)


def candidates(file: Path) -> list[bytes]:
    """Every 128-bit number written in a key file, once each."""
    if file.stat().st_size > 64 << 20:
        raise WuxError("este arquivo de chaves não é um keys.txt", "WIIU_KEYS", "Escolha o keys.txt do Wii U.")
    found = re.findall(rb"(?<![0-9a-zA-Z])[0-9a-fA-F]{32}(?![0-9a-zA-Z])", file.read_bytes().replace(b"\0", b""))
    return [bytes.fromhex(k.decode()) for k in dict.fromkeys(k.lower() for k in found)]


class Files:
    """A partition's files. `start`: where its FST is; clusters are counted from `base`."""

    def __init__(self, image: Image, base: int, start: int, size: int, key: AES):
        self.image, self.base, self.key = image, base, key
        fst = key.decrypt(image.read(start, -(-size // SECTOR) * SECTOR))
        if fst[:4] != b"FST\0":
            raise WuxError("o índice de arquivos do disco não abriu", "WUX")
        factor, count = u32(fst, 4), u32(fst, 8)
        self.clusters = [(u32(fst, 0x20 * i + 0x20) * SECTOR, u32(fst, 0x20 * i + 0x24) * SECTOR, fst[0x20 * i + 0x34]) for i in range(count)]
        entries = 0x20 + 0x20 * count
        total = u32(fst, entries + 8)
        names = entries + 16 * total
        if names > len(fst):
            raise WuxError("o índice de arquivos do disco está danificado", "WUX")
        self.files: dict[str, tuple[int, int, int]] = {}  # path: cluster, offset in it, size
        folders: list[tuple[int, str]] = [(total, "")]  # (where each open folder ends, its path)
        for i in range(1, total):
            while folders[-1][0] <= i:
                folders.pop()
            kind, offset, length, flags, cluster = struct.unpack_from(">IIIHH", fst, entries + 16 * i)
            path = folders[-1][1] + text(fst[names + (kind & 0xffffff):][:256])
            if kind >> 24 & 1:
                folders.append((min(length, folders[-1][0]), path + "/"))
            elif not kind >> 24 & 0x80 and cluster < count:
                self.files[path] = cluster, offset if flags & 4 else offset * factor, length

    def chunks(self, path: str):
        """The file, a block at a time."""
        cluster, offset, left = self.files[path]
        start, _, mode = self.clusters[cluster]
        if mode != 2:
            data = self.raw(cluster, offset, left)
            yield data
            return
        while left > 0:
            block, inside = divmod(offset, BLOCK - HASHES)
            stored = self.image.read(self.base + start + block * BLOCK, BLOCK)
            own = self.key.decrypt(stored[:HASHES])[block % 16 * 20:][:20]
            data = self.key.decrypt(stored[HASHES:], own[:16])
            if hashlib.sha1(data).digest() != own:
                raise WuxError(f"{path}: os dados do disco não conferem", "WUX", "Refaça a cópia do disco.")
            data = data[inside:inside + left]
            yield data
            offset, left = offset + len(data), left - len(data)

    def raw(self, cluster: int, offset: int, size: int) -> bytes:
        """Of a cluster without hashes: one long CBC chain, begun with the cluster's number."""
        first = offset // 16 * 16
        at = self.base + self.clusters[cluster][0] + first
        iv = self.image.read(at - 16, 16) if first else struct.pack(">H", cluster) + bytes(14)
        return self.key.decrypt(self.image.read(at, -(-(offset - first + size) // 16) * 16), iv)[offset - first:][:size]


class Disc:
    """Opened with the player's keys: `game` is the Super Mario Maker on it."""

    def __init__(self, path: Path, key_file: Path):
        self.image = image = Image(path)
        if not image.read(0, 9).startswith(b"WUP-P-AMA"):
            raise WuxError("este disco não é o Super Mario Maker", "WUX_GAME", "Escolha o disco de Wii U do Super Mario Maker.")
        keys = candidates(key_file)
        head = image.read(0x18000, SECTOR)
        disc = next((k for k in map(AES, keys) if k.decrypt(head[:16])[:4] == bytes.fromhex("cca6e67b")), None)
        if not disc:
            raise WuxError("nenhuma chave deste arquivo abre o disco", "WIIU_DISC_KEY", "Escolha o keys.txt que tem a chave deste disco.")
        toc = disc.decrypt(head)
        parts = {}
        for i in range(min(u32(toc, 0x1c), 0xf0)):
            entry = toc[0x800 + 0x80 * i:][:0x80]
            parts[text(entry[:25])] = u32(entry, 0x20) * SECTOR
        game = next(((name, at) for name, at in parts.items() for t in TITLES if name.startswith("GM" + t)), None)
        if not game or "SI" not in parts:
            raise WuxError("o Super Mario Maker não está neste disco", "WUX_GAME")
        self.title = game[0][2:18]
        ticket = self.ticket(parts["SI"], disc)
        # The title key, by whichever common key makes the game's own index open
        start, size = self.header(game[1])
        first = image.read(start, 16)
        sealed, iv = ticket[0x1bf:0x1cf], bytes.fromhex(self.title) + bytes(8)
        for k in keys:
            key = AES(AES(k).decrypt(sealed, iv))
            if key.decrypt(first)[:4] == b"FST\0":
                break
        else:
            raise WuxError("falta a common key do Wii U neste arquivo", "WIIU_COMMON_KEY", "Escolha um keys.txt que tenha também a common key.")
        self.game = Files(image, game[1], start, size, key)

    def close(self) -> None:
        self.image.close()

    def header(self, at: int) -> tuple[int, int]:
        head = self.image.read(at, 0x20)
        if u32(head, 0) != 0xCC93A4F5:
            raise WuxError("uma partição do disco está danificada", "WUX")
        return at + u32(head, 4), u32(head, 0x14)

    def ticket(self, at: int, disc: AES) -> bytes:
        start, size = self.header(at)
        system = Files(self.image, at, start, size, disc)
        for path, (cluster, offset, length) in system.files.items():
            if path.endswith("title.tik"):
                # (this partition's IV: the place in the cluster, by 64 KB)
                place = at + system.clusters[cluster][0] + offset
                data = disc.decrypt(self.image.read(place, -(-length // 16) * 16), struct.pack(">QQ", 0, offset >> 16))
                if data[0x1dc:0x1e4].hex().upper() == self.title:
                    return data
        raise WuxError("o disco não tem o tíquete do jogo", "WUX")


def extract(disc: Disc, wanted: Callable[[str], bool], out: Path, progress: Callable[[float], None] = lambda _: None) -> int:
    """The game's files that `wanted` names, into `out` (paths as on the disc: meta/, content/). Returns how many."""
    chosen = sorted(p for p in disc.game.files if wanted(p))
    total, done = sum(disc.game.files[p][2] for p in chosen) or 1, 0
    for path in chosen:
        if any(part in ("", ".", "..") or re.search(r'[<>:"\\|?*\x00-\x1f]', part) for part in path.split("/")):
            raise WuxError("o índice de arquivos do disco está danificado", "WUX")
        target = out / path
        target.parent.mkdir(parents=True, exist_ok=True)
        with target.open("wb") as f:
            for data in disc.game.chunks(path):
                f.write(data)
                done += len(data)
                progress(done / total)
    return len(chosen)


def main() -> int:
    """wux.py --check IMAGE KEYS: "OK" or the code of what is wrong, for the window. Nothing else is printed."""
    if len(sys.argv) != 4 or sys.argv[1] != "--check":
        print(__doc__)
        return 2
    try:
        Disc(Path(sys.argv[2]), Path(sys.argv[3])).close()
        print("OK")
    except WuxError as error:
        print(error.code)
    except (OSError, struct.error, IndexError):
        print("IO")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
