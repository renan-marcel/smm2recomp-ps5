#!/usr/bin/env bash
# The scaling filter's shader on the PC's GPU against the CPU reference (tools/test_scale_gpu.cpp). Git Bash on Windows,
# from recomp/: the SPIR-V by glslangValidator in WSL (k_scale_frag; post.vert as shaders.c serves it), the test by clang.
set -u
mkdir -p build/scale_gpu
MSYS_NO_PATHCONV=1 wsl -e bash -c 'cd /mnt/c/Dev/smm2recomp/recomp && T=build/scale_gpu &&
  printf "#include <stdio.h>\n#include \"nvn/vulkan/scale_glsl.h\"\nint main(void){fputs(k_scale_frag,stdout);return 0;}\n" > $T/dump.c &&
  cc -Iruntime $T/dump.c -o $T/dump && $T/dump > $T/scale.frag &&
  printf "#version 450\nvoid main() {\n  vec2 p = vec2((gl_VertexIndex << 1) & 2, gl_VertexIndex & 2);\n  gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);\n}\n" > $T/post.vert &&
  glslangValidator -V --target-env vulkan1.3 -o $T/post.vert.spv $T/post.vert > /dev/null &&
  glslangValidator -V --target-env vulkan1.3 -o $T/scale.frag.spv $T/scale.frag > /dev/null' 2>&1 | tr -d '\0' | grep -av "w s l"
[ -f build/scale_gpu/scale.frag.spv ] || { echo "scale gpu: FAILED (SPIR-V)"; exit 1; }
export PATH="/c/Program Files/LLVM/bin:$PATH"
INC="-I.local/ps5-build-20261208/radv-release/include -I.local/deps/volk"
[ -f build/volk_host.o ] || clang -O1 -w $INC -c .local/deps/volk/volk.c -o build/volk_host.o || exit 1
clang -O1 -w -Iruntime -c runtime/nvn/scale_filter.c -o build/scale_filter_host.o &&
clang++ -std=c++20 -O2 -w $INC -Itools -Iruntime/nvn -Iruntime tools/test_scale_gpu.cpp build/scale_filter_host.o build/volk_host.o \
    -o build/test_scale_gpu.exe > build/scale_gpu/build.log 2>&1 || { tail -20 build/scale_gpu/build.log; echo "scale gpu: FAILED (build)"; exit 1; }
build/test_scale_gpu.exe build/scale_gpu/post.vert.spv build/scale_gpu/scale.frag.spv
