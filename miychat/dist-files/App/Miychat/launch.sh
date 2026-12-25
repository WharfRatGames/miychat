#!/bin/sh
# OnionOS launcher for Miychat
cd "$(dirname "$0")"
D=${MIYCHAT_DIR:-/mnt/SDCARD/.miychat}
export HOME="$PWD"
export MC_ASSETS="$PWD"
# the device clock is UTC: times show in this device's own time zone. The server works it out and the helper keeps it in
# .miychat/tz; until the first answer, OnionOS's own setting is used. "tz=" in .miychat/config (POSIX TZ string) forces one.
TZV=$(sed -n 's/^tz=//p' $D/config 2>/dev/null | head -n1)
[ -n "$TZV" ] && export MC_TZ_FIXED=1
[ -z "$TZV" ] && TZV=$(head -n1 $D/tz 2>/dev/null)
[ -z "$TZV" ] && TZV=$(head -n1 /mnt/SDCARD/.tmp_update/config/.tz 2>/dev/null)
[ -n "$TZV" ] && export TZ="$TZV"
export MC_ROTATE=180                    # this SDL presents the screen upside down
export MC_START_MSGD="sh /mnt/SDCARD/.tmp_update/startup/msgd.sh >/dev/null 2>&1 &"
export LD_LIBRARY_PATH="$PWD/lib:/mnt/SDCARD/miyoo/lib:/config/lib:/customer/lib:$LD_LIBRARY_PATH"
STARTED=0
# opened from a game by L+R twice: OnionOS still thinks a game is running, which makes its button handler swallow Menu
[ -f $D/resume.sh ] && echo app > /tmp/prev_state
# the helper (msgd) and its boot starter are also kept in helper/ next to the app: a missing or unrunnable copy is put back
# (a card restored without the hidden folders, a cleanup tool that emptied .tmp_update/startup)
repair_msgd() {
  H="$PWD/helper"; SU="$D/../.tmp_update/startup"
  if [ -f "$H/msgd" ] && { [ ! -f $D/msgd ] || [ ! -x $D/msgd ]; }; then
    mkdir -p "$D" && cp "$H/msgd" $D/msgd.new && chmod +x $D/msgd.new && mv $D/msgd.new $D/msgd
    echo "$(date '+%m-%d %H:%M:%S') helper was missing: restored by the app" >> $D/msgd.log
  fi
  if [ -f "$H/msgd.sh" ] && [ ! -f "$SU/msgd.sh" ]; then
    mkdir -p "$SU" && cp "$H/msgd.sh" "$SU/msgd.sh.new" && chmod +x "$SU/msgd.sh.new" && mv "$SU/msgd.sh.new" "$SU/msgd.sh"
    echo "$(date '+%m-%d %H:%M:%S') boot starter was missing: restored by the app" >> $D/msgd.log
    sh "$SU/msgd.sh" >/dev/null 2>&1 &
  fi
}
repair_msgd
# make sure the message helper is running while the app is open (even if "Receive messages" is off)
ensure_msgd() {
  if [ -f $D/restart_msgd ]; then      # an update replaced msgd: stop the old one
    rm -f $D/restart_msgd; kill $(pidof msgd) 2>/dev/null; sleep 1
  fi
  if ! pidof msgd >/dev/null 2>&1 && [ -x $D/msgd ]; then
    # with "Receive messages" on, the boot supervisor restarts it by itself: give it a moment
    if grep -q '^receive=1' $D/config 2>/dev/null && [ -f /tmp/msgd.sup ] && kill -0 "$(cat /tmp/msgd.sup 2>/dev/null)" 2>/dev/null; then
      i=0; while ! pidof msgd >/dev/null 2>&1 && [ $i -lt 12 ]; do sleep 1; i=$((i+1)); done
    fi
    if ! pidof msgd >/dev/null 2>&1; then
      rm -f /tmp/msgd.sock
      MIYCHAT_DIR=$D nice -n 10 $D/msgd >> $D/msgd.log 2>&1 &
      STARTED=1
    fi
  fi
}
while :; do
  ensure_msgd
  ./miychat 2> miychat.log
  [ $? = 42 ] || break                  # 42 = "restart me" (after an update)
done
# L+R twice in a game: the helper saved the game and closed it; start it again from that save
if [ -f $D/resume.sh ]; then
  cp $D/resume.sh /tmp/miychat_resume.sh; rm -f $D/resume.sh
  [ $STARTED = 1 ] && ! grep -q '^receive=1' $D/config 2>/dev/null && pkill -x msgd 2>/dev/null
  ( MIYCHAT_DIR=$D $D/msgd racmd LOAD_STATE >/dev/null 2>&1 & )     # once RetroArch is up again, load the state saved before leaving
  echo game > /tmp/prev_state
  tail -n +2 /tmp/miychat_resume.sh > /mnt/SDCARD/.tmp_update/cmd_to_run.sh      # the game's own launch command again (game switcher, resume)
  exec sh /tmp/miychat_resume.sh
fi
# receive is off and we started the helper just for this visit: stop it again
if [ $STARTED = 1 ] && ! grep -q '^receive=1' $D/config 2>/dev/null; then
  pkill -x msgd 2>/dev/null
fi
