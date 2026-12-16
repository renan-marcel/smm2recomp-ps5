#!/usr/bin/env bash
# Git Bash on Windows, from recomp/, with clang and the repo's Vulkan dependencies: hdr_compose.frag against hdr.c.
set -euo pipefail
out=build/hdr_gpu
mkdir -p "$out"
MSYS_NO_PATHCONV=1 wsl -e bash tools/test_hdr_glsl.sh "$out"
export PATH="/c/Program Files/LLVM/bin:$PATH"
inc=(-I.local/ps5-build-20261208/radv-release/include -I.local/deps/volk)
clang -O2 "${inc[@]}" -c .local/deps/volk/volk.c -o "$out/volk.o"
clang -O2 -Iruntime -c runtime/nvn/hdr.c -o "$out/hdr.o"
clang++ -std=c++20 -O2 "${inc[@]}" -Iruntime tools/test_hdr_gpu.cpp "$out/hdr.o" "$out/volk.o" -o "$out/test_hdr_gpu.exe"
"$out/test_hdr_gpu.exe" "$out/post.vert.spv" "$out/hdr_compose.frag.spv"
