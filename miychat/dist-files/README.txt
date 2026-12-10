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
  Shortcuts: X add friend or send a file, A in a chat writes a message, Y quick replies (in a chat) or sort the friends list.
  On the keyboard: A types, B deletes, X space, Y shift, Start sends.

SETTINGS (Y on the friends list)
  Receive messages   ON keeps the helper running in the background (pop-ups while you play)
  Pop-ups, Reply from games, Vibration, Do not disturb, Font (11 to choose from), Recovery email, Check for updates, Log out

FRIEND ACTIVITY
  The friends list shows who is online and which game they are playing (name, system, how long). Press Right on a
  friend for their profile: what they play now and their last games. Y sorts the list (online / playing / unread / A-Z).
  Settings > Who sees my games chooses what your friends see: Everything, Game only, Online only or Invisible.
  The game name comes from RetroArch (the helper asks it every 10 seconds while a game is running).

POP-UPS
  A message shows as a small "NEW MESSAGE" card at the top of the screen, over games, the OnionOS menu and other apps,
  for about 5 seconds (and the Miyoo buzzes if Vibration is on). Turn both off with Settings > Pop-ups over games / Vibration.

REPLYING FROM A GAME
  When a message pops up over a RetroArch game, press L + R together twice (a quick double press) within 15 seconds.
  The game is saved and closed, Miychat opens straight in that chat, and when you leave Miychat
  the game starts again from where you were.
  Turn it off with Settings > Reply from games.
  NOT ADVISED WITH HARDCORE ACHIEVEMENTS: hardcore mode blocks loading save states, so the game cannot be
  put back where you left it - it starts again from power on and the progress since your last in-game save is lost.
  Miychat warns first (press L + R twice again to confirm). For hardcore play, switch Reply from games off.

SENDING FILES
  YOU ARE RESPONSIBLE FOR WHAT YOU SHARE. Only send files you have the legal right to send (your own saves and
  states, ROMs you own or may copy). The makers of Miychat take no responsibility for what users send or receive.
  In a chat press X > Send a file... and pick a save, a save state or a ROM.
  Only those can be sent: save files (.srm .sav ...), save states (.state, .state1 ...) and ROMs (.gba .nes .sfc .zip ...).
  Miychat also looks inside: a picture, song, video or program renamed to a save/ROM name is refused, and a .zip
  must contain only ROMs.
  Your friend gets an offer in the chat and must press A (Accept) before anything is sent. They choose
  the folder (a sensible one is suggested), and if the name already exists they pick Keep both / Replace.
  Files go straight from Miyoo to Miyoo with no size limit. If a direct connection is not possible you
  are asked before the Miychat server is used instead (up to 128 MB).
  Only the SD card is used: the App, miyoo, RetroArch and Emu folders and hidden folders are never offered.

UPDATES
  Settings > Check for updates downloads and installs new versions over WiFi (the app
  checks by itself when it starts). Only releases signed by the Miychat author install.

NOTES
  - Only plain text up to 200 characters; emoji show as ?.

REMOVE
  Delete App/Miychat, .miychat and .tmp_update/startup/msgd.sh from the card.
  (.miychat holds your saved login; deleting it logs you out.)

Credits: the message sound is "UI Bubble Pop" by qvantor (freesound.org, sound 878245); the friend-online sound is the same pop, pitched up.
