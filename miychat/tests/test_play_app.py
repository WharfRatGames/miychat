"""Miychat Play through the real app (headless) + real msgd + real server + fake RetroArch/lobby.
Run: see test_app.py (needs build/miychat-native and ../msgd/msgd-native)."""
import asyncio, hashlib, os, sys, unittest

HERE = os.path.dirname(os.path.abspath(__file__)); ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE); sys.path.insert(0, os.path.join(ROOT, "..", "msgd", "tests"))
from test_app import AppBase, LOGIN  # noqa: E402
import test_files_app as TF  # noqa: E402
from test_play import FAKE_RA, Lobby  # noqa: E402
from client import WSClient  # noqa: E402

CORE = "snes9x2005_libretro.so"
GAME = "Turtles in Time (USA)"


class PlayApp(TF.TestFilesApp):                       # crumbo (the app) is friends with bob (a real msgd + FakeApp)
    async def asyncSetUp(self):
        os.environ["MIYCHAT_PLAY_TEST"] = "1"; os.environ["MIYCHAT_RA_VERSION"] = "1.22.2"; os.environ["MIYCHAT_LAN_IP"] = "10.1.2.3/24"
        self.lobby = Lobby(None, None, True)
        os.environ["MIYCHAT_LOBBY"] = "127.0.0.1:%d" % self.lobby.port
        await super().asyncSetUp()
        self.lobby.dir = self.dir
        r = self.root
        for d in ("Roms/SFC", "RetroArch/.retroarch/cores", ".tmp_update/config"): os.makedirs(r + "/" + d, exist_ok=True)
        open(r + "/RetroArch/.retroarch/cores/" + CORE, "wb").write(b"core")
        open(r + "/.tmp_update/config/netplay_cores.conf", "w").write("Rom_Folder_Name;Core_Filename;Core_Config_Folder;CPUspeed;\nSFC;%s;Snes9x 2005;1500;\nGBA;gpsp_libretro.so;\nPS;none;\n" % CORE)
        ra = r + "/RetroArch/retroarch"; open(ra, "w").write(FAKE_RA % {"dir": self.dir, "root": r}); os.chmod(ra, 0o755)

    async def asyncTearDown(self):
        self.lobby.stop(); os.environ.pop("MIYCHAT_PLAY_TEST", None); os.environ.pop("MIYCHAT_RA_VERSION", None); os.environ.pop("MIYCHAT_LAN_IP", None); os.environ.pop("MIYCHAT_LOBBY", None)
        pf = self.dir + "/play_ra.pid"
        if os.path.exists(pf):
            try: os.kill(int(open(pf).read()), 9)
            except (OSError, ValueError): pass
        await super().asyncTearDown()

    def ra_args(self):
        p = self.root + "/ra_args.log"
        return open(p).read().strip().splitlines() if os.path.exists(p) else []

    async def ra_started(self):                     # the game starts in its own process, so it can be a moment behind the invitation
        for _ in range(200):
            if self.ra_args(): return self.ra_args()[0]
            await asyncio.sleep(0.05)
        self.fail("RetroArch was never started")

    async def bob_ws(self):                         # a second connection of bob, to send invitations to crumbo the way a host's msgd would
        c = await WSClient.connect(self.url); self.clients.append(c)
        await c.send({"t": "login", "user": "bob", "pass": "secret123"})
        while (await c.recv(10))["t"] != "auth_ok": pass
        return c

    async def crumbo_online(self):
        for _ in range(300):
            if len(self.srv.conns.get("crumbo", [])) >= 2: return          # the test's own connection from set-up + the app's msgd
            await asyncio.sleep(0.1)
        self.fail("the app never logged in")

    def invite(self, game=GAME, **kw):
        d = {"t": "play_invite", "to": "crumbo", "game": game, "system": "SFC", "core": CORE, "core_sha": hashlib.sha256(b"core").hexdigest(),
             "mode": "direct", "addr": "203.0.113.7", "port": 55435, "session": "", "nick": "mc1a2b3c"}
        d.update(kw); return d

    async def test_invitation_is_shown_and_join_starts_retroarch(self):
        open(self.root + "/Roms/SFC/" + GAME + ".zip", "wb").write(b"rom")
        open(self.root + "/Roms/SFC/" + GAME + ".srm", "wb").write(b"save")                 # same name, sorts first: joining must still load the game
        async def send_invite():
            try:
                await self.crumbo_online(); c = await self.bob_ws(); await c.send(self.invite())
                r = await c.recv(5)
                while r["t"] not in ("play_invited", "error"): r = await c.recv(5)
                print("INVITE REPLY", r, file=sys.stderr)
                self.sent = c
            except Exception as e:
                print("DRIVER FAILED", repr(e), file=sys.stderr); raise
        script = LOGIN + """
expect nf 1
sync inv
expect screen invite
wait 1000
shot invite_ready
key a
"""
        rc, out, err = await self.run_app(script, [("inv", send_invite)], timeout=60)
        if rc: print("MSGD LOG", open(self.dir + "/msgd.log").read()[-800:] if os.path.exists(self.dir + "/msgd.log") else "none", file=sys.stderr)
        self.assertEqual(rc, 0, err + out)
        for _ in range(100):
            if self.ra_args(): break
            await asyncio.sleep(0.05)
        self.assertIn("-C 203.0.113.7 --port=55435", self.ra_args()[0]); self.assertIn(GAME + ".zip", self.ra_args()[0]); self.assertNotIn(".srm", self.ra_args()[0])
        ans = await self.sent.recv(5)
        while ans["t"] != "play_answer": ans = await self.sent.recv(5)
        self.assertEqual((ans["by"], ans["answer"]), ("crumbo", "accept"))

    async def test_missing_core_offers_the_hosts_core_and_asks_the_host_for_it(self):
        open(self.root + "/Roms/SFC/" + GAME + ".zip", "wb").write(b"rom")
        async def send_invite():
            await self.crumbo_online(); c = await self.bob_ws(); await c.send(self.invite(core="gone_libretro.so")); self.sent = c
        script = LOGIN + """
expect nf 1
sync inv
expect screen invite
wait 1500
shot invite_core
key a
expect screen note
shot getting_core
"""
        rc, out, err = await self.run_app(script, [("inv", send_invite)], timeout=60)
        self.assertEqual(rc, 0, err + out)
        ans = await self.sent.recv(5)
        while ans["t"] != "play_answer": ans = await self.sent.recv(5)
        self.assertEqual((ans["by"], ans["answer"]), ("crumbo", "need_core"))
        self.assertEqual(self.ra_args(), [])                       # nothing starts until the core is here

    async def test_missing_game_offers_the_hosts_copy_and_asks_the_host_for_it(self):
        async def send_invite():
            await self.crumbo_online(); c = await self.bob_ws(); await c.send(self.invite()); self.sent = c
        script = LOGIN + """
expect nf 1
sync inv
expect screen invite
wait 1000
shot invite_nogame
key a
expect screen note
shot getting_game
wait 1500
"""
        rc, out, err = await self.run_app(script, [("inv", send_invite)], timeout=60)
        self.assertEqual(rc, 0, err + out)
        ans = await self.sent.recv(5)
        while ans["t"] != "play_answer": ans = await self.sent.recv(5)
        self.assertEqual((ans["by"], ans["answer"]), ("crumbo", "need_rom"))
        self.assertEqual(self.ra_args(), [])                       # nothing starts until the game is here

    async def test_host_from_the_profile_invites_the_friend(self):
        open(self.root + "/Roms/SFC/" + GAME + ".zip", "wb").write(b"rom")
        open(self.root + "/Roms/SFC/" + GAME + ".srm", "wb").write(b"save")                 # a save next to the game: not listed, never picked
        open(self.root + "/Roms/GBA/x.gba" if os.makedirs(self.root + "/Roms/GBA", exist_ok=True) is None else "", "wb").write(b"g")
        script = LOGIN + """
expect nf 1
key x
expect screen fmenu
key down
key down
key down
shot profile_play
key a
expect screen browse
shot play_roms
key down
key a
shot play_system
key down
key a
expect screen playmode
shot play_mode
key a
expect screen note
shot play_starting
"""
        # Roms lists GBA then SFC: Down + A opens SFC; inside, the first row is "Up one level", so Down + A is the game
        rc, out, err = await self.run_app(script, timeout=60)
        self.assertEqual(rc, 0, err + out)
        inv = await self.bob.until("play_invite", 30)
        while inv["mode"] == "wait": inv = await self.bob.until("play_invite", 60)      # invited at once, the way in follows
        self.assertEqual((inv["from"], inv["game"], inv["system"], inv["core"], inv["mode"]), ("crumbo", GAME, "SFC", CORE, "direct"))
        self.assertEqual(inv["addr"], "203.0.113.7")
        self.assertIn("-H", await self.ra_started())

    async def test_play_together_from_the_conversation(self):
        open(self.root + "/Roms/SFC/" + GAME + ".zip", "wb").write(b"rom")
        script = LOGIN + """
expect nf 1
key a
expect screen chat
key x
key down
key down
key down
shot chat_play_menu
key a
expect screen browse
key down
key a
key down
key a
expect screen playmode
key a
expect screen note
"""
        rc, out, err = await self.run_app(script, timeout=60)
        self.assertEqual(rc, 0, err + out)
        inv = await self.bob.until("play_invite", 30)
        self.assertEqual((inv["from"], inv["game"]), ("crumbo", GAME))

    async def test_lan_choice_invites_with_the_wifi_address_and_the_invitation_says_lan(self):
        open(self.root + "/Roms/SFC/" + GAME + ".zip", "wb").write(b"rom")
        script = LOGIN + """
expect nf 1
key x
expect screen fmenu
key down
key down
key down
key a
expect screen browse
key down
key a
key down
key a
expect screen playmode
key down
shot play_mode_lan
key a
expect screen note
"""
        rc, out, err = await self.run_app(script, timeout=60)
        self.assertEqual(rc, 0, err + out)
        inv = await self.bob.until("play_invite", 30)
        self.assertEqual((inv["mode"], inv["addr"], inv["port"]), ("lan", "10.1.2.3", 55435))
        self.assertIn("-H", await self.ra_started())

    async def invitation_note_in(self, font):                              # the Miyoos use the wide fonts: the note must fit in them too
        open(self.root + "/Roms/SFC/" + GAME + ".zip", "wb").write(b"rom")
        with open(self.dir + "/config", "a") as f: f.write("font=%s\n" % font)
        async def send_invite():
            await self.crumbo_online(); c = await self.bob_ws(); await c.send(self.invite(ra="1.25.0")); self.sent = c
        script = LOGIN + """
expect nf 1
sync inv
expect screen invite
wait 1000
shot invite_ra_note_%s
""" % font
        rc, out, err = await self.run_app(script, [("inv", send_invite)], timeout=60)
        self.assertEqual(rc, 0, err + out)

    async def test_invitation_notes_a_different_retroarch_version_wide_font(self): await self.invitation_note_in("PressStart2P")
    async def test_invitation_notes_a_different_retroarch_version_mono_font(self): await self.invitation_note_in("ShareTechMono")
    async def test_invitation_notes_a_different_retroarch_version(self): await self.invitation_note_in("PixelifySans")

    async def test_invitation_waits_for_the_host_then_join_turns_on(self):
        open(self.root + "/Roms/SFC/" + GAME + ".zip", "wb").write(b"rom")
        async def send_invite():
            await self.crumbo_online(); c = await self.bob_ws()
            await c.send(self.invite(mode="wait", addr="", port=0, session=""))
            while True:
                m = await c.recv(5)
                if m["t"] == "play_invited": self.iid = m["iid"]; break
            self.sent = c
        async def host_ready():
            while not os.path.exists(self.out + "/invite_waiting.bmp"): await asyncio.sleep(0.05)
            await self.sent.send({"t": "play_details", "iid": self.iid, "mode": "direct", "addr": "203.0.113.7", "port": 55435, "session": ""})
        script = LOGIN + """
expect nf 1
sync inv
expect screen invite
wait 1500
shot invite_waiting
sync ready
wait 1500
shot invite_ready_now
key a
wait 500
"""
        rc, out, err = await self.run_app(script, [("inv", send_invite), ("ready", host_ready)], timeout=60)
        self.assertEqual(rc, 0, err + out)
        self.assertTrue(any(b"-C 203.0.113.7" in l for l in [open(self.dir + "/play_run.sh", "rb").read()]), "Join after the details used the host's address")

    async def test_invitation_to_a_lan_game_says_so(self):
        open(self.root + "/Roms/SFC/" + GAME + ".zip", "wb").write(b"rom")
        async def send_invite():
            await self.crumbo_online(); c = await self.bob_ws(); await c.send(self.invite(mode="lan", addr="10.1.2.9")); self.sent = c
        script = LOGIN + """
expect nf 1
sync inv
expect screen invite
wait 1000
shot invite_lan
"""
        rc, out, err = await self.run_app(script, [("inv", send_invite)], timeout=60)
        self.assertEqual(rc, 0, err + out)

    async def test_long_title_scrolls_on_the_selected_row(self):
        long = "Teenage Mutant Ninja Turtles IV - Turtles in Time - Special Anniversary Edition (USA)"
        open(self.root + "/Roms/SFC/" + long + ".zip", "wb").write(b"rom")
        script = LOGIN + """
expect nf 1
key x
expect screen fmenu
key down
key down
key down
key a
expect screen browse
key down
key a
key down
shot long_a
wait 1800
shot long_b
wait 2500
shot long_c
"""
        rc, out, err = await self.run_app(script, timeout=60)
        self.assertEqual(rc, 0, err + out)
        shots = [open(self.out + "/long_%s.bmp" % k, "rb").read() for k in "abc"]
        self.assertNotEqual(shots[0], shots[1], "the title did not move")
        self.assertNotEqual(shots[1], shots[2], "the title stopped")

    async def test_host_picks_among_cores_that_can_do_netplay(self):
        cd = self.root + "/RetroArch/.retroarch/cores/"
        for so, sid, ss in ((CORE, "super_nes", "true"), ("snes9x2010_libretro.so", "super_nes", "true"), ("nosave_libretro.so", "super_nes", "false"), ("gambatte_libretro.so", "game_boy", "true")):
            open(cd + so, "wb").write(b"core"); open(cd + so[:-3] + ".info", "w").write('display_name = "X - SNES (%s)"\nsupported_extensions = "smc|sfc|zip"\nsystemid = "%s"\nsavestate = "%s"\n' % (so[:-12], sid, ss))
        open(self.root + "/Roms/SFC/" + GAME + ".zip", "wb").write(b"rom")
        open(self.root + "/Roms/GBA/x.gba" if os.makedirs(self.root + "/Roms/GBA", exist_ok=True) is None else "", "wb").write(b"g")
        script = LOGIN + """
expect nf 1
key x
expect screen fmenu
key down
key down
key down
shot profile_play
key a
expect screen browse
shot play_roms
key down
key a
shot play_system
key down
key a
expect screen corepick
shot play_cores
key down
key a
expect screen playmode
shot play_mode
key a
expect screen note
shot play_starting
"""
        # Roms lists GBA then SFC: Down + A opens SFC; inside, the first row is "Up one level", so Down + A is the game
        rc, out, err = await self.run_app(script, timeout=60)
        self.assertEqual(rc, 0, err + out)
        inv = await self.bob.until("play_invite", 30)
        while inv["mode"] == "wait": inv = await self.bob.until("play_invite", 60)      # invited at once, the way in follows
        self.assertEqual((inv["from"], inv["game"], inv["system"], inv["core"], inv["mode"]), ("crumbo", GAME, "SFC", "snes9x2010_libretro.so", "direct"))
        self.assertEqual(inv["addr"], "203.0.113.7")
        self.assertIn("-H", await self.ra_started())

    async def test_play_together_from_the_conversation(self):
        open(self.root + "/Roms/SFC/" + GAME + ".zip", "wb").write(b"rom")
        script = LOGIN + """
expect nf 1
key a
expect screen chat
key x
key down
key down
key down
shot chat_play_menu
key a
expect screen browse
key down
key a
key down
key a
expect screen playmode
key a
expect screen note
"""
        rc, out, err = await self.run_app(script, timeout=60)
        self.assertEqual(rc, 0, err + out)
        inv = await self.bob.until("play_invite", 30)
        self.assertEqual((inv["from"], inv["game"]), ("crumbo", GAME))

    async def test_lan_choice_invites_with_the_wifi_address_and_the_invitation_says_lan(self):
        open(self.root + "/Roms/SFC/" + GAME + ".zip", "wb").write(b"rom")
        script = LOGIN + """
expect nf 1
key x
expect screen fmenu
key down
key down
key down
key a
expect screen browse
key down
key a
key down
key a
expect screen playmode
key down
shot play_mode_lan
key a
expect screen note
"""
        rc, out, err = await self.run_app(script, timeout=60)
        self.assertEqual(rc, 0, err + out)
        inv = await self.bob.until("play_invite", 30)
        self.assertEqual((inv["mode"], inv["addr"], inv["port"]), ("lan", "10.1.2.3", 55435))
        self.assertIn("-H", await self.ra_started())

    async def test_invitation_to_a_lan_game_says_so(self):
        open(self.root + "/Roms/SFC/" + GAME + ".zip", "wb").write(b"rom")
        async def send_invite():
            await self.crumbo_online(); c = await self.bob_ws(); await c.send(self.invite(mode="lan", addr="10.1.2.9")); self.sent = c
        script = LOGIN + """
expect nf 1
sync inv
expect screen invite
wait 1000
shot invite_lan
"""
        rc, out, err = await self.run_app(script, [("inv", send_invite)], timeout=60)
        self.assertEqual(rc, 0, err + out)

    async def test_long_title_scrolls_on_the_selected_row(self):
        long = "Teenage Mutant Ninja Turtles IV - Turtles in Time - Special Anniversary Edition (USA)"
        open(self.root + "/Roms/SFC/" + long + ".zip", "wb").write(b"rom")
        script = LOGIN + """
expect nf 1
key x
expect screen fmenu
key down
key down
key down
key a
expect screen browse
key down
key a
key down
shot long_a
wait 1800
shot long_b
wait 2500
shot long_c
"""
        rc, out, err = await self.run_app(script, timeout=60)
        self.assertEqual(rc, 0, err + out)
        shots = [open(self.out + "/long_%s.bmp" % k, "rb").read() for k in "abc"]
        self.assertNotEqual(shots[0], shots[1], "the title did not move")
        self.assertNotEqual(shots[1], shots[2], "the title stopped")


for _n in dir(TF.TestFilesApp):                      # only the play tests belong here, not the inherited file tests
    if _n.startswith("test_") and _n not in PlayApp.__dict__:
        setattr(PlayApp, _n, None)


if __name__ == "__main__":
    unittest.main()
