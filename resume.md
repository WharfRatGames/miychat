# Miychat - resume notes (as of 2026-12-10, after release 20261210.0432)

Latest release **20261210.0432** (branch `onionos` on GitHub WharfRatGames/miychat; published on the Pi builds page, newest 5 zips kept). Earlier today: 0237 (profiles/play time), 0249 (launch update prompt + first battery icon), 0355 (banner restyle, WiFi + battery, emailed code, badge on the button corner, sound first), 0432 (number pad for the code, icon helper rewrite, "Play time: not counted yet").
Pi server runs the matching code (email codes live since 2026-12-10 ~04:05 local, with the "same address still needs a code" fix). Old copies of `server.py` on the Pi: `server.py.bak-<time>`.

## What exists
- **Server** (Pi `arty-pi`, user service `miychat`, `~/miychat-server`, gitignored `server/` here): chat, friends, presence (activity levels, idle, silent-helper = idle), profiles (status 40 / About 160), play-time `sessions` (`activity()`: each game once, last played = when closed, total, last 14 days), recovery email (**a new address needs a 6-digit emailed code**: `set_email` -> `email_code_sent`, `confirm_email` -> `email_set`; table `email_verify`; 15 min, 5 tries; empty removes at once), password reset by email, file-offer signalling + 128 MiB relay. The sign-up email is still stored without a code.
- **msgd** (C, background): chat connection, banners (new look: blue header strip, light panel, dark pixel border, same size and place, 400x68 at 120,10), vibration, L+R reply chord, presence from RetroArch **and apps**, idle, friend-online alerts, message + online sounds (message sound is started **first** in `notify_as`), unread envelope, file transfers, connection `why:` reasons, kills orphaned `msgd` helpers on start. `msgd bannerppm FILE.ppm who msg [hint]` renders the card as a picture.
- **App** (SDL 1.2, 640x480): **launch update prompt** (a newer version -> "Update available" before login too; A install, B Not now; once per launch), login, friends list with **WiFi bars + battery % left of "N online"** (battery from `/tmp/percBat`, which OnionOS keeps; WiFi from the `/proc/net/wireless` level; hidden if missing; no charging bolt, no charging signal known), chat, profiles (recent rows: last played, "Total .. 2 weeks .." or "Play time: not counted yet" for history from before 2026-12-10), exit box, quick replies, send-file flow, Settings (Recovery email -> Verify email screen with a number pad), OTA updates. The NEW!/request badges sit on the button's top-right corner so wide fonts keep the whole label.
- Server address is **not** in the source: `tools/server.local` (gitignored) becomes `App/Miychat/server` in releases.
- Docs brought up to date this round: `README.md`, `msgd/README.md`, `server/README.md`, `miychat/dist-files/README.txt` (the zip README must not mention encryption), screenshots `docs/screenshots/{banner-over-menu,friends,email-code}.png`.

