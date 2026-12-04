#!/bin/bash
# Native (PC) mbedTLS static lib for testing msgd off-device.
set -euo pipefail
cd "$(dirname "$0")/.."
S=deps/src/mbedtls-3.6.2; O=deps/stage-native; rm -rf $O /tmp/mbn; mkdir -p $O/lib /tmp/mbn
for f in $S/library/*.c; do gcc -Os -I$S/include -I$S/library -c $f -o /tmp/mbn/$(basename $f .c).o; done
ar rcs $O/lib/libmbedtls_all.a /tmp/mbn/*.o; echo built $O
