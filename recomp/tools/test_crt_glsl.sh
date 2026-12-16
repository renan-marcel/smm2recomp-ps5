#!/usr/bin/env bash
# From recomp/. With an output directory, keep the SPIR-V for test_crt_gpu.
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
#include <string.h>
#include "nvn/vulkan/crt_glsl.h"
int main(int argc, char **argv) {
    if (argc != 2) return 1;
    const char *name = argv[1];
    const char *source = !strcmp(name, "lottes") ? k_crt_lottes
                       : !strcmp(name, "hyllian") ? k_crt_hyllian
                       : !strcmp(name, "zfast") ? k_crt_zfast
                       : !strcmp(name, "scanlines") ? k_crt_scanlines : NULL;
    if (!source) return 1;
    fputs(source, stdout);
    return ferror(stdout) != 0;
}
C
cc -std=c11 -Iruntime "$out/dump.c" -o "$out/dump"
cat > "$out/post.vert" <<'GLSL'
#version 450
void main() {
    vec2 p = vec2((gl_VertexIndex << 1) & 2, gl_VertexIndex & 2);
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}
GLSL
for profile in lottes hyllian zfast scanlines; do
    "$out/dump" "$profile" > "$out/crt_$profile.frag"
done
for name in post.vert crt_{lottes,hyllian,zfast,scanlines}.frag; do
    glslangValidator -V --target-env vulkan1.3 -o "$out/$name.spv" "$out/$name"
    spirv-val --target-env vulkan1.3 "$out/$name.spv"
done
echo "all passed"
