
## File transfers (app socket commands)

`msgd` does the transfers in the background, so the app can close mid-transfer.

App -> msgd: `file_send {to,path,cid}`, `file_accept {xid,dir,name?,mode}` (mode 0 refuse if the name exists, 1 keep both, 2 replace),
`file_decline {xid}`, `file_cancel {xid}`. (`file_use_relay {xid}` is still accepted but not needed: since 2026-12-11 msgd switches to the server relay by itself when the direct path fails.)

msgd -> app: `file_queued {cid,name,size}`, `file_offered {xid,cid,relay_ok}`, `file_offer {xid,from,name,size,sha256}` (also re-sent when an app attaches),
`file_accepted`, `file_declined`, `file_cancelled`, `file_progress {xid,done,total,mode(direct|server),dir(in|out)}`,
`file_done {xid,dir,mode,path?}`, `file_failed {xid|cid,reason,dir}`.
Failure reasons: `bad_path bad_dest bad_name exists no_space empty offline busy read_error write_error bad_checksum timeout cancelled too_big no_such_transfer not_friends`.

How it works: both devices make a one-time X25519 key and swap the public halves through the server; every UDP packet (direct) and every relay chunk is then
sealed with ChaCha20-Poly1305 (Monocypher), so the server only ever sees ciphertext. Direct = UDP hole punching to the friend's LAN address and to the public
address the server saw (same port), with our own small windowed/acknowledged protocol. The receiver checks the SHA-256 from the offer before the file moves into
place. Files can only be sent from, and saved to, folders on the SD card outside `App`, `miyoo`, `RetroArch`, `Emu` and hidden folders (`.miychat` holds your login).
Config: `p2p=0` turns the direct path off (relay only), `p2p_timeout=10` seconds before the relay is used automatically (no question, no notice; a file over the relay limit then fails with `too_big`). The receiver confirms with `file_done` (direct and relay alike) and the server closes the transfer and deletes any stored chunks. On every (re)connect msgd forgets offers it was holding; the server re-sends the ones still open.

## Presence, banners, icon and sound

- **Presence:** every 10 s the helper reads RetroArch's `GET_STATUS` over UDP and sends `presence_set {level,playing,system}` when it changes. Config `activity=everything|game|online|invisible`.
- **Friend online alerts:** `online_alerts=1` shows a "FRIEND ONLINE" card (no colon) after a friend connects; it waits ~2 s to name the game; `alert_gap=60` seconds before a returning friend alerts again. Not shown while the app is open, in do-not-disturb or in quiet hours.
- **Unread icon:** `icon=1` (default), `icon_x=420`, `icon_y=8`. Drawn straight into `/dev/fb0` on the OnionOS menu only (never over a game: it stops when the menu is gone or RetroArch runs). **One** helper process at the lowest priority checks three rows of the icon on every framebuffer page (about 3000 times a second while the menu is drawing over it, every 2 ms after it has been quiet for 0.25 s) and paints it back when the menu overwrote it. There is deliberately **no** frame-synced (`FBIO_WAITFORVSYNC`) helper any more: it slowed the menu on the Miyoos that support the wait and could hang in the kernel and outlive a restart. On start, msgd kills every other `msgd` process whose parent is gone (leftover helpers from older versions). A new banner stops the helper first so it does not repaint over the card. "Seen" is the last inbox id read in the app (`.miychat/seen`).
- **Banner design:** 400x68 card at x 120, y 10 (as the viewer sees it; the panel is mounted upside down, so it is turned 180 degrees when drawn). Square corners, dark-blue border (#10223a), blue header strip (#1b6fc8) with the label (white, shadowed) and `MIYCHAT` in light blue, light panel (#f2faff), green sender, dark text. `msgd bannerppm FILE.ppm who msg [hint]` writes the card as a picture (design checks); `msgd bannertest who msg ms [hint]` draws it on the screen.
- **Message sound:** `sound=1` (default). Started first in `notify_as`, before the RetroArch process scan and the banner. Plays `App/Miychat/message.wav` (new message) or `online.wav` (friend online alert, the pop pitched up) (48 kHz stereo, same as the Miyoo audio output - other rates leave the audio server at the wrong speed) with OnionOS's `ffplay` and `LD_PRELOAD=libpadsp.so`.
- **Server address:** read from `App/Miychat/server` (`host=`, `path=`, `ota=`), added at release time, not in the source.
- **Sounds:** ffplay starts a moment late when the Miyoo is busy (e.g. Syncthing running). Own players were tried and dropped: raw ALSA is refused (`EBUSY`, the audio service owns the device) and an OSS player under `libpadsp.so` crashes in its `open` hook. Steady tones are choppy whatever the file; only short pops play cleanly.
- **Connection errors:** `why_set()` records the reason of the last failed connection (DNS, connect, TLS with decoded certificate flags and the Miyoo's clock, websocket refused). It goes to `msgd.log` ("why: ...") and into the `unreachable` error the app shows on sign-in/sign-up. `BUILD_EPOCH` (set at build time) is the earliest plausible date; with an earlier clock, certificate date errors are ignored.
- **File offers:** the sender waits up to 10 minutes for the friend to accept (was 45 s, which dropped real transfers).
- **Tests:** `MIYCHAT_FORCE_RA=1` pretends RetroArch is running (test only, not a config key). `MIYCHAT_BANNER_LOG=file` records banners (`from|text|hint[|label]`), `ICON|n` and `SOUND` lines instead of drawing/playing.
- **Idle:** `presence_set` carries `idle` (screen off via the backlight PWM, or no button press for `idle_secs`, default 600). The helper reads `/dev/input/event0` only to note when a button was last pressed (`MIYCHAT_IDLE_EVDEV`, `MIYCHAT_BACKLIGHT` for tests).
- **Apps:** an app opened from Apps (a process whose working directory is `/mnt/SDCARD/App/<Name>`, label from its `config.json`) is shown to friends as playing with system `APP` when RetroArch is not running. Test hooks `MIYCHAT_PROC`, `MIYCHAT_APPS_ROOT`.
- **Profile:** the app sends `set_profile {status?,bio?}`, forwarded to the server.
- **Email:** `set_email {email}` and `confirm_email {code}` are forwarded to the server (a new address is only saved after the emailed code is confirmed); the replies `email_code_sent`, `email_set` and `error` pass through to the app.
