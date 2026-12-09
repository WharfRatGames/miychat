MIYCHAT @VERSION@
Internet messenger for the Miyoo Mini (OnionOS). Chat with friends; messages pop up over RetroArch games.

INSTALL
  1. Unzip this file into the ROOT of the SD card and merge/overwrite folders.
     It adds three things:
       App/Miychat                    the chat app (shows in Apps)
       .miychat/msgd                  background helper that receives messages
       .tmp_update/startup/msgd.sh    starts the helper at boot
  2. Reboot the Miyoo (the WiFi must be on).
  3. Open Apps > Miychat. Log in, or choose Sign up and make an account.

FIRST RUN
  - Sign up with a username (3-16 letters, numbers or _) and a password (6+).
  - Add an email if you want to be able to recover a lost password. Without one it cannot be recovered.
  - You can only message friends: press X on the friends list to send a friend request.
  - Your login is saved on the card, so you only type it once.

CONTROLS
  D-pad move   A select/open   B back   L / R switch friend in a chat   Start confirm   Menu exit
  Friends and chats have a row of buttons at the bottom: press Down past the last friend (or the newest message)
  to reach it, Left/Right to pick (Add friend, Settings / Write, Quick reply, Send file), A to choose, Up to go back.
  Shortcuts: X add friend or send a file, Y settings or quick replies, A in a chat writes a message.
  On the keyboard: A types, B deletes, X space, Y shift, Start sends.

SETTINGS (Y on the friends list)
  Receive messages   ON keeps the helper running in the background (pop-ups while you play)
  Pop-ups, Reply from games, Vibration, Do not disturb, Font (11 to choose from), Recovery email, Check for updates, Log out

POP-UPS
  Over a RetroArch game the message shows as RetroArch text. On any other screen (the OnionOS menu, other
  emulators, other apps) a small "NEW MESSAGE" card is drawn at the top of the screen for about 5 seconds.
  Turn both off with Settings > Pop-ups over games.

REPLYING FROM A GAME
  When a message pops up over a RetroArch game, press L + R together twice (a quick double press) within 15 seconds.
  The game is saved and closed, Miychat opens straight in that chat, and when you leave Miychat
  the game starts again from where you were.
  Turn it off with Settings > Reply from games.

SENDING FILES
  In a chat press X > Send a file... and pick a save, a save state, a ROM or any other file.
  Your friend gets an offer in the chat and must press A (Accept) before anything is sent. They choose
  the folder (a sensible one is suggested), and if the name already exists they pick Keep both / Replace.
  Files go straight from Miyoo to Miyoo with no size limit. If a direct connection is not possible you
  are asked before the Miychat server is used instead (up to 128 MB).
  Only the SD card is used: the App, miyoo, RetroArch and Emu folders and hidden folders are never offered.

UPDATES
  Settings > Check for updates downloads and installs new versions over WiFi (the app
  checks by itself when it starts). Only releases signed by the Miychat author install.

NOTES
  - Pop-ups show over RetroArch games; on other screens a small message card is drawn at the top.
  - Only plain text up to 200 characters; emoji show as ?.

REMOVE
  Delete App/Miychat, .miychat and .tmp_update/startup/msgd.sh from the card.
  (.miychat holds your saved login; deleting it logs you out.)
