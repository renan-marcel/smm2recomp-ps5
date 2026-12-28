#!/usr/bin/env bash
# gen_smm1_mods.exe, what makes the SMM1 (Wii U) mods' files in the native Windows build (ps5/windows/build.py runs it
# from the pack's bin/). Nothing of a game goes in.
#
#   ps5/windows/make_smm1_tool.sh [PACK_DIR]      (default: <checkout>/builder/ps5)
#
# Runs in Git Bash or on Linux. Again whenever one of its sources changes: build.py says so (it asks the program for
# --id and compares it with the sources: tools/gen_smm1_mods.c and what the Makefile's SMM1_SRC lists).
#   ZIG    zig (default: build/zig/zig, fetched when it isn't there)
set -euo pipefail
cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.."
pack=${1:-../builder/ps5}
[[ -d $pack/bin ]] || { echo "make_smm1_tool.sh: no pack in $pack" >&2; exit 2; }
if [[ -z ${ZIG:-} ]]; then
    ls build/zig/zig build/zig/zig.exe > /dev/null 2>&1 || bash tools/fetch_zig.sh
    ZIG=build/zig/zig
fi
list=(tools/gen_smm1_mods.c $(tr -d '\r' < Makefile | sed -n '/^SMM1_SRC :=/,/[^\\]$/p' | tr -d '\\' | sed 's/^SMM1_SRC := //'))
# (build.py computes the same: each file's name and contents, with \n line ends)
id=$(for f in "${list[@]}"; do printf '%s\n' "$f"; tr -d '\r' < "$f"; done | sha256sum | cut -c1-16)
work=build/smm1-tool
mkdir -p "$work"
printf '1 24 "../../runtime/platform/windows.manifest"\n' > "$work/utf8.rc"  # (paths are UTF-8, as in the game's own exe)
"$ZIG" rc "$work/utf8.rc" "$work/utf8.res" > /dev/null
"$ZIG" cc -target x86_64-windows-gnu -std=gnu11 -O2 -w -s -D_FILE_OFFSET_BITS=64 "-DSOURCES_ID=\"$id\"" -Iruntime -Iruntime/nvn \
    -Igames/smm2/mods -o "$work/gen_smm1_mods.exe" "${list[@]}" runtime/zstd_lib.c "$work/utf8.res" -lm
cp "$work/gen_smm1_mods.exe" "$pack/bin/"
cp third_party/zstd/LICENSE "$pack/licenses/zstd-LICENSE.txt"
echo "gen_smm1_mods.exe: $id"
