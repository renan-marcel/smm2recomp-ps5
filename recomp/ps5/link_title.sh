#!/usr/bin/env bash
set -euo pipefail

root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
sdk=${PS5_PAYLOAD_SDK:-$root/.local/ps5-deps/ps5-payload-sdk}
vulkan=${PS5_VULKAN:-$root/ps5/deps/PS5_Vulkan}
radv=${RADV_ARCHIVE:-$root/work/ps5/radv-release/lib/libvulkan_radeon.ps5.a}
shaderc=${SHADERC_ARCHIVE:-$root/work/ps5/shaderc-build/libshaderc/libshaderc_combined.a}
sdl=${SDL_ARCHIVE:-$root/work/ps5/sdl/lib/libSDL3.a}
game=${GAME_ARCHIVE:-$root/work/ps5/smm2-game/libsmm2game.ps5.a}
native_tool=${PS5_NATIVE_TOOL:-$vulkan/build/host/ps5-native-tool}
runtime="$root/work/ps5/runtime"
work="$root/work/ps5/title"
title_id=PPSA99015

for file in "$sdk/bin/prospero-lld" "$sdk/target/lib/libps5platform.a" "$radv" "$shaderc" "$sdl" "$game" "$native_tool"; do
    [[ -f $file ]] || { echo "missing build input: $file" >&2; exit 2; }
done
[[ -f "$root/work/private/smm2/extracted/exefs/main" ]] || { echo "missing extracted SMM2 exefs" >&2; exit 2; }
[[ -d "$root/work/private/smm2/extracted/romfs" ]] || { echo "missing extracted SMM2 romfs" >&2; exit 2; }

export PS5_PAYLOAD_SDK="$sdk" PS5_VULKAN="$vulkan"
mkdir -p "$work/obj" "$work/stubs" "$work/gen"
make -C "$root" -j"${BUILD_JOBS:-4}" TARGET=ps5-x86_64 GAME=smm2 GUEST_ORIGIN=0x1000000000 \
    DEPS=work/ps5/sdl ps5-runtime-objects
python3 "$root/ps5/make_icon.py"

cc() { "$vulkan/tooling/prospero-clang18" "$@"; }
cc -std=c++20 -O2 -fno-exceptions -fno-rtti -ffunction-sections -fdata-sections \
    -fno-omit-frame-pointer -c "$vulkan/tooling/native/app_crt.cpp" -o "$work/obj/app_crt.o"

stub() {
    local library=$1 source=$2
    cc -std=c11 -O2 -fPIC -ffunction-sections -fdata-sections -c "$vulkan/$source" -o "$work/obj/${library}_stub.o"
    "$sdk/bin/prospero-lld" --shared -soname "${library}.prx" \
        -o "$work/stubs/${library}.so" "$work/obj/${library}_stub.o"
}
stub libSceAgc vendor/ps5/sdk/stubs/agc_canary_link_stub.c
stub libSceAgcDriver vendor/ps5/sdk/stubs/agc_driver_canary_link_stub.c

source "$vulkan/tools/radv-link.sh"
radv_link_recipe "$vulkan" "$sdk" "$radv"
cat > "$work/obj/ps5-local.map" <<'EOF'
{
    local:
        wcslcpy;
        wcslcat;
        wcsnlen;
};
EOF
mapfile -t objects < <(find "$runtime/rt" "$runtime/imgui" "$runtime/mbedtls" -type f -name '*.o' -print | sort)
(( ${#objects[@]} > 0 )) || { echo "PS5 runtime objects were not compiled" >&2; exit 2; }

"$sdk/bin/prospero-lld" "${radv_linker_script[@]}" --eh-frame-hdr \
    "${radv_link_flags[@]}" --version-script "$vulkan/tooling/native/app-symbols.map" \
    --version-script "$work/obj/ps5-local.map" \
    --exclude-libs=ALL --gc-sections -e _start -o "$work/smm2-ps5.elf" \
    "$work/obj/app_crt.o" "${objects[@]}" "$game" "$sdl" "$shaderc" \
    "$work/stubs/libSceAgc.so" "$work/stubs/libSceAgcDriver.so" \
    "${radv_link_inputs[@]}" --as-needed "$sdk"/target/lib/*.so

"$native_tool" link --in "$work/smm2-ps5.elf" --out "$work/eboot.elf" \
    --stub-dir "$sdk/target/lib" --stub "$work/stubs/libSceAgc.so" \
    --stub "$work/stubs/libSceAgcDriver.so" --module-sdk 0x02000009 \
    --companion-sdk 0x08050001 --file-name eboot.elf

app="$root/work/ps5/dist/$title_id"
rm -rf -- "$app"
mkdir -p "$app/sce_sys" "$app/sce_module"
"$native_tool" self --sign --in "$work/eboot.elf" --out "$app/eboot.bin" --magic 0x1D3D154F
cp "$root/ps5/sce_sys/param.json" "$app/sce_sys/param.json"
cp "$root/work/ps5/title/icon0.png" "$app/sce_sys/icon0.png"
cp "$vulkan/sce_sys/pic0.dds" "$app/sce_sys/pic0.dds"
cp "$vulkan/sce_sys/pic1.dds" "$app/sce_sys/pic1.dds"
(cd "$vulkan/runtime" && sha256sum --check --strict --quiet libc.prx.sha256)
cp "$vulkan/runtime/libc.prx" "$app/sce_module/libc.prx"
mkdir -p "$app/licenses"
cp "$root/runtime/nvn/vulkan/crt/NOTICE" "$app/licenses/CRT-NOTICE.txt"
cp "$root/../LICENSE" "$app/licenses/GPL-3.0.txt"
cp -aL "$root/work/private/smm2/extracted" "$app/extracted"
"$native_tool" self --inspect --file "$app/eboot.bin" > "$work/eboot-inspect.txt"
"$native_tool" self --inspect --file "$app/sce_module/libc.prx" > /dev/null
printf 'Built %s (%s bytes)\n' "$app/eboot.bin" "$(stat -c %s "$app/eboot.bin")"
