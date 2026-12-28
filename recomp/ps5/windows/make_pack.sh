#!/usr/bin/env bash
# The PS5 dependency pack of the native Windows build (ps5/windows/build.py): everything that build cannot make by
# itself, taken from a finished Linux build (ps5/build_smm2.sh or ps5/link_title.sh has produced the title there).
#
#   ps5/windows/make_pack.sh OUT_DIR            (OUT_DIR: <checkout>/builder/ps5 on the Windows disk)
#
# Run it on Linux (Docker, WSL2) and only when a pin changes: PS5_PayloadSDK, PS5_Vulkan, PS5_Mesa, SDL, shaderc.
# No game file, key or generated code goes in. Needs 7z (Debian: 7zip) and curl; zig builds hactool.exe.
#
#   SMM2_TEMPLATE   the title template checkout (default: beside this repository), built
#   PS5_VULKAN      the PS5_Vulkan checkout (default: the submodule)
#   ZIG             zig (default: build/zig/zig)
#   PS5_CLANG       the clang whose compiler-rt builtins the title links (default: clang)
set -euo pipefail

out=${1:?usage: make_pack.sh OUT_DIR}
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.." && pwd)
template=$(cd -- "${SMM2_TEMPLATE:-$root/../../SMM2-Template-smm2}" && pwd)
vulkan=$(cd -- "${PS5_VULKAN:-$root/ps5/deps/PS5_Vulkan}" && pwd)
sdk=${PS5_PAYLOAD_SDK:-$root/.local/ps5-deps/ps5-payload-sdk}
title="$template/dist/SMMP20001"
export PS5_CLANG=${PS5_CLANG:-$(command -v clang)}

# GNU make and BusyBox's sh for the Makefile's rules: skeeto/w64devkit, pinned
W64_VER=2.12.1
W64_SHA=4b83a2d99084cd47a63d7845cfcf6cb21423a2b941ef59f7b17d152d82e3333a

for file in "$sdk/.ps5-sdk-revision" "$title/licenses/components.json" "$vulkan/runtime/libc.prx" \
        "$root/work/ps5/radv-release/PROVENANCE.txt" "$root/work/ps5/sdl/lib/libSDL3.a" \
        "$root/work/ps5/shaderc-build/libshaderc/libshaderc_combined.a" "$root/.local/deps/volk/volk.h"; do
    [[ -e $file ]] || { echo "make_pack.sh: missing $file: finish a Linux build first" >&2; exit 2; }
done
command -v 7z > /dev/null || { echo "make_pack.sh: 7z is missing (Debian: apt-get install 7zip)" >&2; exit 2; }

stage=$(mktemp -d)
trap 'rm -rf -- "$stage"' EXIT
p="$stage/pack"
mkdir -p "$p"/{bin,sdk,vulkan,radv,sdl,shaderc,rt,notices,licenses} "$p/deps/shaderc/third_party"

echo '==> libraries and headers'
cp -aL "$sdk/target" "$sdk/ldscripts" "$sdk/.ps5-sdk-revision" "$p/sdk/"
for dir in tooling vendor tools runtime; do cp -aL "$vulkan/$dir" "$p/vulkan/"; done
cp "$vulkan/LICENSE" "$p/vulkan/"
cp -aL "$root/work/ps5/radv-release/." "$p/radv/"
cp -aL "$root/work/ps5/sdl/." "$p/sdl/"
cp "$root/work/ps5/shaderc-build/libshaderc/libshaderc_combined.a" "$p/shaderc/"
cp "$("$PS5_CLANG" --print-resource-dir)/lib/linux/libclang_rt.builtins-x86_64.a" "$p/rt/"
# (sources and headers the Makefile reads in .local/deps; of shaderc only what the runtime includes)
(cd "$root/.local/deps" && tar -ch --exclude=.git volk VulkanMemoryAllocator framegen shaderc/LICENSE shaderc/libshaderc/include \
    shaderc/third_party/glslang/LICENSE.txt shaderc/third_party/spirv-tools/include shaderc/third_party/spirv-tools/LICENSE \
    shaderc/third_party/spirv-headers/include shaderc/third_party/spirv-headers/LICENSE \
    $(cd "$root/.local/deps" && find shaderc/third_party/glslang -name '*.h')) | tar -x -C "$p/deps"
