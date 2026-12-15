#!/usr/bin/env bash
set -euo pipefail

root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
vulkan=${PS5_VULKAN:-$root/ps5/deps/PS5_Vulkan}
sdk=${PS5_PAYLOAD_SDK:-$root/.local/ps5-deps/ps5-payload-sdk}
source=${SDL3_SOURCE:-$root/.local/deps/sdl3/SDL3-3.4.14}
build=${SDL3_BUILD:-$root/work/ps5/sdl-build-freebsd}
install=${SDL3_INSTALL:-$root/work/ps5/sdl}

[[ -x "$sdk/bin/prospero-lld" ]] || { echo "missing PS5_PayloadSDK at $sdk" >&2; exit 2; }
[[ -x "$vulkan/tooling/prospero-clang18" ]] || { echo "missing PS5_Vulkan at $vulkan" >&2; exit 2; }
[[ -f "$source/CMakeLists.txt" ]] || { echo "missing SDL3 source at $source" >&2; exit 2; }

export PS5_PAYLOAD_SDK="$sdk" PS5_VULKAN="$vulkan"
chmod +x "$vulkan/tooling/prospero-clang18"
python3 "$root/ps5/prepare_sdl.py" "$source"
cmake -S "$root/ps5/sdl" -B "$build" -G Ninja \
    -DCMAKE_TOOLCHAIN_FILE="$root/ps5/sdl/toolchain.cmake" \
    -DFETCHCONTENT_SOURCE_DIR_SDL3="$source" \
    -DCMAKE_BUILD_TYPE=Release -DSMM2_PS5=ON \
    -DCMAKE_C_COMPILER_LAUNCHER= -DCMAKE_CXX_COMPILER_LAUNCHER=
cmake --build "$build" --target SDL3-static --parallel "${BUILD_JOBS:-4}"
mkdir -p "$install/lib" "$install/include"
archive=$(find "$build" -type f -name libSDL3.a -print -quit)
[[ -n "$archive" ]] || { echo "SDL3 static archive was not produced" >&2; exit 2; }
cp "$archive" "$install/lib/"
cp -a "$source/include/SDL3" "$install/include/"
