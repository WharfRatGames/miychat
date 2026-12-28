#!/bin/bash
# Cross-build Miychat for the Miyoo Mini -> dist/App/Miychat   (run from miychat/)
set -euo pipefail
cd "$(dirname "$0")"
if [ -z "${INSIDE_TC:-}" ]; then
  python3 tools/genfonts.py assets/fontsrc/VT323-Regular.ttf build/fonts.dat 16:400 16:700 20:400 20:700 24:700 >/dev/null
  python3 tools/genfonts.py --all assets/fontsrc build/fonts >/dev/null
  exec docker run --rm -e INSIDE_TC=1 -e HOSTUID="$(id -u)" -e HOSTGID="$(id -g)" \
    -v "$PWD":/work -w /work aemiii91/miyoomini-toolchain bash /work/build-miyoo.sh
fi
TC=/opt/miyoomini-toolchain; export PATH=$TC/bin:$PATH
SYSROOT=$TC/arm-linux-gnueabihf/libc
OUT=dist/App/Miychat; rm -rf "$OUT"; mkdir -p "$OUT"
arm-linux-gnueabihf-gcc -Os -Wall -march=armv7-a -mfpu=neon-vfpv4 -mfloat-abi=hard -ffunction-sections -fdata-sections \
  -I"$SYSROOT/usr/include/SDL" -D_REENTRANT -o "$OUT/miychat" src/*.c deps/monocypher/monocypher.c deps/monocypher/monocypher-ed25519.c -lSDL -Wl,--gc-sections
arm-linux-gnueabihf-strip "$OUT/miychat"
cp build/fonts.dat "$OUT/fonts.dat"; mkdir -p "$OUT/fonts"; cp build/fonts/*.dat build/fonts/fonts.txt "$OUT/fonts/"
cp assets/ca.pem "$OUT/ca.pem"
cp dist-files/App/Miychat/config.json dist-files/App/Miychat/launch.sh dist-files/App/Miychat/icon.png dist-files/App/Miychat/message.wav dist-files/App/Miychat/online.wav dist-files/App/Miychat/bank.wav dist-files/App/Miychat/trade_*.wav "$OUT/"
date +%Y%m%d.%H%M > "$OUT/version.txt"
chmod +x "$OUT/miychat" "$OUT/launch.sh"
chown -R "${HOSTUID:-0}:${HOSTGID:-0}" dist 2>/dev/null || true
file "$OUT/miychat"; ls -la "$OUT"
