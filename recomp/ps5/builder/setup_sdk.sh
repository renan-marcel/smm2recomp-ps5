#!/usr/bin/env bash
# Install the pinned PS5_PayloadSDK fork into the local, ignored build cache.
set -euo pipefail

root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.." && pwd)
revision=27d76d74f3c83b65092b4d2ed3b2374a95af5c3b
fork="$root/.local/projects/PS5_PayloadSDK"
cache="$root/.local/ps5-deps"
sdk="$cache/ps5-payload-sdk"

[[ -d $fork/.git ]] || { echo "missing PS5_PayloadSDK checkout: $fork" >&2; exit 2; }
git -C "$fork" cat-file -e "$revision^{commit}" 2>/dev/null || {
    echo "PS5_PayloadSDK checkout is missing pinned revision $revision" >&2
    exit 2
}
if [[ -f $sdk/.ps5-sdk-revision && $(<"$sdk/.ps5-sdk-revision") == "$revision" ]]; then
    echo "PS5_PayloadSDK already installed at $revision"
    exit 0
fi

mkdir -p -- "$cache/downloads"
tree=$(mktemp -d "$cache/sdk-export.XXXXXX")
case $tree in "$cache"/sdk-export.*) ;; *) echo "unsafe export path: $tree" >&2; exit 2 ;; esac
trap 'rm -rf -- "$tree"' EXIT
git -C "$fork" archive "$revision" | tar -x -C "$tree"
bash "$tree/platform/tools/setup-sdk.sh" "$sdk" "$revision" "$cache/downloads"
