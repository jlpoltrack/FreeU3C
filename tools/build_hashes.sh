#!/bin/zsh
# Clean-build every firmware image from a source tree; print "sha256  path" per image, sorted.
# Usage: tools/build_hashes.sh [source_root] [out_dir]   (defaults: this repo, a temp dir). Diff two trees' output.
set -eu
src=${1:-${0:A:h:h}}; src=${src:A}
out=${2:-$(mktemp -d)}; mkdir -p "$out"; out=${out:A}
b="$out/m0"
rm -rf "$b"
{ cmake -G Ninja -S "$src" -B "$b" -DCMAKE_BUILD_TYPE=MinSizeRel -DCMAKE_TOOLCHAIN_FILE="$src/cmake/cortex-m0.cmake" && cmake --build "$b"; } > "$out/m0.log" 2>&1 \
  || { echo "BUILD FAILED (see $out/m0.log)" >&2; exit 1; }
(cd "$out" && find m0 -maxdepth 1 -name '*.bin' -exec shasum -a 256 {} + | sort -k2)
if [[ -z ${2:-} ]]; then rm -rf "$out"; fi
