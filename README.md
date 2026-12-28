# Miychat

**An internet messenger for the Miyoo Mini (OnionOS).** Chat with friends, receive message pop-ups over games, reply without losing your place, and send saves, save states, and ROMs directly between Miyoo devices.

Designed for a 640x480 screen, with a retro pixel interface and D-pad controls.

> **Before you trade Pokemon or use the Pokemon Bank: save inside the game, then quit it.** Why: a trade, deposit or withdrawal changes your **in-game save** (the game's own SAVE menu), not your save states, so a Pokemon you caught since your last in-game save cannot be traded or deposited yet. Afterwards the game starts at its title screen: choose CONTINUE to load your in-game save. Anything you did after your last in-game save is not in it, even if RetroArch or the OnionOS game switcher normally resumes where you left off. Do not load an older save state afterwards: it can undo the change. If that happens, Miychat notices it once the game is closed and asks what to do. Restoring a backup from before a trade or bank move can copy or lose a Pokemon, so Miychat warns you first.

> **Disclaimer: Pokemon trading through saves is experimental.** It edits your game's save file (`.srm`) directly and is untested with many games, cores and situations. **A backup of your save is always made before anything is changed** (`Saves/Trade backups`, the newest 20 per game kept), and nothing is changed if the backup fails. A backup can be put back from the Backups screen. Keep your own copy of saves you care about, and use it at your own risk.

## Features

- **Friends-only chat.** Create an account on your Miyoo, add friends by username, and exchange messages. Each message you send shows whether it was sent, delivered, or read.

- **Group chats.** Choose *New group* on the friends screen, give it a name, and pick friends (up to 12 people in a group). Members can add their own friends, see who is in the group, and leave it from the group's People screen. The names of everyone who has seen your newest message show under it; someone added later is not listed for messages sent before they joined. Group messages pop up like any other message.

- **Mute a chat.** Mute a friend (X on the friends list) or a group (on its People screen). Messages still arrive, without a pop-up, sound, vibration, or envelope icon.

- **Profile icons.** Pick one of 30 pixel-art icons and one of 7 background colors for your profile. Friends see it on their friends list and on your profile.

- **Message pop-ups.** Notifications appear over RetroArch, OnionOS, emulators, and ports, with optional vibration and sound. The screen is restored when the notification disappears.

- **Reply from games.** Press L + R twice after receiving a notification to save and close your game, open the conversation, and resume where you left off.

  **RetroAchievements warning:** Hardcore mode prevents save-state loading, so games cannot resume where they left off. Miychat warns before proceeding, but disabling Reply from games in Settings is recommended when playing in Hardcore mode.

- **File sharing.** Send saves, save states, and ROMs directly to friends. Only supported file types are offered, with additional file-content checks to reject common picture, music, video, program, and document formats, even when renamed. ZIP archives must contain ROMs only. Recipients must accept transfers and choose where files are saved. Direct transfers have no size limit; if the network blocks direct connections, Miychat automatically falls back to server-assisted transfers (up to 750 MB). The server retains no files after delivery.

- **Play together.** Invite online friends to RetroArch Netplay from a profile or chat. Choose Internet (direct connection with relay fallback) or LAN for devices on the same network. Friends need the same game, which the host can send if necessary (up to 64 MB). The host can also provide a compatible Netplay core if the recipient is missing it or has a different version. Transferred cores are temporary, used for that game, and removed afterward without modifying the recipient's RetroArch installation. Game Boy and Game Boy Color games with a multiplayer mode (Mario Tennis, for example) work too: for cores that emulate two linked machines (TGB Dual, SameDuck) Miychat turns the link cable on and gives each player their own machine, so there is nothing to set up. Game Boy Advance link play is not possible with the Netplay cores available on the Miyoo.

- **Pokemon trading (Game Boy Gen 1 and Gen 2).** **Save inside the game first: a trade uses your in-game save, and the game starts from it afterwards.** Experimentally trade one Pokemon between Red, Blue, Yellow, Gold, Silver, and Crystal saves, including Gen 1 with Gen 2 under the Time Capsule rules (a Gen 2 only Pokemon, a held item, or a move above 165 cannot go into a Gen 1 game, and the list shows why). Choose *Trade* on a friend's profile (or X on the friends list), pick a game and a Pokemon, and your friend picks one to give back; **both of you confirm** before the saves are updated at the same moment, with a short link-beam scene and sound while it happens. Nothing goes over a link cable or Netplay, so RetroAchievements hardcore mode is not affected. Trades work directly on `.srm` files, so any core works. The game must be closed, and both players must use the same game language. You choose whether a received Pokemon joins your party or goes into a PC box (a full party uses a box). Trade evolutions happen as in the real games (including King's Rock, Metal Coat, Dragon Scale, and Up-Grade). Offers stay open for seven days, so players don't need to be online at the same time. Both players need a current Miychat; a friend on an older version is told to update first.

  Trading modifies save files directly and is experimental. Both saves are backed up to `Saves/Trade backups` before any change, and the new save is backed up right after it (the newest 20 backups per game are kept). If a backup fails, nothing is changed. Before each trade, every Pokemon in your Pokemon saves is listed with its stats in `Saves/Trade backups/Checks` (the newest 60 lists per game are kept), and the save is only written if nothing but the traded Pokemon changes; the file is then read back and compared again. Trades are validated before writing and rolled back on both sides if either save update fails. Backups can be restored from the Backups screen (X on the games screen), which also backs up the current save first. If you moved Pokemon after that backup, Miychat does those moves again in the restored save: a Pokemon is only taken out when it is confirmed to be somewhere else, otherwise it stays. **If a Pokemon goes missing** (for example after an older save was loaded), Miychat asks about it and can put it into your bank. **Save states:** RetroArch (and the OnionOS game switcher) can load an old automatic save state when a game starts, which would put the old Pokemon back. After a trade or a restore, Miychat sets that game's automatic save state aside (`.state.auto.before-trade`), and if a game still writes the old save back, Miychat puts the traded save back once the game is closed. Do not load an older save state slot after a trade. Keep separate copies of important saves and use trading at your own risk.

