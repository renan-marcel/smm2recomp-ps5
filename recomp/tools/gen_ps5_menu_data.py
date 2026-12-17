#!/usr/bin/env python3
"""Generate the PS5 settings preview's tables from docs/Menu-04/data (Prompt 04): the console reads no JSON.

  python -I tools/gen_ps5_menu_data.py ../docs/Menu-04 runtime/ui/ps5menu/MenuData.inc build/ps5_menu_figures.rgba

Writes:
  - MenuData.inc: the tabs, the field descriptors (stable ids, translation keys, types, initial values, choices,
    visibility, groups, help), the pt-BR / en-US strings (pt-BR the fallback) and the synthetic Amiibo catalog;
  - the figures' picture (assets/figures.png, two 887 x 887 cells) reduced to two CELL x CELL cells, RGBA8 straight
    alpha, side by side - tools/gen_ps5_menu_assets.c packs it with the atlas into runtime/ps5_menu_assets.c.
Run from recomp/ after a change to the data or the picture, then gen_ps5_menu_assets.
"""
import json
import re
import struct
import sys
import zlib
from pathlib import Path

CELL = 448  # (the art shows at 249 units: sharp at 1080p, a little soft at 2160p)

SPRITES = {"Display", "Upscale", "Frames", "Hdr", "Volume", "Microphone", "Waveform", "Language", "Text",
           "Controller", "Vibration", "Tag", "Mods", "List", "Chart"}
TYPES = {"choice": "Choice", "toggle": "Toggle", "slider": "Slider", "meter": "Meter", "action": "Action",
         "read": "Read", "future": "Future", "dynamic": "Dynamic", "modlist": "ModList", "text": "Text"}
# fields drawn across both columns (the reference's #i-generation, #i-mic)
FULL = {"generation", "mic", "onlineService", "onlineStatus"}


def c_str(s):
    out = []
    for ch in s.encode("utf-8"):
        if ch in (0x22, 0x5C):
            out.append("\\" + chr(ch))
        elif 0x20 <= ch < 0x7F:
            out.append(chr(ch))
        else:
            out.append("\\x%02x\"\"" % ch)  # (closed and reopened: a hex escape must not run into the next digit)
    return '"' + "".join(out) + '"'


def ident(key):
    return "S_" + re.sub(r"[^A-Za-z0-9]", "_", key)


