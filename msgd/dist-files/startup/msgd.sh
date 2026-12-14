#!/bin/sh
# Miychat helper: start msgd at boot, but only if "Receive messages" is on (receive=1 in config).
# Startup scripts run one after another before the menu appears, so this forks a background
# supervisor and returns at once. To stop it starting at boot: delete this file, or set receive=0.
D=${MIYCHAT_DIR:-/mnt/SDCARD/.miychat}
IFACE=${MIYCHAT_IFACE:-wlan0}
SUP=${MIYCHAT_SUP:-/tmp/msgd.sup}

[ -x "$D/msgd" ] || exit 0
receive_on() { grep -q '^receive=1' "$D/config" 2>/dev/null; }
receive_on || exit 0
# one supervisor at a time
if [ -f "$SUP" ] && kill -0 "$(cat "$SUP" 2>/dev/null)" 2>/dev/null; then exit 0; fi

(
  # no waiting for WiFi: the envelope icon for messages already on the device must show as soon as the menu is up.
  # msgd connects by itself (retrying every few seconds for its first 3 minutes) once the network is there.
  while receive_on; do
    MIYCHAT_DIR=$D nice -n 10 "$D/msgd" >> "$D/msgd.log" 2>&1 &
    P=$!
    while kill -0 $P 2>/dev/null && receive_on; do sleep 3; done
    kill -0 $P 2>/dev/null && kill $P 2>/dev/null
    wait $P 2>/dev/null
    if [ "$(wc -c < "$D/msgd.log" 2>/dev/null || echo 0)" -gt 200000 ]; then
      tail -c 50000 "$D/msgd.log" > "$D/msgd.log.new" && mv "$D/msgd.log.new" "$D/msgd.log"
    fi
    receive_on && sleep 5
  done
  rm -f "$SUP"
) >/dev/null 2>&1 &
echo $! > "$SUP"
exit 0
