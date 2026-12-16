#!/usr/bin/env bash
# The scaling filter's shader (runtime/nvn/vulkan/scale_glsl.h k_scale_frag): compiled by glslangValidator for Vulkan
# 1.3 and checked by spirv-val, as the runtime's shaderc compiles it. WSL / Linux, from recomp/:
#   bash tools/test_scale_glsl.sh
set -u
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
cat > "$T/dump.c" <<'C'
#include <stdio.h>
#include "nvn/vulkan/scale_glsl.h"
int main(void) { fputs(k_scale_frag, stdout); return 0; }
C
if ! cc -std=gnu11 -Iruntime "$T/dump.c" -o "$T/dump" 2>"$T/cc.log"; then cat "$T/cc.log"; echo "scale glsl: FAILED (no source)"; exit 1; fi
"$T/dump" > "$T/scale.frag"
if ! glslangValidator -V -S frag --target-env vulkan1.3 -o "$T/scale.spv" "$T/scale.frag" > "$T/glslang.log" 2>&1; then
    cat "$T/glslang.log"; echo "scale glsl: FAILED (glslang)"; exit 1
fi
if ! spirv-val --target-env vulkan1.3 "$T/scale.spv"; then echo "scale glsl: FAILED (spirv-val)"; exit 1; fi
echo "scale glsl: all passed"
