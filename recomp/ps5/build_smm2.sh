#!/usr/bin/env bash
set -euo pipefail

root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
base_nsp=
update_nsp=
keys=
jobs=4

while (($#)); do
    case $1 in
        --base-nsp) base_nsp=${2:?missing value for --base-nsp}; shift 2 ;;
        --update-nsp) update_nsp=${2:?missing value for --update-nsp}; shift 2 ;;
        --keys) keys=${2:?missing value for --keys}; shift 2 ;;
        --jobs) jobs=${2:?missing value for --jobs}; shift 2 ;;
        *) echo "unknown argument: $1" >&2; exit 2 ;;
    esac
done

[[ -f $base_nsp ]] || { echo "base SMM2 NSP not found: $base_nsp" >&2; exit 2; }
[[ -f $update_nsp ]] || { echo "SMM2 update NSP not found: $update_nsp" >&2; exit 2; }
[[ -f $keys ]] || { echo "prod.keys not found: $keys" >&2; exit 2; }
[[ $jobs =~ ^[1-9][0-9]*$ ]] || { echo "jobs must be a positive integer" >&2; exit 2; }

sdk=${PS5_PAYLOAD_SDK:-$root/.local/ps5-deps/ps5-payload-sdk}
vulkan=${PS5_VULKAN:-$root/ps5/deps/PS5_Vulkan}
hactool=${HACTOOL:-$root/build/hactool-linux-x86_64/hactool}
python=$root/tools/venv/bin/python
radv=$root/work/ps5/radv-release/lib/libvulkan_radeon.ps5.a
shaderc=$root/work/ps5/shaderc-build/libshaderc/libshaderc_combined.a
sdl=$root/work/ps5/sdl/lib/libSDL3.a

[[ -f $sdk/.ps5-sdk-revision ]] || { echo "PS5_PayloadSDK missing at $sdk; prepare the pinned SDK first" >&2; exit 2; }
[[ -x $vulkan/tooling/prospero-clang18 ]] || { echo "PS5_Vulkan missing at $vulkan; initialize the submodule first" >&2; exit 2; }
[[ -x $vulkan/build/host/ps5-native-tool ]] || { echo "PS5_Vulkan tools missing; build ps5-native-tool first" >&2; exit 2; }
for archive in "$radv" "$shaderc" "$sdl"; do
    [[ -f $archive ]] || { echo "missing PS5 dependency archive: $archive" >&2; exit 2; }
done
[[ -x $hactool ]] || { echo "hactool missing at $hactool; run tools/build_hactool.sh linux-x86_64" >&2; exit 2; }

if [[ ! -x $python ]]; then
    echo 'Creating the recompiler Python environment...'
    make -C "$root" venv
fi

data=$root/work/private/smm2
extracted=$data/extracted
generated=$root/work/generated/smm2-ps5

echo 'Extracting and validating the SMM2 3.0.3 files...'
"$python" "$root/games/smm2/setup.py" \
    --source "$base_nsp" --source "$update_nsp" \
    --keys "$keys" --hactool "$hactool" --out "$extracted"

echo 'Generating the PS5-targeted SMM2 recompilation...'
make -C "$root" -j"$jobs" TARGET=ps5-x86_64 GAME=smm2 GUEST_ORIGIN=0x1000000000 \
    DATA=work/private/smm2 gen

echo 'Compiling the lifted SMM2 code for Prospero...'
PS5_PAYLOAD_SDK="$sdk" python3 "$root/ps5/build_game.py" \
    --sdk "$sdk" --gen "$generated" --out "$root/work/ps5/smm2-game" --jobs "$jobs"

echo 'Linking, signing, and packaging the PS5 homebrew...'
BUILD_JOBS="$jobs" PS5_PAYLOAD_SDK="$sdk" PS5_VULKAN="$vulkan" \
    bash "$root/ps5/link_title.sh"

source_eboot=$root/work/ps5/dist/PPSA99015/eboot.bin
source_package=$root/work/ps5/dist/PPSA99015
solution_root=$(realpath -m "$root/../dist")
expected_solution_root=$(realpath -m "$root/..")/dist
[[ $solution_root == "$expected_solution_root" ]] || {
    echo "refusing unexpected solution dist path: $solution_root" >&2
    exit 2
}
local_package=$solution_root/PPSA99015
stage=$solution_root/.PPSA99015.staging
[[ -s $source_eboot ]] || { echo "signed EBOOT was not produced: $source_eboot" >&2; exit 2; }
mkdir -p "$solution_root"
rm -rf -- "$stage"
cp -aL -- "$source_package" "$stage"
rm -rf -- "$local_package"
mv -- "$stage" "$local_package"
cmp -s -- "$source_eboot" "$local_package/eboot.bin" || {
    echo 'EBOOT copy to the Windows solution dist did not verify' >&2
    exit 2
}
echo "EBOOT ready: $local_package/eboot.bin ($(stat -c %s "$local_package/eboot.bin") bytes)"
echo "Complete package copied to: $local_package"
echo "Full title package: $root/work/ps5/dist/PPSA99015"
