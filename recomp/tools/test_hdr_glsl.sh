#!/usr/bin/env bash
# From recomp/, in WSL: hdr_compose.frag (runtime/nvn/vulkan/hdr_glsl.h) through glslangValidator and spirv-val for
# Vulkan 1.3. With an output directory, keep the SPIR-V for test_hdr_gpu.
set -euo pipefail
if [[ $# == 0 ]]; then
    out=$(mktemp -d)
    trap 'rm -rf "$out"' EXIT
else
    out=$1
    mkdir -p "$out"
fi
cat > "$out/dump.c" <<'C'
#include <stdio.h>
#include "nvn/vulkan/hdr_glsl.h"
int main(void) { fputs(k_hdr_compose_frag, stdout); return ferror(stdout) != 0; }
C
cc -std=c11 -Iruntime "$out/dump.c" -o "$out/dump"
"$out/dump" > "$out/hdr_compose.frag"
cat > "$out/post.vert" <<'GLSL'
#version 450
void main() {
    vec2 p = vec2((gl_VertexIndex << 1) & 2, gl_VertexIndex & 2);
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}
GLSL
for name in post.vert hdr_compose.frag; do
    glslangValidator -V --target-env vulkan1.3 -o "$out/$name.spv" "$out/$name"
    spirv-val --target-env vulkan1.3 "$out/$name.spv"
done
echo "all passed"
