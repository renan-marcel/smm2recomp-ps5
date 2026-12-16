"""ps5/deploy_files.py's LOCAL=REMOTE expansion: a folder becomes its files, in order, under the remote folder.
No console needed.  python -I tools/test_deploy_files.py"""
import importlib.util
import sys
import tempfile
from pathlib import Path, PurePosixPath

spec = importlib.util.spec_from_file_location("deploy_files", Path(__file__).resolve().parent.parent / "ps5" / "deploy_files.py")
mod = importlib.util.module_from_spec(spec)
spec.loader.exec_module(mod)

fails = 0


def check(c, what):
    global fails
    if not c:
        fails += 1
        print("FAIL", what)


with tempfile.TemporaryDirectory() as t:
    root = Path(t)
    (root / "x" / "a").mkdir(parents=True)
    (root / "x" / "a" / "b.txt").write_text("b")
    (root / "x" / "c.txt").write_text("c")
    (root / "one.bin").write_bytes(b"1")
    got = mod.expand([mod.pair(f"{root / 'x'}=X"), mod.pair(f"{root / 'one.bin'}=f/one.bin")])
    want = [(root / "x" / "a" / "b.txt", PurePosixPath("X/a/b.txt")), (root / "x" / "c.txt", PurePosixPath("X/c.txt")),
            (root / "one.bin", PurePosixPath("f/one.bin"))]
    check(got == want, f"a folder's files in order, then a file: {got}")
    (root / "empty").mkdir()
    check(mod.expand([mod.pair(f"{root / 'empty'}=E")]) == [], "an empty folder: nothing")
    try:
        mod.pair("C:/x=../up")
        check(False, "a remote path out of the title folder is refused")
    except Exception:
        pass

print(f"{fails} FAILED" if fails else "all passed")
sys.exit(1 if fails else 0)
