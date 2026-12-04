#!/bin/bash
# Install msgd + its boot script on the Miyoo.   ./deploy.sh [root@10.0.0.126]
# Refuses to run while a game is open. Set SSH="..." to use a wrapper (e.g. password helper).
set -euo pipefail
cd "$(dirname "$0")"
HOST=${1:-root@10.0.0.126}
SSH=${SSH:-ssh -o ConnectTimeout=8}
BIN=dist/msgd
[ -f "$BIN" ] || { echo "build first: ./build.sh"; exit 1; }

if $SSH "$HOST" 'ps | grep -E "retroarch|ra32|dopewars|drastic|ppsspp|pico8|fceux" | grep -v grep' >/dev/null 2>&1; then
  echo "A game is running on the device. Close it first." >&2; exit 2
fi
want=$(sha256sum "$BIN" | cut -d' ' -f1)
$SSH "$HOST" 'mkdir -p /mnt/SDCARD/.miychat /mnt/SDCARD/.tmp_update/startup' 
cat "$BIN" | $SSH "$HOST" 'cat > /mnt/SDCARD/.miychat/msgd.new'
got=$($SSH "$HOST" 'sha256sum /mnt/SDCARD/.miychat/msgd.new' | cut -d' ' -f1)
[ "$got" = "$want" ] || { echo "checksum mismatch ($got)"; $SSH "$HOST" 'rm -f /mnt/SDCARD/.miychat/msgd.new'; exit 3; }
$SSH "$HOST" 'chmod +x /mnt/SDCARD/.miychat/msgd.new && mv -f /mnt/SDCARD/.miychat/msgd.new /mnt/SDCARD/.miychat/msgd'
cat dist-files/startup/msgd.sh | $SSH "$HOST" 'cat > /mnt/SDCARD/.tmp_update/startup/msgd.sh.new && chmod +x /mnt/SDCARD/.tmp_update/startup/msgd.sh.new && mv -f /mnt/SDCARD/.tmp_update/startup/msgd.sh.new /mnt/SDCARD/.tmp_update/startup/msgd.sh'
echo "installed msgd ($want) and startup/msgd.sh"