cp -a "$title/LEGAL.txt" "$title/licenses" "$p/notices/"
# (the assets, made: their generator needs Pillow and the network. build.py compares assets.json with the template's)
cp -a "$title/assets" "$p/"
cp "$template/ps5/assets.json" "$p/"

echo '==> link recipe'
# PS5_Vulkan's own recipe, evaluated here: the wraps and the libc names bound to the platform layer
# shellcheck source=/dev/null
source "$vulkan/tools/radv-link.sh"
radv_link_recipe "$vulkan" "$sdk" "$root/work/ps5/radv-release/lib/libvulkan_radeon.ps5.a"
printf '%s\n' "${radv_link_flags[@]}" | grep -E '^--(wrap|defsym)=' > "$p/link-flags.txt"
grep -q '^--defsym=localeconv=ps5_localeconv$' "$p/link-flags.txt" || echo '--defsym=localeconv=ps5_localeconv' >> "$p/link-flags.txt"

echo '==> hactool.exe'
(cd "$root" && bash tools/build_hactool.sh windows-x86_64)
cp "$root/build/hactool-windows-x86_64/hactool.exe" "$p/bin/"
cp "$root/build/hactool-windows-x86_64/LICENSE.txt" "$p/licenses/hactool-LICENSE.txt"
cp "$root/build/hactool-windows-x86_64/mbedtls-LICENSE.txt" "$p/licenses/hactool-mbedtls-LICENSE.txt"

echo '==> gen_smm1_mods.exe'
bash "$root/ps5/windows/make_smm1_tool.sh" "$p"

echo '==> make.exe and sh.exe'
mkdir -p "$root/build/dl"
dl="$root/build/dl/w64devkit-x64-$W64_VER.7z.exe"
[[ -f $dl ]] || curl -fsSL --proto '=https' -o "$dl" \
    "https://github.com/skeeto/w64devkit/releases/download/v$W64_VER/w64devkit-x64-$W64_VER.7z.exe"
echo "$W64_SHA  $dl" | sha256sum --check --quiet
7z x -y -o"$stage/w64" "$dl" > /dev/null
for tool in make busybox sh mkdir rm mv cp cat tr sed cut find uname touch echo printf sha256sum; do
    cp "$stage/w64/w64devkit/bin/$tool.exe" "$p/bin/"
done
cp "$stage/w64/w64devkit/COPYING.MinGW-w64-runtime.txt" "$p/licenses/" 2> /dev/null || true
echo "GNU make (GPL-3.0-or-later) and BusyBox (GPL-2.0) from https://github.com/skeeto/w64devkit v$W64_VER; source: source.tar of that release." \
    > "$p/licenses/w64devkit-SOURCE.txt"

echo '==> manifest'
python3 - "$p" "$vulkan" "$W64_VER" <<'PY'
import hashlib, json, re, subprocess, sys
from pathlib import Path
p, vulkan, w64 = Path(sys.argv[1]), sys.argv[2], sys.argv[3]
def git(repo): return subprocess.run(["git", "-C", repo, "rev-parse", "HEAD"], capture_output=True, text=True).stdout.strip()
files = {f.relative_to(p).as_posix(): f.stat().st_size for f in sorted(p.rglob("*")) if f.is_file()}
key = [f for f in files if f.endswith((".a", ".exe", ".so", ".prx", "link-flags.txt"))]
m = dict(format=1, sdk=(p / "sdk/.ps5-sdk-revision").read_text().strip(), vulkan=git(vulkan),
         mesa=re.search(r"^revision: (\w+)", (p / "radv/PROVENANCE.txt").read_text(), re.M).group(1), w64devkit=w64,
         sha256={f: hashlib.sha256((p / f).read_bytes()).hexdigest() for f in key}, files=files)
(p / "PACK.json").write_text(json.dumps(m, indent=1) + "\n")
print(f'{len(files)} files, {sum(files.values()) / 1e6:.0f} MB; SDK {m["sdk"][:7]}, PS5_Vulkan {m["vulkan"][:7]}, PS5_Mesa {m["mesa"][:7]}')
PY

echo "==> $out"
mkdir -p "$out"
[[ -z $(ls -A "$out") || -f $out/PACK.json ]] || { echo "make_pack.sh: $out is not empty and is not a pack" >&2; exit 2; }
find "$out" -mindepth 1 -maxdepth 1 -exec rm -rf -- {} +
cp -r --no-preserve=mode,ownership "$p/." "$out/"
echo 'Pack ready'
