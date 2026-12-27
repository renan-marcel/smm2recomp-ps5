#!/usr/bin/env bash
# Link, sign and package the PS5 title into work/ps5/dist/SMMP20001.
#
# The title is the SMM2 template's (its ps5/CMakeLists.txt): it has the entry point, the host stubs and the list of
# runtime objects a PS5 title takes - runtime/ui/ps5_presenter.mm in place of the PC's menu.mm, launcher and settings
# window. Linking every object of ps5-runtime-objects instead defines the menu twice.
#
#   SMM2_TEMPLATE          the template checkout (default: ~/SMM2-Template-smm2, else the one beside this repository)
#   PS5_PAYLOAD_SDK_FORK   the PS5_PayloadSDK git checkout the template exports its own pinned SDK from
#   PS5_MESA_FORK          the PS5_Mesa git checkout, for the licence notices (default: beside the template)
set -euo pipefail

root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
sdk=${PS5_PAYLOAD_SDK:-$root/.local/ps5-deps/ps5-payload-sdk}
vulkan=${PS5_VULKAN:-$root/ps5/deps/PS5_Vulkan}
radv=${RADV_ARCHIVE:-$root/work/ps5/radv-release/lib/libvulkan_radeon.ps5.a}
shaderc=${SHADERC_ARCHIVE:-$root/work/ps5/shaderc-build/libshaderc/libshaderc_combined.a}
sdl=${SDL_ARCHIVE:-$root/work/ps5/sdl/lib/libSDL3.a}
game=${GAME_ARCHIVE:-$root/work/ps5/smm2-game/libsmm2game.ps5.a}
native_tool="$vulkan/build/host/ps5-native-tool"
data="$root/work/private/smm2"
work="$root/work/ps5/title"
title_id=SMMP20001

template=${SMM2_TEMPLATE:-}
if [[ -z $template ]]; then
    for template in "$HOME/SMM2-Template-smm2" "$root/../../SMM2-Template-smm2"; do
        [[ -f $template/ps5/tools/build.sh ]] && break
    done
fi
[[ -f $template/ps5/tools/build.sh ]] || { echo "missing the SMM2 title template: set SMM2_TEMPLATE to its checkout" >&2; exit 2; }
template=$(cd -- "$template" && pwd)

for file in "$sdk/bin/prospero-lld" "$radv" "$shaderc" "$sdl" "$game" "$native_tool"; do
    [[ -f $file ]] || { echo "missing build input: $file" >&2; exit 2; }
done
[[ -f "$data/extracted/exefs/main" ]] || { echo "missing extracted SMM2 exefs" >&2; exit 2; }
[[ -d "$data/extracted/romfs" ]] || { echo "missing extracted SMM2 romfs" >&2; exit 2; }

mkdir -p "$work"
PS5_PAYLOAD_SDK="$sdk" PS5_VULKAN="$vulkan" make -C "$root" -j"${BUILD_JOBS:-4}" TARGET=ps5-x86_64 GAME=smm2 \
    GUEST_ORIGIN=0x1000000000 DEPS=work/ps5/sdl ps5-runtime-objects

fork=${PS5_PAYLOAD_SDK_FORK:-$root/.local/projects/PS5_PayloadSDK}
[[ -e $fork/.git ]] && export PS5_PAYLOAD_SDK_FORK="$fork"  # (else the template's default: beside its checkout)
# (the ExeFS / RomFS are copied below, straight into the package: not through the template's dist as well)
env -u SMM2_EXEFS_DIR -u SMM2_ROMFS_DIR -u PS5_PAYLOAD_SDK \
    PS5_VULKAN_DIR="$vulkan" RADV_ARCHIVE="$radv" SMM2_GAME_ARCHIVE="$game" SMM2_RUNTIME_DIR="$root/runtime" \
    SMM2_RUNTIME_OBJECT_DIR="$root/work/ps5/runtime" SMM2_RUNTIME_EXTRA_LIBS="$sdl;$shaderc" \
    bash "$template/ps5/tools/build.sh"

app="$root/work/ps5/dist/$title_id"
rm -rf -- "$app"
mkdir -p "$app/licenses"
for item in eboot.bin LEGAL.txt licenses assets shaders sce_sys sce_module; do
    cp -a "$template/dist/$title_id/$item" "$app/"
done
cp "$root/runtime/nvn/vulkan/crt/NOTICE" "$app/licenses/CRT-NOTICE.txt"
cp "$root/../LICENSE" "$app/licenses/GPL-3.0.txt"
cp -aL "$data/extracted" "$app/extracted"
# The console's shared fonts and system data (games/smm2/sysdata.py --data work/private/smm2/sysroot, from the firmware)
for item in fonts sysdata; do
    if [[ -d $data/sysroot/$item ]]; then cp -a "$data/sysroot/$item" "$app/"
    else echo "warning: no $item in the package (the game stops without them): run games/smm2/sysdata.py --data $data/sysroot" >&2; fi
done
# The startup splash (runtime/splash.h: assets/splash under the data root), from the originals, unchanged
mkdir -p "$app/assets/splash"
cp "$root/../docs/Splashscreen/logo.png" "$app/assets/splash/logo.png"
cp "$root/../docs/Splashscreen/splash.wav.wav" "$app/assets/splash/splash.wav"
# MihawkGen's network (runtime/nvn/vulkan/fg_mihawkgen.cpp reads /app0/framegen/network.fgw)
network="$root/.local/deps/framegen/PS5_MihawkGen/framegen/models/network.fgw"
if [[ -f $network ]]; then mkdir -p "$app/framegen"; cp "$network" "$app/framegen/"; fi

"$native_tool" self --inspect --file "$app/eboot.bin" > "$work/eboot-inspect.txt"
"$native_tool" self --inspect --file "$app/sce_module/libc.prx" > /dev/null
printf 'Built %s (%s bytes)\n' "$app/eboot.bin" "$(stat -c %s "$app/eboot.bin")"