## Devices
- **.126** = `10.0.0.126`, account `crumbo` (font PressStart2P); **.110** = `10.0.0.110`, account `Finkleroy` (ShareTechMono; its clock is ~5 days behind). Both: ssh as `onion`, password auth (don't store the password).
- Hand-install: `msgd` -> `/mnt/SDCARD/.miychat/msgd` (backup `msgd.prev`; `kill $(pidof msgd)`, a supervisor restarts it in ~7 s; a stuck D-state `msgd` may need `kill -9`), app -> `/mnt/SDCARD/App/Miychat/miychat`. Use `SSH_ASKPASS` with `setsid -w ssh`; a busy device sometimes resets the first connection (retry).
- Both Miyoos run the 0432 `msgd` by hand. The **app** on .126 is the number-pad build; .110 gets its app through the launch prompt.
- Framebuffer: 640x1440 virtual, 4 bytes/pixel, **rotated 180** (dump `/dev/fb0`, take page 0, rotate 180 for a screenshot).
- Test account `miytest` exists on the Pi and is now a friend of Finkleroy (inserted straight into `friends`; a client needs a reconnect to see it).

## Decisions to keep
Name Miychat; open sign-ups; messages kept forever; retro look; **mockup (artifact with native-size PNGs) before every new/changed screen** (the user says "show mockup"; build after "looks good"/"do it"); ask before sudo on the Pi and before each Pi server restart; ask before publishing a release unless told "release/ship"; only chat builds on the public builds page; no DND feature work; README in the zip must not mention encryption; files: only saves/states/ROMs; friend-online alerts off by default and **no colon** in alert cards; sounds 48 kHz stereo 16-bit WAV; don't pass the server address or personal details to outside services; don't commit secrets or write device/test passwords into files; **no frame-synced (vsync) icon helper, and no option for one** (it made the menu slow on .110); the code screen is numbers only (on-screen number pad).

## Sound facts (hard-won)
- Message sound = `message.wav` (qvantor "UI Bubble Pop"); friend-online = `online.wav` (same pop pitched up). Credits in README.
- **Any sustained tone is choppy on the Miyoo**; only short pops are clean. Raw ALSA gets `EBUSY`; an OSS player under `libpadsp.so` segfaults in `open`.
- **The message sound still comes about 2 s after the banner** on both Miyoos (user report). Measured on .126: ffplay opens the audio device in 0.06-0.13 s warm and ~0.7 s with a cold cache (ffmpeg libraries reread from the SD card), so ffplay start-up alone does not explain 2 s. An SDL-only player (`miychat --play`) was built and was **slower** (0.5-1.9 s), so it was dropped. The sound now starts first in `notify_as`. Next step if it persists: add timestamps to `msgd.log` (message received / banner drawn / sound started) and compare; suspect the audio server or Syncthing load. Not done yet.

## Envelope icon
One lowest-priority repaint helper per icon (about 3000 checks/s while the menu is drawing over it, every 2 ms when quiet); it stops when the menu is gone or a game starts. The vsync twin is **removed**: with it the menu was slow on .110, and a stuck D-state helper survived restarts. msgd now kills orphaned `msgd` processes on start, so old clients clean up after updating. The menu was confirmed fast on .110 with the icon off; the user has **not yet confirmed** the 0432 helper with the icon on (scroll the menu with the envelope showing). Some flicker while scrolling is accepted. Test-only env: `MIYCHAT_FORCE_RA`, `MIYCHAT_BATTERY_DIR` (dir with `percBat`, optional `status`), `MIYCHAT_WIRELESS` (file in /proc/net/wireless format).

## Open problem: a friend cannot connect
One friend (Mini Plus) reaches the Pi web side (update checks and zip downloads work) but **no chat connection reaches the server**; sign-up says "could not reach server" (old build). Releases since 0115 show the real reason in red and write a `why:` line to `.miychat/msgd.log`. Waiting for him to install a new build and send that line / the last 10 log lines. Server, nginx and fail2ban checked: nothing blocks him.

## Release flow
`NOTES="..." python3 tools/release.py build` then `... publish` (prunes the Pi to 5 zips), then commit and `git push origin onionos`. Server changes are **not** in git: copy `server.py`/`admin.py` to `arty-pi:~/miychat-server/` (back up `server.py` as `server.py.bak-<time>`), then `systemctl --user restart miychat` (ask first). Roll out apps before server changes that old apps cannot handle. Signing key `~/.miychat-release/ota.key` is **not backed up**. Screenshots: run the app with `--script` (`demo`, `key ..`, `event {json}`, `shot name`, `expect screen X`); `make shots` hangs here, don't use it.

## Test status
msgd 54, miychat 30, server 71 tests pass. Known flake: a miychat run now and then fails in the settings/activity test (`activity=game` assertion) and passes on rerun. Verified on devices: pops and the new banner, envelope, status/About, profile rows, battery + WiFi icons, number-pad screen built and installed on .126. **Unverified:** a real emailed code end to end (set the email again on .126 and enter the code on the pad); friend's connection fix; menu speed with the 0432 icon helper; play-time totals with real play (nothing played since 2026-12-10 02:37); apps detection; the "9+" badge; file offer over a game; charging indicator (signal unknown).

## Open / ideas
- Sound delay: add timing logs (above).
- Verify the sign-up email too (currently unverified); the charging bolt needs a charging signal.
- Delete the `miytest` account from the Pi (`admin.py delete miytest`) when done testing.
- Back up the OTA signing key and `db.key`; change the exposed Gmail app password and any password that was typed into a chat session.
- Wake reconnect takes ~20 s after the screen turns on (offered: ping on wake, reconnect after 5 s) - not answered.
- Remove old Rust App/miyoomsg, plaintext DB backup, nginx backup; add a licence file; the pop's Freesound licence is unconfirmed.
- Plans: SpruceOS branch later; emote picker, per-friend online alerts.
