#!/usr/bin/env bash
# Git Bash on Windows, from recomp/, with clang and the repo's Vulkan dependencies.
set -euo pipefail
out=build/crt_gpu
mkdir -p "$out"
MSYS_NO_PATHCONV=1 wsl -e bash tools/test_crt_glsl.sh "$out"
export PATH="/c/Program Files/LLVM/bin:$PATH"
inc=(-I.local/ps5-build-20261208/radv-release/include -I.local/deps/volk)
clang -O2 "${inc[@]}" -c .local/deps/volk/volk.c -o "$out/volk.o"
clang -O2 -Iruntime -c runtime/nvn/crt_params.c -o "$out/crt_params.o"
clang++ -std=c++20 -O2 "${inc[@]}" -Iruntime tools/test_crt_gpu.cpp "$out/crt_params.o" "$out/volk.o" -o "$out/test_crt_gpu.exe"
"$out/test_crt_gpu.exe" "$out/post.vert.spv" "$out/crt_lottes.frag.spv" "$out/crt_hyllian.frag.spv" "$out/crt_zfast.frag.spv" "$out/crt_scanlines.frag.spv"
