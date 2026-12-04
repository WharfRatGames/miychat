#!/bin/sh
# OnionOS launcher for Miychat
cd "$(dirname "$0")"
export HOME="$PWD"
export MC_ASSETS="$PWD"
export MC_ROTATE=180                    # this SDL presents the screen upside down
export LD_LIBRARY_PATH="$PWD/lib:/mnt/SDCARD/miyoo/lib:/config/lib:/customer/lib:$LD_LIBRARY_PATH"
./miychat 2> miychat.log
