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
    for fid, bind in (("prompts", "B_prompts"), ("abSwap", "B_menu_ab_swap"), ("vibration", "B_vibration"), ("map", "B_controls_map")):
        check((", %s, " % bind) in field_line(text, fid), "%s: bound to %s" % (fid, bind))
    check(field_line(text, "speakers").endswith("B_none, 1, false},"), "speakers: no bind")

    # the Mods tab (plan docs/superpowers/plans/2026-12-15-ps5-menu-mods.md, task 1)
    MODS = [("modShellJumps", "B_mod_shell_jumps", "S_g_modsMoves"), ("modPoundHop", "B_mod_pound_hop", "S_g_modsMoves"),
            ("modSpinCatch", "B_mod_spin_catch", "S_g_modsMoves"), ("modOnewayLedge", "B_mod_oneway_ledge", "S_g_modsMoves"),
            ("modFireClimb", "B_mod_fire_climb", "S_g_modsMoves"), ("modMuncher", "B_mod_muncher", "S_g_modsMoves"),
            ("modOverlapPipes", "B_mod_overlap_pipes", "S_g_modsEditor"), ("modLongDown", "B_mod_long_down", "S_g_modsLook"),
            ("modSmwGoal", "B_mod_smw_goal", "S_g_modsLook")]
    for fid, b, g in MODS:
        ln = field_line(text, fid)
        check(", T_mods, " in ln and "Type::Toggle" in ln and (", %s, 1, false}," % b) in ln, "%s: mods tab, %s: %r" % (fid, b, ln))
        init = 1 if fid == "modSmwGoal" else 0
        check(re.search(r"kOpt_%s, 2, %d, When::" % (fid, init), ln) is not None, "%s: starts %d" % (fid, init))
        # (a group on its first field only: the header goes above it, the layout's rule)
        grp = g if fid in ("modShellJumps", "modOverlapPipes", "modLongDown") else "S_nil"
        check((", When::Always, %s, S_h_%s, " % (grp, fid)) in ln, "%s: group %s, a help: %r" % (fid, grp, ln))
    inst = field_line(text, "installed")
    check(", T_mods, " in inst and "Type::ModList" in inst and inst.endswith("B_none, 1, true},"), "installed: modlist, restart: %r" % inst)
    order = field_line(text, "order")
    check("B_mods_order" in order and re.search(r"kOpt_order, 2, 0, When::", order), "order: bound, 2 options: %r" % order)
    enum = re.search(r"enum Bind[^{]*\{([^}]*)\}", text)
    names = [x.strip() for x in enum.group(1).split(",")] if enum else []
    check(names[10:32] == ["B_menu_ab_swap", "B_mods_order", "B_mod_shell_jumps", "B_mod_pound_hop",
                           "B_mod_spin_catch", "B_mod_oneway_ledge", "B_mod_fire_climb", "B_mod_muncher",
                           "B_mod_overlap_pipes", "B_mod_long_down", "B_mod_smw_goal", "B_output_res",
                           "B_internal_res", "B_frame_gen", "B_frame_gen_by", "B_hud_corner", "B_touch_pointer",
                           "B_mod_lanky", "B_mod_costumes", "B_mod_title_letters", "B_anisotropy", "B_scaling_filter"],
          "the Bind order: %r" % names[10:32])
    check(names.index("B_output_res") == 21 and names.index("B_internal_res") == 22, "output 21, internal 22: %r" % names)
    # the output and internal resolutions (plan docs/superpowers/plans/2026-12-16-ps5-menu-resolution.md)
    out = field_line(text, "output")
    check("Type::Choice" in out and re.search(r"kOpt_output, 3, 0, When::", out) and out.endswith("B_output_res, 1, true},"),
          "output: 3 options from 2160p, bound, restart: %r" % out)
    check(re.search(r'kOpt_output\[\] = \{\s*\{"2160p"[^;]*"1440p"[^;]*"1080p"', text) is not None, "output: 2160p, 1440p, 1080p")
    inn = field_line(text, "internal")
    check(re.search(r"kOpt_internal, 8, 7, When::", inn) and inn.endswith("B_internal_res, 1, false},"),
          "internal: 8 options, 100%% first chosen, bound, live: %r" % inn)
    for lang in ("pt-BR", "en-US"):
        strings = json.loads((src / "data" / ("%s.json" % lang)).read_text(encoding="utf-8"))
        check(strings.get("h.output") and strings.get("h.internal"), "%s: the resolutions' helps" % lang)
    # frame generation (plan docs/superpowers/plans/2026-12-16-ps5-framegen.md, task 3)
    check(names.index("B_frame_gen") == 23 and names.index("B_frame_gen_by") == 24, "frame_gen 23, frame_gen_by 24: %r" % names)
    # the HUD's corner (the FPS counter and the memory graph): bind 25, four corners, top left first, live
    check(len(names) > 25 and names[25] == "B_hud_corner", "hud_corner 25: %r" % names[-4:])
    corner = field_line(text, "hudCorner")
    check(re.search(r"T_debug, S_f_hudCorner, Id::\w+, Type::Choice, kOpt_hudCorner, 4, 0, When::Always", corner) is not None
          and corner.endswith("B_hud_corner, 1, false},"), "hudCorner: 4 corners, top left chosen, bound, live: %r" % corner)
    check(re.search(r'kOpt_hudCorner\[\] = \{\s*\{"topLeft"[^;]*"topRight"[^;]*"bottomLeft"[^;]*"bottomRight"', text) is not None,
          "hudCorner: top left, top right, bottom left, bottom right")
    check(0 <= text.find('{"fpsCounter"') < text.find('{"hudCorner"') < text.find('{"framePlot"'), "hudCorner after the FPS counter")
    for lang in ("pt-BR", "en-US"):
        strings = json.loads((src / "data" / ("%s.json" % lang)).read_text(encoding="utf-8"))
        check(all(strings.get(k) for k in ("f.hudCorner", "h.hudCorner", "o.topLeft", "o.topRight", "o.bottomLeft",
                                           "o.bottomRight")), "%s: the corner's texts" % lang)
    gen = field_line(text, "generation")
    check(re.search(r"kOpt_generation, 2, 0, When::Always", gen) and gen.endswith("B_frame_gen, 1, true},"),
          "generation: off / to120, off first, bound, restart: %r" % gen)
    check(re.search(r'kOpt_generation\[\] = \{\s*\{"off"[^;]*"to120"', text) is not None, "generation: off, to120")
    meth = field_line(text, "fgMethod")
    check(re.search(r"kOpt_fgMethod, 5, 0, When::Enabled", meth) and meth.endswith("B_frame_gen_by, 1, false},"),
          "fgMethod: 5 options, built-in first, shown while on, bound, live: %r" % meth)
    check(re.search(r'kOpt_fgMethod\[\] = \{\s*\{"builtin"[^;]*"MihawkGen"[^;]*"ZeroFG"[^;]*"FidelityFX Optical Flow"'
                    r'[^;]*"MAKO FG"', text) is not None, "fgMethod: built-in, MihawkGen, ZeroFG, Optical Flow, MAKO")
    check("FSR 3.1 Frame Generation" not in text.split("kOpt_fgMethod[]")[1].split("};")[0], "no FSR 3.1 FG option")
    for lang in ("pt-BR", "en-US"):
        strings = json.loads((src / "data" / ("%s.json" % lang)).read_text(encoding="utf-8"))
        for k in ("o.to120", "o.builtin", "h.generation", "h.fgMethod"):
            check(strings.get(k), "%s: %s" % (lang, k))
    # the SMM1 (Wii U) mods and the touch pointer (plan docs/superpowers/plans/2026-12-16-ps5-smm1-mods.md, task 1)
    check(names[26:30] == ["B_touch_pointer", "B_mod_lanky", "B_mod_costumes", "B_mod_title_letters"],
          "touch_pointer 26, the SMM1 mods 27..29: %r" % names[25:])
    tp = field_line(text, "touchPointer")
    check(", T_controls, " in tp and re.search(r"Type::Toggle, kOpt_touchPointer, 2, 1, When::Always", tp) is not None
          and tp.endswith("B_touch_pointer, 1, false},"), "touchPointer: controls, on first, bound, live: %r" % tp)
    for fid, b, restart in (("lanky", "B_mod_lanky", "true"), ("costumes", "B_mod_costumes", "true"),
                            ("titleLetters", "B_mod_title_letters", "false")):
        ln = field_line(text, fid)
        check(", T_mods, " in ln and re.search(r"Type::Toggle, kOpt_%s, 2, 0, When::Always" % fid, ln) is not None
              and ln.endswith("%s, 1, %s}," % (b, restart)) and ("S_h_%s," % fid) in ln,
              "%s: mods tab, off first, %s, restart %s, a help: %r" % (fid, b, restart, ln))
    check(0 <= text.find('{"modSmwGoal"') < text.find('{"lanky"') < text.find('{"costumes"') < text.find('{"titleLetters"')
          < text.find('{"installed"'), "the SMM1 mods after the SMW goal wipe, before the installed list")
    want = {"pt-BR": {"f.lanky": "Mario Esquisito (SMM1)", "f.costumes": "Trajes do Cogumelo Misterioso (SMM1)",
                      "f.titleLetters": "Letras do t\u00edtulo (SMM1)", "f.touchPointer": "Ponteiro de toque",
                      "h.touchPointer": "Anal\u00f3gico R ou touchpad movem; clique do touchpad ou R3 tocam."},
            "en-US": {"f.lanky": "Lanky Mario (SMM1)", "f.costumes": "Mystery Mushroom costumes (SMM1)",
                      "f.titleLetters": "Title letters (SMM1)", "f.touchPointer": "Touch pointer",
                      "h.touchPointer": "Right stick or touchpad move it; the touchpad click or R3 touch."}}
    for lang, kv in want.items():
        strings = json.loads((src / "data" / ("%s.json" % lang)).read_text(encoding="utf-8"))
        for k, v in kv.items():
            check(strings.get(k) == v, "%s: %s = %r (%r)" % (lang, k, v, strings.get(k)))
        for k in ("h.lanky", "h.costumes", "h.titleLetters"):
            check("Wii U" in (strings.get(k) or ""), "%s: %s names the Wii U game" % (lang, k))
    # anisotropic filtering: the existing combo bound (spec docs/superpowers/specs/2026-12-16-ps5-anisotropic-design.md)
    check(names[30:31] == ["B_anisotropy"], "anisotropy is bind 30: %r" % names[29:])
    an = field_line(text, "aniso")
    check(", T_graphics, " in an and re.search(r"Type::Choice, kOpt_aniso, 5, 0, When::Always, S_details, S_h_aniso,", an)
          is not None and an.endswith("B_anisotropy, 1, true},"),
          "aniso: graphics, off first, under Details, a help, bound, at the next start: %r" % an)
    for lang, want_h in (("pt-BR", "Desligado"), ("en-US", "Off")):
        strings = json.loads((src / "data" / ("%s.json" % lang)).read_text(encoding="utf-8"))
        check(want_h in (strings.get("h.aniso") or ""), "%s: h.aniso says what Off does: %r" % (lang, strings.get("h.aniso")))
    # the scaling filter (plan docs/superpowers/plans/2026-12-16-ps5-scale-filter.md, task 1)
    check(names[31:33] == ["B_scaling_filter", "B_crt"], "scaling_filter is bind 31, CRT is 32: %r" % names[30:])
    sf = field_line(text, "scaleFilter")
    check(", T_graphics, " in sf and re.search(r"Type::Choice, kOpt_scaleFilter, 4, 3, When::Always, S_filters, "
                                               r"S_h_scaleFilter,", sf) is not None
          and sf.endswith("B_scaling_filter, 1, false},"), "scaleFilter: 4 options, Off first chosen, help, live: %r" % sf)
    for lang in ("pt-BR", "en-US"):
        strings = json.loads((src / "data" / ("%s.json" % lang)).read_text(encoding="utf-8"))
        check("Auto" in (strings.get("h.scaleFilter") or ""), "%s: h.scaleFilter names Auto" % lang)
    pt = json.loads((src / "data" / "pt-BR.json").read_text(encoding="utf-8"))
    check(pt.get("o.to120") == "Completar até 120 FPS" and pt.get("o.builtin") == "Integrado", "pt-BR names: %r %r" %
          (pt.get("o.to120"), pt.get("o.builtin")))
    for lang in ("pt-BR", "en-US"):
        strings = json.loads((src / "data" / ("%s.json" % lang)).read_text(encoding="utf-8"))
        for k in ["h." + fid for fid, _, _ in MODS] + ["modsNone", "modsSummary", "g.modsMoves", "g.modsEditor", "g.modsLook",
                                                     "f.installed", "priority", "alpha"]:
            check(strings.get(k), "%s: %s" % (lang, k))

    check(len(names) == 74 and names[51:53] == ["B_crt_restore", "B_crt_scanlines_intensity"],
          "Restore keeps bind 51 and the Scanlines adjustment uses bind 52")
    check(names[53:61] == ["B_hdr_mode", "B_hdr_peak_nits", "B_hdr_paper_white_nits", "B_hdr_ui_white_nits", "B_hdr_restore",
                           "B_hdr_calibrate", "B_hdr_status", "B_hdr_keep"],
          "the HDR binds are 53..60 (runtime/nvn/hdr.h HDR_BIND_*)")
    check(names[61:69] == ["B_online_service", "B_ocw_domain", "B_ocw_ip", "B_ocw_token",
                           "B_nextendo_sign_in", "B_nextendo_sign_out", "B_server_address", "B_server_token"],
          "the Online binds are 61..68")
    check(names[69:] == ["B_vibration", "B_controls_map", "B_show_frametime", "B_menu_size", "B_count"],
          "the Controls/HUD/Menu binds are 69..72")
    check('F_crt, 1u, 3, "", B_crt_lottes_warpX' in field_line(text, "crt_lottes_warpX"),
          "Lottes-only slider has three decimal places")
    check('F_crt, 8u, 0, "%", B_crt_scanlines_intensity' in field_line(text, "crt_scanlines_intensity"),
          "intensity is visible only for Scanlines")
    check('F_crt, 15u, 0, "%", B_crt_restore' in field_line(text, "crt_restore"),
          "Restore action is visible for all active profiles")
    opts = re.search(r"kOpt_crt\[\] = \{\n(.*?)\n\};", text, re.S)
    check(opts and re.findall(r'^\s*\{"([^"]+)"', opts[1], re.M) ==
          ["lottes_consumer_tv", "hyllian_fast", "zfast_crt", "scanlines", "off"], "CRT profile order")
    check(text.find('{"scaleFilter"') < text.find('{"crt"') < text.find('{"hdrMode"'), "CRT between Scale and HDR")
    # the HDR section (plan docs/superpowers/plans/2026-12-16-ps5-hdr.md): the mode always, its controls with Auto / HDR10
    check(text.find('{"crt_restore"') < text.find('{"hdrMode"') < text.find('{"hdr_peak_nits"') <
          text.find('{"hdr_paper_white_nits"') < text.find('{"hdr_ui_white_nits"') < text.find('{"hdr_calibrate"') <
          text.find('{"hdr_restore"') < text.find('{"hdrOutput"') < text.find('{"aniso"'), "HDR section order")
    opts = re.search(r"kOpt_hdrMode\[\] = \{\n(.*?)\n\};", text, re.S)
    check(opts and re.findall(r'^\s*\{"([^"]+)"', opts[1], re.M) == ["off", "auto", "hdr10"], "HDR mode order")
    check(field_line(text, "hdrMode").endswith("F_count, 0u, 0, \"%\", B_hdr_mode, 1, false},"), "mode always shown, live")
    for fid, lo, hi, st, init in (("hdr_peak_nits", 400, 4000, 50, 1000), ("hdr_paper_white_nits", 80, 300, 5, 200),
                                  ("hdr_ui_white_nits", 60, 300, 5, 160)):
        line = field_line(text, fid)
        check(("Type::Slider, nullptr, 0, %d," % init) in line and (", %d, %d, 0, F_hdrMode, 6u, 0, \" nits\", B_%s, %d, false}," %
              (lo, hi, fid, st)) in line, "%s: range, step, unit, visibility: %r" % (fid, line))
    for fid in ("hdr_calibrate", "hdr_restore"):
        check(("F_hdrMode, 6u" in field_line(text, fid)) and ("B_" + fid) in field_line(text, fid), fid)
    check("Type::Read" in field_line(text, "hdrOutput") and "F_count, 0u" in field_line(text, "hdrOutput") and
          "B_hdr_status" in field_line(text, "hdrOutput"), "current output: read only, always")

    menu = json.loads((src / "data/menu.json").read_text(encoding="utf-8"))
    restore = next(f for f in menu["fields"] if f["id"] == "crt_restore")
    restore["showIf"]["options"].append("unknown")
    (src / "data/menu.json").write_text(json.dumps(menu), encoding="utf-8")
    bad, _ = run(src, tmp)
    check(bad.returncode != 0 and "crt_restore: invalid showIf" in bad.stderr,
          "an invalid visibility option is rejected")
    restore["showIf"]["options"].pop()
    (src / "data/menu.json").write_text(json.dumps(menu), encoding="utf-8")

    # an unknown bind stops the generator, naming it
    menu = json.loads((src / "data/menu.json").read_text(encoding="utf-8"))
    next(f for f in menu["fields"] if f["id"] == "speakers")["bind"] = "nope"
    (src / "data/menu.json").write_text(json.dumps(menu, ensure_ascii=False), encoding="utf-8")
    p, _ = run(src, tmp)
    check(p.returncode != 0 and "nope" in (p.stderr + p.stdout), "an unknown bind fails, named")

print("all passed" if not fails else "%d FAILED" % fails)
sys.exit(1 if fails else 0)
