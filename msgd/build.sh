#!/bin/bash
# Cross-builds msgd for the Miyoo Mini (static mbedTLS, no other runtime deps) -> dist/msgd
# Needs deps/stage (run deps/build-mbedtls.sh first).
set -euo pipefail
cd "$(dirname "$0")"
if [ -z "${INSIDE_TC:-}" ]; then
  exec docker run --rm -e INSIDE_TC=1 -e HOSTUID="$(id -u)" -e HOSTGID="$(id -g)" \
    -v "$PWD":/work -w /work aemiii91/miyoomini-toolchain bash /work/build.sh
fi
export PATH=/opt/miyoomini-toolchain/bin:$PATH
python3 gen_certs.py 2>/dev/null || true
mkdir -p dist
arm-linux-gnueabihf-gcc -Os -Wall -DBUILD_EPOCH=$(date +%s)LL -march=armv7-a -mfpu=neon-vfpv4 -mfloat-abi=hard -ffunction-sections -fdata-sections \
  -Ideps/stage/include -Isrc -o dist/msgd src/msgd.c deps/monocypher/monocypher.c deps/stage/lib/libmbedtls_all.a -Wl,--gc-sections
arm-linux-gnueabihf-strip dist/msgd
chown "${HOSTUID:-0}:${HOSTGID:-0}" dist dist/msgd 2>/dev/null || true
file dist/msgd; ls -la dist/msgd
