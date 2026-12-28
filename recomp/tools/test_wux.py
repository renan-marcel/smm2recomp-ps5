"""ps5/windows/wux.py on a small made-up disc image, encrypted here with made-up keys: no game file, no real key.
    python -I tools/test_wux.py   (Windows: the AES is bcrypt.dll's)"""
import contextlib
import ctypes
import hashlib
import io
import struct
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "ps5" / "windows"))
import wux  # noqa: E402

fails = 0


def check(c, what):
    global fails
    if not c:
        fails += 1
        print("FAIL", what)


def code_of(f):
    try:
        f()
    except wux.WuxError as error:
        return error.code
    return None


def seal(key: bytes, data: bytes, iv: bytes = bytes(16)) -> bytes:
    aes = wux.AES(key)
    data += bytes(-len(data) % 16)
    out, done, chain = ctypes.create_string_buffer(len(data)), ctypes.c_ulong(), ctypes.create_string_buffer(iv, 16)
    aes.lib.BCryptEncrypt.argtypes = aes.lib.BCryptDecrypt.argtypes
    aes.good(aes.lib.BCryptEncrypt(aes.key, data, len(data), None, chain, 16, out, len(data), ctypes.byref(done), 0))
    return out.raw


def fst(clusters, tree) -> bytes:
    """tree: (name, None, children) or (name, (cluster, offset, size))"""
    entries, names = [], bytearray(b"\0")

    def add(node):
        at = len(names)
        names.extend(node[0].encode() + b"\0")
        if node[1] is None:
            i = len(entries)
            entries.append(None)
            for child in node[2]:
                add(child)
            entries[i] = struct.pack(">IIIHH", 1 << 24 | at, 0, len(entries) + 1, 0, 0)
        else:
            cluster, offset, size = node[1]
            entries.append(struct.pack(">IIIHH", at, offset // 32, size, 0, cluster))
    for node in tree:
        add(node)
    out = b"FST\0" + struct.pack(">II", 32, len(clusters)) + bytes(20)
    for sector, count, mode in clusters:
        out += struct.pack(">II", sector, count) + bytes(12) + bytes([mode]) + bytes(11)
    return out + struct.pack(">III", 1 << 24, 0, len(entries) + 1) + bytes(4) + b"".join(entries) + bytes(names)


def hashed(key: bytes, data: bytes) -> bytes:
    size, out = wux.BLOCK - wux.HASHES, b""
    blocks = [data[i:i + size].ljust(size, b"\0") for i in range(0, len(data), size)]
    for i, block in enumerate(blocks):
        group = blocks[i // 16 * 16:][:16]
        table = b"".join(hashlib.sha1(b).digest() for b in group).ljust(wux.HASHES, b"\0")
        out += seal(key, table) + seal(key, block, hashlib.sha1(block).digest()[:16])
    return out


DISC, COMMON, TITLE_KEY, OTHER = (hashlib.md5(n).digest() for n in (b"disc", b"common", b"title", b"other"))
TITLE = bytes.fromhex("000500001018DC00")
S = wux.SECTOR
big = bytes(i * 7 & 0xff for i in range(200_000))  # (over three blocks)
xml = b"<menu>made up</menu>"


def disc(names=("meta", "content"), title=TITLE, product=b"WUP-P-AMAE-00") -> bytearray:
    image = bytearray(0x40 * S)
    image[:len(product)] = product

    def put(at, data):
        image[at:at + len(data)] = data

    def partition(at, key, files):
        put(at, struct.pack(">IIIIII", 0xCC93A4F5, S, 0, 0, 0, len(files)))
        put(at + S, seal(key, files))
    toc = bytearray(S)
    toc[:4], toc[0x1c:0x20] = bytes.fromhex("cca6e67b"), struct.pack(">I", 2)
    for i, (name, sector) in enumerate(((b"SI", 4), (b"GM" + title.hex().upper().encode() + b"00", 0x10))):
        toc[0x800 + 0x80 * i:][:0]
        entry = name.ljust(0x20, b"\0") + struct.pack(">I", sector)
        toc[0x800 + 0x80 * i:0x800 + 0x80 * i + len(entry)] = entry
    put(0x18000, seal(DISC, bytes(toc)))
    ticket = bytearray(0x350)
    ticket[0x1bf:0x1cf], ticket[0x1dc:0x1e4] = seal(COMMON, TITLE_KEY, title + bytes(8)), title
    partition(4 * S, DISC, fst([(0, 1, 0), (2, 1, 0)], [("02", None, [("title.tik", (1, 0x1000, 0x350))])]))
    put(4 * S + 2 * S + 0x1000, seal(DISC, bytes(ticket)))
    partition(0x10 * S, TITLE_KEY, fst([(0, 1, 0), (2, 1, 1), (3, 16, 2)], [
        (names[0], None, [("meta.xml", (1, 0, len(xml))), ("tail.bin", (1, 0x40, 100))]),
        (names[1], None, [("Pack", None, [("a.pack", (2, 0, 100)), ("b.pack", (2, 128, len(big)))]), ("vazio", (2, 0, 0))])]))
    put(0x12 * S, seal(TITLE_KEY, xml.ljust(0x40, b"\0") + bytes(range(100)), struct.pack(">H", 1) + bytes(14)))
    put(0x13 * S, hashed(TITLE_KEY, b"A" * 100 + bytes(28) + big))
    return image


def packed(image: bytes) -> bytes:
    """As a .wux: equal sectors stored once."""
    seen, table, stored = {}, [], b""
    for i in range(0, len(image), S):
        part = bytes(image[i:i + S])
        if part not in seen:
            seen[part] = len(seen)
            stored += part
        table.append(seen[part])
    head = b"WUX0" + bytes.fromhex("2ed09910") + struct.pack("<IIQQ", S, 0, len(image), 0) + struct.pack(f"<{len(table)}I", *table)
    return head.ljust(-(-len(head) // S) * S, b"\0") + stored


with tempfile.TemporaryDirectory(prefix="wux ção ") as t:
    root = Path(t)

    def write(name, data) -> Path:
        (root / name).write_bytes(data)
        return root / name

    def keys(name, *values) -> Path:
        return write(name, "\r\n".join(f"{k.hex().upper() if i % 2 else k.hex()} # key {i}" for i, k in enumerate(values)).encode())
    good = write("disco.wux", packed(disc()))
    both = keys("keys.txt", OTHER, COMMON, DISC)
    check(good.stat().st_size < 0x40 * S, "the test image shares sectors")

    d = wux.Disc(good, both)
    check(d.title == TITLE.hex().upper(), "the title")
    check(set(d.game.files) == {"meta/meta.xml", "meta/tail.bin", "content/Pack/a.pack", "content/Pack/b.pack", "content/vazio"}, f"files: {set(d.game.files)}")
    parts = []
    n = wux.extract(d, lambda p: p != "content/Pack/a.pack", root / "saída", parts.append)
    d.close()
    read = lambda p: (root / "saída" / p).read_bytes()
    check(n == 4 and read("meta/meta.xml") == xml and read("meta/tail.bin") == bytes(range(100)), "files of a cluster without hashes")
    check(read("content/Pack/b.pack") == big and read("content/vazio") == b"", "files of a hashed cluster, across blocks")
    check(not (root / "saída/content/Pack/a.pack").exists(), "only what is wanted")
    check(parts == sorted(parts) and abs(parts[-1] - 1) < 1e-9, "progress to the end")

    check(code_of(lambda: wux.Disc(good, keys("a.txt", OTHER, COMMON))) == "WIIU_DISC_KEY", "no disc key")
    check(code_of(lambda: wux.Disc(good, keys("b.txt", OTHER, DISC))) == "WIIU_COMMON_KEY", "no common key")
    check(code_of(lambda: wux.Disc(good, write("c.txt", b"\xff\xfe nothing"))) == "WIIU_DISC_KEY", "no keys at all")
    check(code_of(lambda: wux.Disc(write("d.wux", b"x" * 100), both)) == "WUX", "not an image")
    check(code_of(lambda: wux.Disc(write("e.wux", packed(disc())[:0x30000]), both)) == "WUX", "cut short")
    check(code_of(lambda: wux.Disc(write("f.wux", packed(disc(product=b"WUP-P-ARDE-00"))), both)) == "WUX_GAME", "another game")
    check(code_of(lambda: wux.Disc(write("g.wux", packed(disc(title=bytes.fromhex("0005000010101D00")))), both)) == "WUX_GAME", "another game inside")

    hurt = disc()
    hurt[0x13 * S + 0x10000 + 0x5000] ^= 1  # (in the second block of the hashed cluster)
    d = wux.Disc(write("h.wux", packed(hurt)), both)
    check(code_of(lambda: wux.extract(d, lambda p: True, root / "h")) == "WUX", "a changed byte is found")
    d.close()
    for bad in ("..", "a:b", "x\\y"):
        d = wux.Disc(write("i.wux", packed(disc(names=("meta", bad)))), both)
        check(code_of(lambda: wux.extract(d, lambda p: True, root / "fora" / "i")) == "WUX", f"a name that leaves the folder: {bad}")
        d.close()
    check(not (root / "fora/Pack").exists(), "nothing outside")

    for args, want in (((good, both), "OK"), ((good, root / "a.txt"), "WIIU_DISC_KEY"), ((good, root / "none.txt"), "IO")):
        heard, sys.argv = io.StringIO(), ["wux.py", "--check", *map(str, args)]
        with contextlib.redirect_stdout(heard):
            check(wux.main() == 0, "--check")
        check(heard.getvalue() == want + "\n", f"--check says the code alone: {heard.getvalue()}")

print(f"{fails} FAILED" if fails else "all passed")
sys.exit(bool(fails))
