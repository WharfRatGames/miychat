MIYCHAT @VERSION@
Internet messenger for the Miyoo Mini (OnionOS). Chat with friends; messages pop up over RetroArch games.

INSTALL
  1. Extract the release ZIP to the SD card root (/mnt/SDCARD on the Miyoo), merging folders.
     It adds three things:
       App/Miychat                    the chat app (shows in Apps)
       .miychat/msgd                  background helper that receives messages
       .tmp_update/startup/msgd.sh    starts the helper at boot
  2. Reboot the Miyoo (the WiFi must be on).
  3. Open Apps > Miychat. Log in, or choose Sign up and make an account.

FIRST RUN
  - Sign up with a username (3-16 letters, numbers or _) and a password (6+).
  - Add an email if you want to be able to recover a lost password. Without one it cannot be recovered.
    (A new or changed recovery email in Settings is mailed a 6-digit code: enter it on the number pad to confirm.
    The old address stays until you do.)
  - You can only message friends: press X on the friends list to send a friend request.
  - Your login is saved on the card, so you only type it once.

BEFORE YOU TRADE POKEMON OR USE THE BANK: SAVE INSIDE THE GAME
  Why: a trade, deposit or withdrawal changes your IN-GAME save (the game's own SAVE menu), not your save states.
  A Pokemon you caught since your last in-game save cannot be traded or deposited yet.
  1. Open the game, choose SAVE in its menu, then quit the game.
  2. Trade in Miychat, or open your own profile and choose Bank (up to 100 Pokemon).
  3. Start the game and choose CONTINUE. It loads your last in-game save, with the change in it.
  Anything you did after your last in-game save is not in it, even if your games normally resume where you left off.
  Do not load an older save state afterwards: it can undo it. Miychat then asks what to do.
  If you restore an older backup while you are online, your later trades and bank moves are done again in it.
  If a Pokemon is missing, Miychat asks and can put it into your bank.
  Trading and the bank are experimental. Your save is backed up first (Saves/Trade backups).
  A list of all your Pokemon and their stats, before and after, is in Saves/Trade backups/Checks.

CONTROLS
  D-pad move   A select/open   B back   L / R switch friend in a chat   Start confirm   Menu exit
  Friends and chats have a row of buttons at the bottom: press Down past the last friend (or the newest message)
  to reach it, Left/Right to pick (Add friend, Settings / Write, Quick reply, Send file), A to choose, Up to go back.
  Shortcuts: X add friend or send a file, A in a chat writes a message, Y quick replies (in a chat) or sort the friends list.
  On the keyboard: A types, B deletes (on an empty box B goes back), X space, Y shift, Start sends.

SETTINGS (Y on the friends list)
  Receive messages   ON keeps the helper running in the background (pop-ups while you play)
  Pop-ups, Reply from games, Vibration, Do not disturb, Message sound, Charging sounds, Font (11 to choose from), Recovery email (confirmed with a code by email), Check for updates, Log out

TITLE BAR
  Every screen shows the battery; its % is there when there is room. The friends screen also shows WiFi bars.
  They are hidden if the Miyoo reports nothing.

CHARGING
  Plug in the charger while Miychat is open: a green "Charging" pop-up shows for 4 seconds with a chirp (any button closes it),
  and the small battery fills up bar by bar. At 100% it says "Battery full" with a little tune.
  Settings > Charging sounds turns the sounds off.

FRIEND ACTIVITY
  The friends list shows who is online and which game they are playing (name, system, how long). Press Right on a
  friend (online or offline) for their profile: their status and About, what they play now, and their recent games and apps,
  each listed once with when it was last played (from when it was closed), the total time played and the last two weeks.
  Time is counted from the day the server started recording (10 Dec 2026); older games show "Play time: not counted yet". Y sorts the list (online / playing / unread / A-Z).
  Your own profile (Friends > My profile) has Status and About: pick one to see the current text, then Edit.
  Settings > Who sees my games chooses what your friends see: Everything, Game only, Online only or Invisible.
  The game name comes from RetroArch (the helper asks it every 10 seconds while a game is running).

GROUP CHATS
  Choose New group on the friends screen, name it and pick friends (up to 12 people). The group's People screen shows who
  is in it, adds a friend, mutes the group or leaves it.
  Mute a friend with X on the friends list: messages still arrive, without a pop-up, sound, buzz or envelope icon.

PROFILE ICON
  Friends > My profile: pick one of 30 icons and a background color. Your friends see it.

LEAVING
  B or Menu on the friends screen asks "Leave Miychat?": Stay (default) or Exit. Pop-ups keep working after you exit.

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
  Your friend gets a "File offer" screen on top of whatever they are doing in Miychat (or as soon as they open
  the app, after seeing the pop-up) and must press A (Accept) before anything is sent. B declines, X means Later. They choose
  the folder (a sensible one is suggested), and if the name already exists they pick Keep both / Replace.
  Files go straight from Miyoo to Miyoo with no size limit. If a direct connection is not possible the
  Miychat server carries the file instead (up to 750 MB) and deletes it as soon as it has arrived.
  Only the SD card is used: the App, miyoo, RetroArch and Emu folders and hidden folders are never offered.

PLAYING TOGETHER
  Open an online friend's profile (or a chat, then X) and choose Play together. Pick the game, then choose
  Internet (a direct connection first, otherwise a relay) or LAN (on same network) when you are both on the same Wi-Fi:
  LAN is the fastest. The game opens in RetroArch Netplay. Your friend gets an invitation (a pop-up, and a screen in
  Miychat) and needs the same game file. If they do not have it, they can press "Get the game and join" and your Miyoo
  sends its copy (up to 64 MB) into their Roms folder. If their RetroArch core for that system is missing
  or a different version, they can press "Get the core and join": your Miyoo sends its core for that one game only,
  it is kept in a temporary folder and deleted when the game ends, and nothing is installed into RetroArch.
  Play together needs a Netplay core for the system (the ones OnionOS lists for Netplay).

REMOVING A FRIEND
  Open the friend's profile and press X. You are asked first ("No, keep" is selected). Removing works on both sides at
  once; you can add each other again later.

CAN'T CONNECT?
  Sign-in and sign-up say why in red: no internet / can't find the server (check WiFi), can't connect, certificate
  dates (the Miyoo's clock is wrong: set the date in OnionOS), or the server refused. The same reason, with the Miyoo's
  date, is written to .miychat/msgd.log on a line starting "why:" - send the last lines of that file if you need help.
  Restart the Miyoo after installing or updating so the background helper starts.
  "Waiting for the message helper" stays on screen? The screen says why. Usually the hidden .miychat folder was not copied
  to the SD card: copy the whole zip contents (App, .miychat and .tmp_update) to the card root, then restart.

UPDATES
  When the app starts it checks for a new version; if one exists an "Update available" screen comes up first (also before you
  log in): A installs it, B (Not now) carries on. Settings > Check for updates does the same any time. Only releases signed by the Miychat author install.

NOTES
  - Only plain text up to 200 characters; emoji show as ?.

REMOVE
  Delete App/Miychat, .miychat and .tmp_update/startup/msgd.sh from the card.
  (.miychat holds your saved login; deleting it logs you out.)

Credits: the message sound is "UI Bubble Pop" by qvantor (freesound.org, sound 878245); the friend-online sound is the same pop, pitched up.
