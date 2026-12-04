#!/bin/sh
# Onion startup script: start the Miychat helper once WiFi is up.
# Install: /mnt/SDCARD/.tmp_update/startup/msgd.sh   (binary: /mnt/SDCARD/.miychat/msgd)
D=/mnt/SDCARD/.miychat
[ -x "$D/msgd" ] || exit 0
(
  # wait up to 3 minutes for a WiFi address, then run; msgd itself retries if the network drops
  i=0
  while [ $i -lt 90 ]; do
    ip route 2>/dev/null | grep -q default && break
    ifconfig wlan0 2>/dev/null | grep -q "inet addr" && break
    sleep 2; i=$((i+1))
  done
  while true; do
    pidof msgd >/dev/null 2>&1 || MIYCHAT_DIR=$D "$D/msgd" >> "$D/msgd.log" 2>&1
    [ -f "$D/msgd.log" ] && [ "$(wc -c < "$D/msgd.log")" -gt 200000 ] && tail -c 50000 "$D/msgd.log" > "$D/msgd.log.new" && mv "$D/msgd.log.new" "$D/msgd.log"
    sleep 5
  done
) >/dev/null 2>&1 &