- **Pokemon Bank (Game Boy Gen 1 and Gen 2).** **Save inside the game first: the bank uses your in-game save, and the game starts from it afterwards.** Keep up to 100 Pokemon outside your games: open your own profile and choose *Bank*. Deposit from Red, Blue, Yellow, Gold, Silver, or Crystal, and withdraw later into any of them that can take the Pokemon, into the party or a PC box. A Pokemon is only removed from one place once it is safe in the other, also when the connection or the power is lost halfway. If Miychat cannot tell where it ended up, it stays in the bank, so you may have two rather than none. The same backups and checks as for trades apply, and it is just as experimental.

  **Trading with the bank.** You can give a Pokemon from your bank and put the new one in your bank or a game. If both sides of your trade are the bank, your games are not touched. An offered Pokemon is reserved in your bank until the trade is done or cancelled. Your friend needs a current Miychat too.

- **Friend menu.** Press X on a friend (on the list or on their profile) for a menu with Chat, Quick reply, Send file, Play together, Trade Pokemon, RetroAchievements, View profile, and Remove friend. Selected items are shown with a dark blue bar.
- **Friend profiles.** View custom statuses (40 characters), About text (160), current activity, recent games and apps, and RetroAchievements profiles. Recent activity includes last-played times and playtime totals, including the last two weeks. Playtime tracking began December 10, 2026; earlier activity is not counted. Edit your own status and About text through Friends > My profile.

- **Friend activity and privacy.** See who is online, idle, or offline, what friends are playing, and their recent activity. Choose what others can see: everything, game only, online only, or invisible. Sort friends by online status, current game, unread messages, or name. Every screen shows the battery level in its title bar, and the friends screen also shows WiFi signal bars.

- **Charging like a 2000s phone.** While Miychat is open, plugging in the charger shows a green LCD-style pop-up for 4 seconds with a short chirp, and the small battery keeps filling up bar by bar. At 100% it says "Battery full" with a little tune. "Charging sounds" in Settings turns the sounds off.

- **Friend notifications.** Optional alerts when friends come online or start playing a game. Unread message counts appear in an envelope icon beside the battery on the OnionOS menu.

- **D-pad friendly.** Friends and chats have a bar of buttons at the bottom, with X/Y shortcuts that still work. Buttons you can move between show a blue selection bar. Remove a friend from their profile with X (a confirmation asks first); both sides lose the friendship but can add each other again later.

- **Customizable interface.** Choose from 11 fonts, including Share Tech Mono (default). Long filenames wrap, game titles remain visible, and button hints adjust to fit the screen. Quick replies are editable.

