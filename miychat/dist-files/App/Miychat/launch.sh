#!/bin/sh
# OnionOS launcher for Miychat
cd "$(dirname "$0")"
D=/mnt/SDCARD/.miychat
export HOME="$PWD"
export MC_ASSETS="$PWD"
export MC_ROTATE=180                    # this SDL presents the screen upside down
export MC_START_MSGD="sh /mnt/SDCARD/.tmp_update/startup/msgd.sh >/dev/null 2>&1 &"
export LD_LIBRARY_PATH="$PWD/lib:/mnt/SDCARD/miyoo/lib:/config/lib:/customer/lib:$LD_LIBRARY_PATH"
# make sure the message helper is running while the app is open (even if "Receive messages" is off)
STARTED=0
if [ ! -S /tmp/msgd.sock ] && [ -x $D/msgd ]; then
  MIYCHAT_DIR=$D nice -n 10 $D/msgd >> $D/msgd.log 2>&1 &
  STARTED=1
fi
./miychat 2> miychat.log
# receive is off and we started the helper just for this visit: stop it again
if [ $STARTED = 1 ] && ! grep -q '^receive=1' $D/config 2>/dev/null; then
  pkill -x msgd 2>/dev/null
fi
