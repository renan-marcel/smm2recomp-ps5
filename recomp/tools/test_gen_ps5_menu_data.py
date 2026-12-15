"""Tests of tools/gen_ps5_menu_data.py: the settings binds, the slider step and the restart mark (plan
docs/superpowers/plans/2026-12-15-ps5-menu-real-settings.md, task 1). Run from recomp/:
    python -I tools/test_gen_ps5_menu_data.py
"""
import json
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
GEN = HERE / "gen_ps5_menu_data.py"
SRC = HERE.parent.parent / "docs" / "Menu-04"
fails = 0


def check(ok, what):
    global fails
    if not ok:
        fails += 1
        print("FAIL", what)


def run(src, tmp):
    inc, rgba = Path(tmp) / "MenuData.inc", Path(tmp) / "figures.rgba"
    p = subprocess.run([sys.executable, "-I", str(GEN), str(src), str(inc), str(rgba)], capture_output=True, text=True)
    return p, inc.read_text(encoding="utf-8") if p.returncode == 0 else ""


def field_line(text, fid):
    m = re.search(r'^\s*\{"%s", .*\},$' % re.escape(fid), text, re.M)
    return m.group(0) if m else ""


with tempfile.TemporaryDirectory() as tmp:
    src = Path(tmp) / "Menu-04"
    shutil.copytree(SRC, src, ignore=shutil.ignore_patterns("*.html", "src", "tools"))
    p, text = run(src, tmp)
    check(p.returncode == 0, "the generator runs: %s" % p.stderr.strip())
    check("B_volume" in text and "B_count" in text, "the Bind enum")
    vol = field_line(text, "volume")
    check(vol.endswith("B_volume, 5, false},"), "volume: bind, step 5, no restart: %r" % vol)
    check(", 0, 200, " in vol and ", 100, When::" in vol, "volume: 0..200, 100 at first: %r" % vol)
    lang = field_line(text, "gameLang")
    check("B_language" in lang and lang.endswith(", true},"), "gameLang: bound, restart: %r" % lang)
    opts = re.search(r"kOpt_gameLang\[\] = \{\n(.*?)\n\};", text, re.S)
    rows = opts.group(1).splitlines() if opts else []
    check(len(rows) == 12 and rows[0].strip().startswith('{"auto"'), "gameLang: 12 options, auto first: %r" % rows[:1])
    for fid, b in (("reverb", "B_reverb"), ("movieAudio", "B_movie_audio"), ("muteBg", "B_mute_in_background"),
                   ("skipIntro", "B_skip_intro"), ("graph", "B_show_memory"), ("fpsCounter", "B_show_fps"),
                   ):
        check(b in field_line(text, fid), "%s bound to %s" % (fid, b))
    # (nothing in the PS5 title reads them yet - no prompt glyphs, game_in_play's weak default: previews, review 2026-12-15)
    for fid in ("prompts", "abSwap"):
        check(", B_none, " in field_line(text, fid), "%s: a preview until the title reads it" % fid)
    check(field_line(text, "speakers").endswith("B_none, 1, false},"), "speakers: no bind")

    # an unknown bind stops the generator, naming it
    menu = json.loads((src / "data/menu.json").read_text(encoding="utf-8"))
    next(f for f in menu["fields"] if f["id"] == "speakers")["bind"] = "nope"
    (src / "data/menu.json").write_text(json.dumps(menu, ensure_ascii=False), encoding="utf-8")
    p, _ = run(src, tmp)
    check(p.returncode != 0 and "nope" in (p.stderr + p.stdout), "an unknown bind fails, named")

print("all passed" if not fails else "%d FAILED" % fails)
sys.exit(1 if fails else 0)
