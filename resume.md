# Miychat - resume notes (as of 2026-12-10)

Latest release **20261210.0432** (number pad for the email code; envelope icon = one low-priority repaint helper only, the vsync helper is gone and msgd kills stale orphan helpers on start; profiles show "Play time: not counted yet")
(previous: 20261210.0355) (banner in the menu style; WiFi + battery in Friends title, battery from /tmp/percBat; recovery email needs an emailed code; Settings badge on the button corner; sound starts first in msgd)
(previous: 20261210.0237) (branch `onionos` on GitHub WharfRatGames/miychat; published on the Pi builds page, newest 5 zips kept). Pi server running the matching code (play time + profiles live since 2026-12-10 02:37).

## What exists
- **Server** (Pi, user service `miychat`, gitignored `server/`): chat, friends, presence (activity levels, idle, silent-helper = idle), profiles (status 40 / About 160), play-time sessions (`sessions` table, `activity()`: each game once, last played = when closed, total, last 14 days), email recovery, file-offer signalling + 128 MiB relay. Old copies of `server.py` are kept on the Pi as `server.py.bak-<time>`.
- **msgd** (C, background): chat connection, banners, vibration, L+R reply chord, presence from RetroArch **and apps** (process cwd under `/mnt/SDCARD/App`), idle (screen off / 10 min), friend-online alerts, message + online sounds, unread envelope, file transfers (P2P + relay; sender waits 10 min for accept), connection `why:` reasons.
- **App** (SDL 1.2, 640x480): login (B exits), friends list (status lights, scroll arrows, "online - status"), chat, profiles (status, About, Now playing, recent activity with last played / total / 2 weeks, RA button; own profile has Status / About / RA, each opens a view of the current text then **Edit**), exit box ("Leave Miychat?" Stay/Exit), quick replies, send-file flow, Settings, OTA updates.
- Server address is **not** in the source: `tools/server.local` (gitignored) becomes `App/Miychat/server` in releases.

## Decisions to keep
Name Miychat; open sign-ups; messages kept forever; retro look; **mockup (artifact with native-size PNGs) before every new/changed screen**; ask before sudo on the Pi and before each Pi server restart; only chat builds on the public builds page; no DND feature work; README in the zip must not mention encryption; files: only saves/states/ROMs; friend-online alerts off by default and **no colon** in alert cards; sounds must be 48 kHz stereo 16-bit WAV (other rates leave the OnionOS audio server slow/low until reboot); don't pass the server address or personal details to outside services; don't commit secrets.

## Sound facts (hard-won)
- Message sound = `message.wav` (qvantor "UI Bubble Pop"); friend-online = `online.wav` (same pop pitched up). Credits in README.
- **Any sustained tone is choppy on the Miyoo** (bell, vibraphone, plain beep; any length/volume/filter/mono) - only short pops are clean. Not fixable from the helper: raw ALSA gets `EBUSY` (audio service owns it), an OSS player under `libpadsp.so` segfaults in its `open`. A 8000 Hz mono test is untried (risk: leaves the audio server at the wrong rate until reboot; mono at 48 kHz already did that once). `/arty/miyoo-audio-notes.md` has the 8 kHz mono background.
- ffplay starts late when the Miyoo is busy (Syncthing runs on the user's Miyoo and restarts at boot).

## Envelope icon
One low-priority repaint helper (spins 0.25 s after the menu last drew over it, then rests 1 ms); the vsync-woken one only exists where `FBIO_WAITFORVSYNC` works (not on the user's Miyoo). It stops when a game/app starts. Some flicker remains while scrolling the menu (the previous release flickers the same) - accepted. Hidden config `force_retroarch` is now the test-only env `MIYCHAT_FORCE_RA`.

## Open problem: a friend cannot connect
One friend (on a Mini Plus) reaches the Pi web side (update checks and zip downloads OK, so internet, DNS and clock are fine for curl) but **no chat connection ever reaches the server** and sign-up says "could not reach server" (generic = old build). Release 20261210.0115+ shows the real reason in red and writes a `why:` line to `.miychat/msgd.log`. Waiting for him to install the new build and send that line / the last 10 log lines. Server, nginx and fail2ban checked: nothing blocks him (his address was whitelisted in fail2ban and unbanned).

## Release flow
`NOTES="..." python3 tools/release.py build` then `... publish` (also prunes the Pi to 5 zips), `git push origin onionos`. Hand-install on the Miyoo (.126, device user crumbo): `msgd` to `/mnt/SDCARD/.miychat/msgd` (then `kill $(pidof msgd)`), app files to `/mnt/SDCARD/App/Miychat`. Signing key `~/.miychat-release/ota.key` is **not backed up**.

## Test status
msgd 53, miychat 26, server 67 tests pass (one miychat full-suite run failed once and then passed twice: a timing flake in the demo/route tests). Verified on the user's Miyoo: pops, banner + envelope, status/About, profile rows. **Unverified:** friend's connection fix; on-device behaviour of the exit box over time; totals with real play (start counting 2026-12-10); apps detection on a real Miyoo; "9+" badge; file offer over a game.

## Open / ideas
- Delete the `miytest` account from the Pi (`admin.py delete miytest`); the test password lives in the scratchpad.
- Back up OTA signing key and `db.key`; change the exposed Gmail app password and any password that was typed into a chat session.
- Wake reconnect takes ~20 s after the screen turns on (offered: ping on wake, reconnect after 5 s) - not answered.
- Remove old Rust App/miyoomsg, plaintext DB backup, nginx backup; add a licence file; the pop's Freesound licence is unconfirmed.
- Plans: SpruceOS branch later; own sound player (see sound facts); emote picker, per-friend online alerts.