- **Connection diagnostics.** Sign-in and registration errors explain common problems, including missing internet, server errors, incorrect device clocks, and certificate issues. If the background helper (`msgd`) cannot be reached, Miychat says whether the helper, startup script, or connection is missing. Additional details and the Miyoo's date are recorded in `.miychat/msgd.log`. If the helper or its startup script goes missing from the SD card, Miychat puts it back the next time you open the app.

- **Recovery email verification.** Adding or changing a recovery email requires a six-digit verification code sent to the new address. Codes expire after 15 minutes and allow five attempts. The previous address remains active until verification succeeds.

- **Local time.** Displayed times use your local time zone, even if the Miyoo's clock is incorrect.

- **Over-the-air updates.** Miychat checks for signed releases at startup, before login. Install an update or skip it and continue. Updates can also be checked manually through Settings. Only releases signed by the author are accepted.

- **Additional settings.** Do Not Disturb, quiet hours, vibration, message sounds, charging sounds, and optional startup at boot.

- **Syncthing setting.** If you sync saves and states with Syncthing, "Syncthing skips trade files" in Settings keeps the `*.before-trade*` files that a trade sets aside (the game's automatic save state) out of the sync, by adding one line to the `.stignore` of the synced saves and states folders on that device. Turning it off removes the line again.

## How it fits together

| Part | What it is |
|---|---|
| `miychat/` | The app: C + SDL 1.2, screens, bitmap-font renderer, OTA updater. Shows up under Apps. |
| `msgd/` | The background helper (C): keeps the connection to the server, shows pop-ups and banners, vibrates, watches the L+R chord, and runs file transfers while the app is closed. The app talks to it over a local socket. |

The chat server is a separate piece and is not part of this repository. Features that need it (Play together and Pokemon trading, for example) only work with a server that supports them. The app and helper find it through a small text file, `App/Miychat/server`, that is added when a release is built (it is not in the source): `host=` and `path=` for the chat connection and `ota=` for the update address. The release script that writes it is not part of this repository.

## Install on a Miyoo Mini

1. Extract the release ZIP to the SD card root (`/mnt/SDCARD` on the Miyoo), merging folders. It adds `App/Miychat`, `.miychat/msgd` and `.tmp_update/startup/msgd.sh`. (The release script that makes the zip is not part of this repository.)
2. Reboot with WiFi on, open **Apps > Miychat**, and log in or sign up.

Controls: D-pad move, **A** select, **B** back, **L / R** switch friend in a chat, **Menu** exit. Full instructions are in `miychat/dist-files/README.txt`.

## Building

Cross-compiling uses the `aemiii91/miyoomini-toolchain` Docker image.

```sh
# helper (needs a one-time dependency build first)
cd msgd && ./deps/build-mbedtls.sh && ./build.sh        # -> msgd/dist/msgd

# app
cd miychat && ./build-miyoo.sh                          # -> miychat/dist/App/Miychat

# native build for tests on a PC (the app tests need the native helper too)
cd msgd && ./deps/build-native.sh && ./build-native.sh
cd ../miychat && make build/miychat-native build/fonts.dat
python3 -m unittest discover -s tests
```

Releases (zip and signed OTA manifest) are assembled by a release script that is not part of this repository; signing needs your own key.

## Fonts

Bundled under the SIL Open Font License: Share Tech Mono, VT323, Jersey 10, Jersey 15, Pixelify Sans, Handjet, Bitcount, DotGothic16, Micro 5, Silkscreen, Press Start 2P, and Exo (used for the pop-up card).

## Disclaimer

Miychat is a messenger and a way to move files between your own devices and your friends'. **You are responsible for everything you send and receive.** Only share files you have the legal right to share - for example your own save games and save states, and ROMs you own or are otherwise allowed to copy. Do not use Miychat to share copyrighted material without permission or anything else that is illegal where you live. The Miychat authors do not host, review or distribute user files, take no responsibility for what users share, and provide the software as is, with no warranty. Receivers must always accept a file before it is saved, and should only accept files from people they trust.

Credits: the message sound is "UI Bubble Pop" by qvantor (freesound.org, sound 878245); the friend-online sound is the same pop, pitched up.
IP geolocation data (used on the server, offline, to pick each device's time zone) by [DB-IP.com](https://db-ip.com), IP to City Lite, CC BY 4.0.
