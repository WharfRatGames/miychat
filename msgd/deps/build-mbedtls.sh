#!/bin/bash
# Cross-builds a static mbedTLS for the Miyoo Mini. Run from msgd/:  ./deps/build-mbedtls.sh
set -euo pipefail
cd "$(dirname "$0")/.."
if [ -z "${INSIDE_TC:-}" ]; then
  exec docker run --rm -e INSIDE_TC=1 -e HOSTUID="$(id -u)" -e HOSTGID="$(id -g)" \
    -v "$PWD":/work -w /work aemiii91/miyoomini-toolchain bash /work/deps/build-mbedtls.sh
fi
export PATH=/opt/miyoomini-toolchain/bin:$PATH
SRC=/work/deps/src/mbedtls-3.6.2
OUT=/work/deps/stage
rm -rf "$OUT" /tmp/mbuild; mkdir -p "$OUT/lib" "$OUT/include"
cp -a "$SRC/include/mbedtls" "$SRC/include/psa" "$OUT/include/"
cp "$SRC/library"/*.c /tmp/ 2>/dev/null || true
mkdir /tmp/mbuild && cd /tmp/mbuild
FLAGS="-Os -march=armv7-a -mfpu=neon-vfpv4 -mfloat-abi=hard -ffunction-sections -fdata-sections -I$SRC/include -I$SRC/library"
for f in "$SRC"/library/*.c; do arm-linux-gnueabihf-gcc $FLAGS -c "$f" -o "$(basename "$f" .c).o"; done
arm-linux-gnueabihf-ar rcs "$OUT/lib/libmbedtls_all.a" *.o
chown -R "${HOSTUID:-0}:${HOSTGID:-0}" "$OUT" /work/deps/src 2>/dev/null || true
ls -la "$OUT/lib"
