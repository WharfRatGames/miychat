#!/bin/bash
# Native (PC) build of msgd for tests. Needs deps/stage-native (./deps/build-native.sh).
set -euo pipefail
cd "$(dirname "$0")"
python3 gen_certs.py >/dev/null
gcc -Wall -O2 -DXFER_TEST -Ideps/src/mbedtls-3.6.2/include -Isrc -o msgd-native src/msgd.c deps/monocypher/monocypher.c deps/stage-native/lib/libmbedtls_all.a
echo built msgd-native
