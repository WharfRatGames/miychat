# Miychat - resume notes (as of 2026-12-09)

Latest release **20261209.0937** (pushed to GitHub WharfRatGames/miychat, published on the Pi builds page).

## What exists
- **Server** (Pi, user service `miychat`, gitignored `server/`): chat, friends, presence with activity levels, recent games, email recovery, file-offer signalling + 128 MiB relay.
- **msgd** (C, background): chat connection, banners, vibration, L+R reply chord (hardcore warning), presence from RetroArch, file transfers (P2P + relay, type/content checks), unread envelope on the OnionOS menu, friend-online alerts, message chime.
- **App** (SDL 1.2): login, friends list with activity + profile, chat, quick replies, send-file flow, Settings (receive, pop-ups, reply from games, vibration, DND, unread icon, message sound, friend online alerts, who sees my games, font, recovery email, updates), OTA updates (auto-restart).
- Server address is **not** in the source: `tools/server.local` (gitignored) becomes `App/Miychat/server` in releases. Git history was rewritten once to remove it.

## Decisions to keep
Name Miychat; open sign-ups; messages kept forever; retro look; mockup before every new screen; ask before sudo on the Pi and before each Pi server restart; only chat builds on the public builds page; no DND feature work; README in the zip must not mention encryption; files: only saves/states/ROMs with content checks; friend-online alerts off by default and **no colon** in alert cards; chime must be 48 kHz stereo (other rates make the OnionOS menu sounds slow/low until reboot).

## Release flow
`NOTES="..." python3 tools/release.py build` then `... publish`; `git push origin main`. Signing key `~/.miychat-release/ota.key` is **not backed up**.

## Test status
msgd 26 tests, miychat 23 tests, server 61+ tests pass. Verified on Miyoo .126 (crumbo): icon steady in the menu, friend-online card, chime + banner. **Unverified:** on-device OTA of the newest release, update on .110, FILE OFFER card over a game, "9+" badge, friend activity across two real devices, chime on other devices.

## Open / ideas
- Delete the `miytest` account from the Pi when testing is done (`admin.py delete miytest`).
- Back up OTA signing key and `db.key`; change the exposed Gmail app password.
- Remove old Rust App/miyoomsg, plaintext DB backup, nginx backup; add a licence file; confirm the chime's Freesound licence.
- Offered: D-pad action bars already shipped; emote picker, quick-reply editor, per-friend online alerts, SpruceOS package (dropped for now).
- If the icon ever flickers again: draw it natively in the user's custom MainUI instead.
