#!/bin/sh
# Builds the 3C test images from the committed state into build/images, with their hashes. With 8BitDo's V1.00 file in vendor/stock-firmware
# also the complete ultimate3c-full, into build/private: it holds their radio microcode. For flashing use the Mac: its compiler is the pinned one.
set -eu
cd "$(dirname "$0")/.."
WANT=15.3
version=$(arm-none-eabi-gcc -dumpfullversion)
case "$version" in
    "$WANT".*) ;;
    *) echo "note: GCC $version, not $WANT: these files won't match the hashes in tools/pad_flash.py" ;;
esac
if [ -n "$(git status --porcelain --untracked-files=no)" ]; then
    echo "error: uncommitted changes" >&2
    exit 1
fi
rm -rf build/images build/images-m0 build/private
stock=${STOCK_FIRMWARE:-$PWD/vendor/stock-firmware/Ultimate_3C_Bluetooth_Firmware_V1.00.dat}
if [ -f "$stock" ]; then set -- -DRADIO_BUILT_IN=ON "-DSTOCK_FIRMWARE=$stock"; else set -- -DRADIO_BUILT_IN=OFF; fi
cmake -G Ninja -S . -B build/images-m0 -DCMAKE_BUILD_TYPE=MinSizeRel -DCMAKE_TOOLCHAIN_FILE=cmake/cortex-m0.cmake "$@" >/dev/null
cmake --build build/images-m0 >/dev/null
mkdir -p build/images
for name in bringup stages console trial storetest ultimate3c; do cp "build/images-m0/$name.bin" "build/images-m0/$name.elf" build/images/; done
cd build/images
echo "commit $(git rev-parse HEAD), GCC $version" > BUILD.txt
if command -v sha256sum >/dev/null; then sha256sum ./*.bin ./*.elf > SHA256SUMS; else shasum -a 256 ./*.bin ./*.elf > SHA256SUMS; fi
cat BUILD.txt
grep '\.bin$' SHA256SUMS
if [ -f ../images-m0/ultimate3c-full.bin ]; then
    mkdir -p ../private
    cp ../images-m0/ultimate3c-full.bin ../images-m0/ultimate3c-full.elf BUILD.txt ../private/
    cd ../private
    echo "PRIVATE, don't share: build/private/ultimate3c-full.bin holds 8BitDo's radio microcode"
    if command -v sha256sum >/dev/null; then sha256sum ./*.bin; else shasum -a 256 ./*.bin; fi | tee SHA256SUMS
fi