def png_rgba(path):
    d = Path(path).read_bytes()
    assert d[:8] == b"\x89PNG\r\n\x1a\n"
    pos, idat, w = 8, b"", 0
    while pos < len(d):
        n, t = struct.unpack(">I4s", d[pos:pos + 8])
        body = d[pos + 8:pos + 8 + n]
        if t == b"IHDR":
            w, h, depth, ctype, _, _, inter = struct.unpack(">IIBBBBB", body)
            assert depth == 8 and ctype == 6 and inter == 0, "RGBA8, not interlaced"
        elif t == b"IDAT":
            idat += body
        pos += 12 + n
    raw = zlib.decompress(idat)
    stride, bpp = w * 4, 4
    out = bytearray(h * stride)
    prev = bytearray(stride)
    for y in range(h):
        f = raw[y * (stride + 1)]
        line = bytearray(raw[y * (stride + 1) + 1:(y + 1) * (stride + 1)])
        if f == 1:
            for i in range(bpp, stride): line[i] = (line[i] + line[i - bpp]) & 255
        elif f == 2:
            for i in range(stride): line[i] = (line[i] + prev[i]) & 255
        elif f == 3:
            for i in range(stride): line[i] = (line[i] + ((line[i - bpp] if i >= bpp else 0) + prev[i]) // 2) & 255
        elif f == 4:
            for i in range(stride):
                a = line[i - bpp] if i >= bpp else 0
                b = prev[i]
                c = prev[i - bpp] if i >= bpp else 0
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                line[i] = (line[i] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 255
        out[y * stride:(y + 1) * stride] = line
        prev = line
    return w, h, out


def reduce_cell(w, px, x0, size, cell):
    """One size x size cell from x0, box-filtered to cell x cell, colours weighted by alpha (no dark fringe)."""
    out = bytearray(cell * cell * 4)
    for cy in range(cell):
        ya, yb = cy * size // cell, max(cy * size // cell + 1, (cy + 1) * size // cell)
        for cx in range(cell):
            xa, xb = x0 + cx * size // cell, x0 + max(cx * size // cell + 1, (cx + 1) * size // cell)
            r = g = b = a = n = 0
            for y in range(ya, yb):
                row = y * w * 4
                for x in range(xa, xb):
                    i = row + x * 4
                    al = px[i + 3]
                    r += px[i] * al; g += px[i + 1] * al; b += px[i + 2] * al; a += al; n += 1
            o = (cy * cell + cx) * 4
            if a:
                out[o:o + 4] = bytes((r // a, g // a, b // a, a // n))
    return out


# the runtime settings a field may be bound to (runtime/settings.c settings_bind_get / _set): the order is the Bind
# enum's, and settings.h's numbering - add only at the end
BINDS = ["volume", "reverb", "movie_audio", "mute_in_background", "language", "skip_intro", "show_memory", "show_fps",
         "prompts", "menu_ab_swap", "mods_order", "mod_shell_jumps", "mod_pound_hop", "mod_spin_catch", "mod_oneway_ledge",
         "mod_fire_climb", "mod_muncher", "mod_overlap_pipes", "mod_long_down", "mod_smw_goal", "output_res", "internal_res",
         "frame_gen", "frame_gen_by", "hud_corner",
         "touch_pointer", "mod_lanky", "mod_costumes", "mod_title_letters", "anisotropy",
         "scaling_filter", "crt",
         "crt_lottes_hardScan", "crt_lottes_hardPix", "crt_lottes_warpX",
         "crt_lottes_warpY", "crt_lottes_maskDark", "crt_lottes_maskLight",
         "crt_lottes_brightBoost", "crt_lottes_bloomAmount", "crt_hyllian_SCANLINES",
         "crt_hyllian_MASK_INTENSITY", "crt_hyllian_BRIGHTBOOST", "crt_hyllian_SHARPER",
         "crt_zfast_BLURSCALEX", "crt_zfast_LOWLUMSCAN", "crt_zfast_HILUMSCAN",
         "crt_zfast_BRIGHTBOOST", "crt_zfast_MASK_DARK", "crt_zfast_MASK_FADE",
         "crt_restore", "crt_scanlines_intensity",
         "hdr_mode", "hdr_peak_nits", "hdr_paper_white_nits", "hdr_ui_white_nits", "hdr_restore", "hdr_calibrate",
         "hdr_status", "hdr_keep",
         "online_service", "ocw_domain", "ocw_ip", "ocw_token",
         "nextendo_sign_in", "nextendo_sign_out", "server_address", "server_token",
         "vibration", "controls_map", "show_frametime", "menu_size"]


def main():
    src, inc, rgba_out = Path(sys.argv[1]), Path(sys.argv[2]), Path(sys.argv[3])
    menu = json.loads((src / "data/menu.json").read_text(encoding="utf-8"))
    pt = json.loads((src / "data/pt-BR.json").read_text(encoding="utf-8"))
    en = json.loads((src / "data/en-US.json").read_text(encoding="utf-8"))
    ami = json.loads((src / "data/amiibo.json").read_text(encoding="utf-8"))

    keys = list(pt.keys()) + [k for k in en if k not in pt]
    # keys the descriptors use must exist in pt-BR (the fallback)
    used = set(menu["tabs"])
    for f in menu["fields"]:
        used.add(f["label"])
        for o in f["options"]: used.add(o["key"])
        for k in ("group", "help"):
            if f.get(k): used.add(f[k])
    for s in ami["series"]: used.add(s["key"])
    missing = sorted(k for k in used if k not in pt)
    assert not missing, "keys without pt-BR text: %s" % missing
    names = {}
    for k in keys:
        n = ident(k)
        while n in names.values(): n += "_"
        names[k] = n
    tabs = menu["tabs"]
    fields = {f["id"]: f for f in menu["fields"]}

    L = []
    L.append("// Generated by tools/gen_ps5_menu_data.py from docs/Menu-04/data - do not edit.")
    L.append("// The PS5 settings preview's tables (Prompt 04): strings, tabs, fields, the synthetic Amiibo catalog.")
    L.append("namespace menu_ps5 {\nnamespace data {\n")
    L.append("enum Str : uint16_t {")
    L.append("    " + ", ".join(names[k] for k in keys) + ",\n    S_count, S_nil = 0xFFFF\n};")
    L.append("// [key][0] pt-BR, [1] en-US (NULL: not translated - pt-BR is drawn, and the absence logged once)")
    L.append("inline constexpr const char *kStrings[S_count][2] = {")
    for k in keys:
        L.append("    {%s, %s},  // %s" % (c_str(pt[k]) if k in pt else "nullptr",
                                           c_str(en[k]) if k in en else "nullptr", k.replace("*/", "")))
    L.append("};")
    L.append("inline constexpr const char *kStringKeys[S_count] = {" + ", ".join(c_str(k) for k in keys) + "};\n")
    L.append("enum Tab : uint8_t { " + ", ".join("T_" + t for t in tabs) + ", T_count };")
    L.append("inline constexpr Str kTabNames[T_count] = {" + ", ".join(names[t] for t in tabs) + "};\n")
    L.append("enum class Type : uint8_t { Choice, Toggle, Slider, Meter, Action, Read, Future, Dynamic, ModList, Text, Secret };")
    L.append("enum class When : uint8_t { Always, Enabled, Fixed };  // (frame generation: on / fixed)")
    L.append("struct Option { const char *id; Str key; const char *badge; };")
    L.append("// the runtime setting a field reads and writes (B_none: a preview field, simulated)")
    L.append("enum Bind : uint8_t { B_none, " + ", ".join("B_" + b for b in BINDS) + ", B_count };")
    L.append("enum Fid : uint8_t { " + ", ".join("F_" + re.sub(r"\W", "_", f["id"]) for f in menu["fields"]) + ", F_count };")
    L.append("struct Field {\n    const char *id;\n    Tab page;\n    Str label;\n    Id icon;\n    Type type;\n"
             "    const Option *options;\n    uint8_t count;\n    int16_t initial;  // (a choice / toggle: its option's index; a slider: the value)\n"
             "    When when;\n    Str group;  // (a group header above it: S_nil for none)\n    Str help;\n"
             "    bool full;  // (across both columns)\n    bool preview_only;\n    int16_t min, max;\n    uint8_t segments;\n"
             "    Fid show_field;\n    uint32_t show_mask;\n    uint8_t decimals;\n    const char *unit;\n"
             "    Bind bind;\n    uint8_t step;  // (a slider's step)\n    bool restart;  // (takes effect at the next start)\n};")
    for i, f in enumerate(menu["fields"]):
        if f["options"]:
            L.append("inline constexpr Option kOpt_%s[] = {" % re.sub(r"\W", "_", f["id"]))
            for o in f["options"]:
                L.append("    {%s, %s, %s}," % (c_str(o["id"]), names[o["key"]], c_str(o["badge"]) if o.get("badge") else "nullptr"))
            L.append("};")
    L.append("inline constexpr Field kFields[F_count] = {")
    for f in menu["fields"]:
        fid = re.sub(r"\W", "_", f["id"])
        icon = f["icon"] if f["icon"] in SPRITES else "List"
        if f["type"] in ("choice", "toggle"):
            init = [o["id"] for o in f["options"]].index(f["initial"])
        elif f["type"] == "slider":
            init = int(f["initial"])
        else:
            init = 0
        bind = f.get("bind")
        if bind is not None and bind not in BINDS:
            sys.exit("%s: unknown bind: %s" % (f["id"], bind))
        when = {"enabled": "When::Enabled", "fixed": "When::Fixed"}.get(f.get("when"), "When::Always")
        show_field, show_mask = "F_count", 0
        if rule := f.get("showIf"):
            target = fields.get(rule.get("field"))
            options = [o["id"] for o in target["options"]] if target else []
            active = rule.get("options", [])
            if (not target or target == f or target["type"] not in ("choice", "toggle")
                    or not active or any(o not in options or options.index(o) >= 32 for o in active)):
                sys.exit("%s: invalid showIf" % f["id"])
            show_field = "F_" + re.sub(r"\W", "_", target["id"])
            for option in active:
                show_mask |= 1 << options.index(option)
        decimals, unit = f.get("decimals", 0), f.get("unit", "%")
        if not isinstance(decimals, int) or not 0 <= decimals <= 3 or not isinstance(unit, str):
            sys.exit("%s: invalid slider decimals or unit" % f["id"])
        ftype = "Secret" if (f["type"] == "text" and f.get("secret")) else TYPES[f["type"]]
        L.append("    {%s, T_%s, %s, Id::%s, Type::%s, %s, %d, %d, %s, %s, %s, %s, %s, %d, %d, %d, %s, %du, %d, %s, %s, %d, %s}," % (
            c_str(f["id"]), f["page"], names[f["label"]], icon, ftype,
            ("kOpt_" + fid) if f["options"] else "nullptr", len(f["options"]), init, when,
            names[f["group"]] if f.get("group") else "S_nil", names[f["help"]] if f.get("help") else "S_nil",
            "true" if f["id"] in FULL else "false", "true" if f.get("previewOnly") else "false",
            int(f.get("min", 0)), int(f.get("max", 100)), int(f.get("segments", 0)),
            show_field, show_mask, decimals, c_str(unit),
            "B_" + bind if bind else "B_none", int(f.get("step", 1)), "true" if f.get("restart") else "false"))
    L.append("};\n")
    L.append("struct Series { const char *id; Str key; };")
    L.append("inline constexpr Series kSeries[] = {" + ", ".join("{%s, %s}" % (c_str(s["id"]), names[s["key"]]) for s in ami["series"]) + "};")
    L.append("struct Figure { const char *id; const char *name; const char *series; int8_t art; };  // (art: the picture's cell, -1 none)")
    L.append("inline constexpr Figure kFigures[] = {")
    for g in ami["figures"]:
        L.append("    {%s, %s, %s, %d}," % (c_str(g["id"]), c_str(g["name"]), c_str(g["series"]), -1 if g["art"] is None else g["art"]))
    L.append("};")
    L.append("constexpr int kFigureCell = %d, kFigureCells = %d;  // (the picture: cells of kFigureCell, side by side)" % (CELL, ami["columns"]))
    L.append("\n}  // namespace data\n}  // namespace menu_ps5")
    inc.write_text("\n".join(L) + "\n", encoding="utf-8", newline="\n")

    w, h, px = png_rgba(src / ami["image"])
    cells = ami["columns"]
    size = w // cells
    assert size == h, "square cells"
    reduced = [reduce_cell(w, px, i * size, size, CELL) for i in range(cells)]
    out = bytearray(CELL * cells * CELL * 4)
    for y in range(CELL):
        for i in range(cells):
            out[(y * CELL * cells + i * CELL) * 4:(y * CELL * cells + (i + 1) * CELL) * 4] = reduced[i][y * CELL * 4:(y + 1) * CELL * 4]
    rgba_out.write_bytes(out)
    print("%s: %d strings, %d fields, %d figures; %s: %d x %d RGBA" % (inc, len(keys), len(menu["fields"]),
                                                                      len(ami["figures"]), rgba_out, CELL * cells, CELL))


if __name__ == "__main__":
    main()
