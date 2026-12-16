# Miychat

**An internet messenger for the Miyoo Mini (OnionOS).** Chat with your friends from the handheld, get message pop-ups over your games, reply without losing your place, and send saves, save states and ROMs straight from one Miyoo to another.

Retro pixel look, made for a 640x480 screen and a D-pad.

> **Disclaimer: Pokemon trading through saves is experimental and barely tested.** It edits your game's save file (`.srm`) directly. So far it has been tried on real Miyoos with one trade only (Red for Red); Blue, Yellow, other cores, trade evolutions and the undo after a failed write have only been tried with made-up saves on a PC. **A backup of your save is always made before anything is changed** (`Saves/Trade backups`, the newest 10 per game kept), and nothing is changed if the backup fails. A backup can be put back from the Backups screen. Keep your own copy of saves you care about, and use it at your own risk.

## Features

- **Friends-only chat.** Sign up with a username and password, add friends by name, and talk in simple text conversations with delivery and read ticks.
- **Message pop-ups on any screen.** A small "NEW MESSAGE" card (blue header strip, light panel, dark pixel border, in the same style as the app's own screens) is drawn at the top of the screen over RetroArch, the OnionOS menu, other emulators and ports, with a buzz if vibration is on. The sound starts first, before the card is drawn. The card puts the picture back when it goes away.
- **Reply from a game.** Press **L + R** twice after a pop-up: the game is saved and closed, Miychat opens in that chat, and the game starts again from where you left it when you leave the app.
  > **Not advised with RetroAchievements hardcore mode.** Hardcore mode blocks loading save states, so the game cannot be put back where you left it: it starts again from power on and all progress since your last in-game save is lost. Miychat warns you first (press L + R twice again to confirm), but it is best to turn off *Reply from games* (Settings) for hardcore play.
- **File sharing.** Send saves, save states and ROMs to a friend (nothing else - only save, state and ROM file names are offered, and common picture, music, video, program and document formats are refused even when renamed - a safeguard that checks the file's first bytes, not a guarantee that no other kind of file can pass; a .zip must hold only ROMs). They get an offer in the chat and must accept before anything moves. Files go straight from Miyoo to Miyoo when they can (no size limit). If a Wi-Fi network blocks that, the app carries on by itself (files up to 750 MB; the server keeps nothing once the receiver has the file). The screens only say Sending or Receiving. The receiver picks the folder and what to do if the name already exists.
- **Play together.** Invite an online friend to a game (friend's profile or a chat: *Play together*). Pick the game, then choose **Internet** (direct connection first, a relay if your router refuses) or **LAN (on same network)** for the fastest link when you are on the same Wi-Fi. The game starts in RetroArch Netplay on your Miyoo; your friend gets an invitation and needs the same game file. If they do not have it they can press *Get the game and join* and the host sends its copy (up to 64 MB) into their Roms folder. The host can also choose which installed core to use (only ones that can do Netplay are listed). If their RetroArch core is missing or a different version they can press *Get the core and join*: the host sends its core for that one game only, it is kept in a temporary folder and deleted afterwards, and nothing is installed into RetroArch.
- **D-pad friendly.** Friends and chats have a bar of buttons at the bottom (Add friend, Settings / Write, Quick reply, Send file) alongside the X / Y shortcuts. Quick replies are editable.
- **Remove a friend.** On a friend's profile press **X**; a confirmation asks first ("No, keep" is selected). Removing ends the friendship on both sides at once; you can add each other again later.
- **Clear selection.** Buttons you can move between (File offer, Cancel on transfers, Remove friend) show a blue bar across the selected button.
- **Wide fonts.** Text in every font, including the wide Press Start 2P, is checked for cut-off and overlap: long file names wrap, button hints shorten when they do not fit, and the screens show full game names.
- **Helper not running.** If the background helper (`msgd`) cannot be reached the app says why (helper file missing, boot starter missing, or the last line of `msgd.log`).
- **Trade Pokemon (Game Boy Gen 1).** **Experimental, barely tested: it edits the save file directly. A backup of the save is always made before any change (newest 10 kept in `Saves/Trade backups`), and nothing is changed if the backup fails. Keep your own copy of important saves; use at your own risk.** *Trade* on a friend's profile swaps one Pokemon between your saves, for Red, Blue and Yellow. Nothing goes over a link cable or Netplay, so RetroAchievements hardcore is not affected, and your friend can answer later (an offer stays open for 7 days). You pick a game and a Pokemon, your friend picks one to give back, you confirm, and both Miyoos write their save at the same moment. It works on the `.srm` file itself, so any core is fine; the game has to be closed. Your save is backed up first (Saves/Trade backups, the newest 10 per game are kept; X on the games screen lists them and puts one back, after backing up the current save first), the trade is checked before anything is written and undone on both sides if one side fails. While the save is written a short link-beam scene plays. The Pokemon you receive goes into a PC box; Kadabra, Machoke, Graveler and Haunter evolve as they do on a real trade. Only Pokemon games in the same language can trade.
- **Profiles.** Each friend has a profile (offline friends too): a custom status (40 characters), an About text (160), what they are playing now, their recent games and apps, and a button to open their RetroAchievements. Each recent game or app appears once, with when it was last played (counted from when it was closed, or "playing now"), the total time played and the time in the last two weeks (counted from when the server started recording, 2026-12-10; games played before that show "Play time: not counted yet"). You edit your own status and About from your own profile (Friends > My profile): pick Status or About to see the current text, then Edit.
- **Status lights.** Round lights show who is online (green), idle (yellow: screen off or no button for 10 minutes) or offline (red), next to the status text on chats and profiles.
- **Friend activity.** The friends list shows who is online and what they are playing (read from RetroArch), sorted online-first / playing-first / unread-first / A-Z, with a profile showing their recent games. You choose who sees your games: everything, game only, online only or invisible.
- **Unread envelope on the menu.** A small envelope with a count sits next to the battery on the OnionOS menu while you have unread messages (Settings: *Unread icon on menu*). One low-priority helper repaints it; the menu stays fast.
- **Battery and WiFi in the title bar.** The friends screen shows WiFi signal bars (1-4, red when weakest, dark when not connected) and the battery level with a percentage (red at 20% or less) to the left of the "N online" text. The battery comes from the file OnionOS keeps (`/tmp/percBat`), the signal from `/proc/net/wireless`; either is hidden if the device reports nothing.
- **Recovery email needs a code.** Setting or changing the recovery email (Settings) mails a 6-digit code to the new address; it is only saved after you enter the code on the Verify email screen (number pad, six boxes; 15 minutes, 5 tries, resend with X). Until then the old address stays. Removing the email needs no code.
- **Friend online alerts.** Optional card ("Name is online" / "Name is playing Game") when a friend connects or wakes from sleep (Settings, off by default).
- **Message sound.** A short pop with each message pop-up, and a higher-pitched pop for friend-online alerts (Settings: *Message sound*), played through the OnionOS audio server. Sustained tones (a bell, a vibraphone, a plain beep) come out choppy on the Miyoo, so only short percussive sounds are used.
- **Leaving asks first.** B or Menu on the friends screen shows "Leave Miychat? Close the app?" with Stay (default) and Exit.
- **Says why it cannot connect.** A failed sign-in or sign-up shows the reason (no internet, server not found, wrong Miyoo clock, certificate problem); the same reason, with the Miyoo's date, goes to `.miychat/msgd.log` on a "why:" line. Certificate dates are ignored when the Miyoo's clock is behind the build date.
- **Local time.** Times show in your time zone even if the Miyoo's own clock is wrong.
- **11 fonts** to choose from in Settings (Share Tech Mono by default).
- **Over-the-air updates.** When the app starts it checks for a new version; if there is one, an *Update available* screen comes up first (even before you log in, or if you have no account): **A** installs, **B** (Not now) carries on. Settings > Check for updates does the same on demand. Releases are signed; only the author's signed releases install.
- **Do not disturb**, quiet hours, vibration, and optional start at boot.

## Screenshots

Message banner over the OnionOS menu (the menu is a photo of the real screen; the card is the helper's own 640x480 rendering of the banner):

![Message banner over the OnionOS menu](docs/screenshots/banner-over-menu.png)

In the app:

| Friends | Friends, action bar selected |
|---|---|
| ![Friends](docs/screenshots/friends.png) | ![Friends with the button bar selected](docs/screenshots/friends-buttons.png) |

| Chat | Chat, action bar |
|---|---|
| ![Chat](docs/screenshots/chat.png) | ![Chat with the button bar](docs/screenshots/chat-buttons.png) |

| Incoming file offer | File arriving |
|---|---|
| ![A friend offers a file](docs/screenshots/chat-file-offer.png) | ![A file being received](docs/screenshots/chat-file-progress.png) |

| Send menu | Quick replies | Settings |
|---|---|---|
| ![Send menu](docs/screenshots/send-menu.png) | ![Quick replies](docs/screenshots/quick-replies.png) | ![Settings](docs/screenshots/settings.png) |

| Verify the recovery email |
|---|
| ![Email code with number pad](docs/screenshots/email-code.png) |

## How it fits together

| Part | What it is |
|---|---|
| `miychat/` | The app: C + SDL 1.2, screens, bitmap-font renderer, OTA updater. Shows up under Apps. |
| `msgd/` | The background helper (C): keeps the connection to the server, shows pop-ups and banners, vibrates, watches the L+R chord, and runs file transfers while the app is closed. The app talks to it over a local socket. |

The chat server is a separate piece and is not part of this repository. The app and helper find it through a small text file, `App/Miychat/server`, that is added when a release is built (it is not in the source): `host=` and `path=` for the chat connection and `ota=` for the update address.  The release script that writes it is not part of this repository.

## Install on a Miyoo Mini

1. Get a release zip (the release script, not included here, makes one) and unzip it into the **root of the SD card**, merging folders. It adds `App/Miychat`, `.miychat/msgd` and `.tmp_update/startup/msgd.sh`.
2. Reboot with WiFi on, open **Apps > Miychat**, and log in or sign up.

Controls: D-pad move, **A** select, **B** back, **L / R** switch friend in a chat, **Menu** exit. Full instructions are in `miychat/dist-files/README.txt`.

## Building

Cross-compiling uses the `aemiii91/miyoomini-toolchain` Docker image.

```sh
# helper (needs a one-time dependency build first)
cd msgd && ./deps/build-mbedtls.sh && ./build.sh        # -> msgd/dist/msgd

# app
cd miychat && ./build-miyoo.sh                          # -> miychat/dist/App/Miychat

# native build for tests on a PC
cd msgd && ./deps/build-native.sh && ./build-native.sh
cd ../miychat && make
python3 -m unittest discover -s tests
```

Releases (zip and signed OTA manifest) are assembled by a release script that is not part of this repository; signing needs your own key.

## Fonts

Bundled under the SIL Open Font License: Share Tech Mono, VT323, Jersey 10, Jersey 15, Pixelify Sans, Handjet, Bitcount, DotGothic16, Micro 5, Silkscreen, Press Start 2P, and Exo (used for the pop-up card).

## Disclaimer

Miychat is a messenger and a way to move files between your own devices and your friends'. **You are responsible for everything you send and receive.** Only share files you have the legal right to share - for example your own save games and save states, and ROMs you own or are otherwise allowed to copy. Do not use Miychat to share copyrighted material without permission or anything else that is illegal where you live. The Miychat authors do not host, review or distribute user files, take no responsibility for what users share, and provide the software as is, with no warranty. Receivers must always accept a file before it is saved, and should only accept files from people they trust.

Credits: the message sound is "UI Bubble Pop" by qvantor (freesound.org, sound 878245); the friend-online sound is the same pop, pitched up.
IP geolocation data (used on the server, offline, to pick each device's time zone) by [DB-IP.com](https://db-ip.com), IP to City Lite, CC BY 4.0.
