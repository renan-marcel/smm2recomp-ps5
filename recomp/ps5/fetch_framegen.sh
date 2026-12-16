#!/usr/bin/env bash
# The external frame generators (plan docs/superpowers/plans/2026-12-16-ps5-framegen.md), at fixed revisions, into
# .local/deps/framegen/ (ignored). The build compiles each one that is here (Makefile SMM2_FG_*); without them the
# title builds with the built-in generator only.
#
#   bash ps5/fetch_framegen.sh        (run from recomp/, in WSL or Git Bash; WSL for the MihawkGen shaders)
#
# Offline: a checkout already there at the right revision is used as is. A checkout at another revision stops the
# script (nothing is moved or reset: look at it first).
#   PS5_MihawkGen  GPL-3.0-or-later   https://github.com/mihawk-99/PS5_MihawkGen   c57232a9f16bcb6df5fe07c9bb631518f2b1cc0e
#   ZeroFG 1.3.0   Apache-2.0 (or GPL-2.0-or-later) https://github.com/ZeroFGLabs/ZeroFG  1e4b887c535d68d94051a9603026d04f60994e0b
set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
dir=$root/.local/deps/framegen
mkdir -p "$dir"

fetch() {  # name url revision
    local name=$1 url=$2 rev=$3 at=$dir/$1
    if [[ ! -d $at/.git ]]; then
        git clone -q --filter=blob:none "$url" "$at"
    fi
    if [[ $(git -C "$at" rev-parse HEAD) != "$rev" ]]; then
        git -C "$at" cat-file -e "$rev^{commit}" 2>/dev/null || git -C "$at" fetch -q origin
        if [[ -n $(git -C "$at" status --porcelain --untracked-files=no) ]]; then
            echo "$at has local changes and is not at $rev: look at it first" >&2
            exit 2
        fi
        git -C "$at" -c advice.detachedHead=false checkout -q "$rev"
    fi
    [[ $(git -C "$at" rev-parse HEAD) == "$rev" ]] || { echo "$name is not at $rev" >&2; exit 2; }
    echo "$name: $rev"
}

fetch PS5_MihawkGen https://github.com/mihawk-99/PS5_MihawkGen.git c57232a9f16bcb6df5fe07c9bb631518f2b1cc0e
fetch ZeroFG https://github.com/ZeroFGLabs/ZeroFG.git 1e4b887c535d68d94051a9603026d04f60994e0b

# MihawkGen's SPIR-V headers (framegen/src/shaders/*.comp.h, which fg_vulkan.cpp includes), from its own script
mg=$dir/PS5_MihawkGen/framegen
if [[ ! -f $mg/src/shaders/nn_conv.comp.h ]]; then
    command -v glslangValidator >/dev/null || { echo "glslangValidator is needed for MihawkGen's shaders (WSL: apt install glslang-tools)" >&2; exit 2; }
    bash "$mg/compile-shaders.sh" >/dev/null
fi
net=$mg/models/network.fgw
[[ $(stat -c %s "$net" 2>/dev/null || wc -c <"$net") -eq 1757240 ]] || { echo "$net is not the 1,757,240-byte network" >&2; exit 2; }
echo "MihawkGen shaders and network: ok"
