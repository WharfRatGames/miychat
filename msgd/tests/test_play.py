"""Miychat Play (msgd): host starts direct, falls back to the relay; join builds the right RetroArch command line.
A fake RetroArch (shell script) records its arguments; a fake lobby (HTTP) answers like lobby.libretro.com.
Run: cd msgd && ./build-native.sh && python3 -m unittest tests.test_play -v"""
import asyncio, http.server, json, os, sys, threading, unittest

HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, HERE)
from test_ipc import Base  # noqa: E402

FAKE_RA = """#!/bin/sh
echo $$ > "%(dir)s/play_ra.pid"
echo "$@" >> "%(root)s/ra_args.log"
exec sleep 120
"""


class Lobby:
    """Serves /list/; the entry for the host's nickname depends on the scenario and on how the fake RetroArch was started."""
    def __init__(self, root, dev_dir, connectable):
        self.root, self.dir, self.connectable, self.polls = root, dev_dir, connectable, 0
        lob = self

        class H(http.server.BaseHTTPRequestHandler):
            def log_message(self, *a): pass

            def do_GET(self):
                lob.polls += 1
                nick = None
                try:
                    for l in open(lob.dir + "/play.cfg"):
                        if l.startswith("netplay_nickname"): nick = l.split('"')[1]
                    relay = "netplay_use_mitm_server = \"true\"" in open(lob.dir + "/play.cfg").read()
                    running = os.path.exists(lob.dir + "/play_ra.pid")
                except OSError:
                    nick, relay, running = None, False, False
                entries = [{"fields": {"username": "someoneelse", "ip": "9.9.9.9", "port": 55435, "connectable": True, "mitm_session": "", "game_name": "x"}}]
                if nick and running:
                    f = {"id": 1, "username": nick, "ip": "203.0.113.7", "port": 55435, "game_name": "Turtles", "mitm_ip": "relay.example", "mitm_port": 55435}
                    if relay: f.update(connectable=False, mitm_session="k3dqZ+i/Wzw0rbox", host_method=3)
                    else: f.update(connectable=lob.connectable, mitm_session="", host_method=0)
                    entries.append({"fields": f})
                body = json.dumps(entries, indent=2).encode()
                self.send_response(200); self.send_header("Content-Length", str(len(body))); self.end_headers(); self.wfile.write(body)

        self.httpd = http.server.ThreadingHTTPServer(("127.0.0.1", 0), H)
        self.port = self.httpd.server_address[1]
        threading.Thread(target=self.httpd.serve_forever, daemon=True).start()

    def stop(self): self.httpd.shutdown()


class PlayBase(Base):
    connectable = True

    async def asyncSetUp(self):
        await super().asyncSetUp()
        t = self.tmp.name; self.root = t + "/sd"
        for d in ("Roms/SFC", "RetroArch/.retroarch/cores", "App"): os.makedirs(self.root + "/" + d, exist_ok=True)
        self.rom = self.root + "/Roms/SFC/Turtles in Time (USA).zip"; open(self.rom, "wb").write(b"rom")
        open(self.root + "/RetroArch/.retroarch/cores/snes9x2005_libretro.so", "wb").write(b"core")
        ra = self.root + "/RetroArch/retroarch"; open(ra, "w").write(FAKE_RA % {"dir": self.dir, "root": self.root}); os.chmod(ra, 0o755)
        self.lobby = Lobby(self.root, self.dir, self.connectable)
        self.env.update(MIYCHAT_ROOT=self.root, MIYCHAT_PLAY_TEST="1", MIYCHAT_LOBBY="127.0.0.1:%d" % self.lobby.port)

    async def asyncTearDown(self):
        self.lobby.stop()
        pf = self.dir + "/play_ra.pid"
        if os.path.exists(pf):
            try: os.kill(int(open(pf).read()), 9)
            except (OSError, ValueError): pass
        await super().asyncTearDown()

    def ra_args(self):
        p = self.root + "/ra_args.log"
        return open(p).read().strip().splitlines() if os.path.exists(p) else []

    async def wait_args(self, n, timeout=10):
        for _ in range(int(timeout * 20)):
            if len(self.ra_args()) >= n: return self.ra_args()
            await asyncio.sleep(0.05)
        self.fail("RetroArch not started %d times: %r" % (n, self.ra_args()))


class DirectHost(PlayBase):
    connectable = True

    async def test_connectable_host_is_direct_and_never_restarted(self):
        a, _ = await self.logged_in_app()
        await a.send({"t": "play_host", "rom": self.rom, "core": "snes9x2005_libretro.so"})
        ready = await a.until("play_ready", 30)
        self.assertEqual(ready["mode"], "direct"); self.assertEqual(ready["addr"], "203.0.113.7"); self.assertEqual(ready["port"], 55435)
        args = await self.wait_args(1)
        self.assertEqual(len(args), 1)
        self.assertIn("-H", args[0]); self.assertIn("--nick=" + ready["nick"], args[0]); self.assertIn("snes9x2005_libretro.so", args[0])
        self.assertNotIn("--mitm-session", args[0])
        self.assertIn('netplay_use_mitm_server = "false"', open(self.dir + "/play.cfg").read())
        self.assertIn('netplay_delay_frames = "4"', open(self.dir + "/play.cfg").read())


class Lan(PlayBase):
    connectable = False                                        # the lobby would say "not reachable": LAN must not care

    async def asyncSetUp(self):
        await super().asyncSetUp(); self.env["MIYCHAT_LAN_IP"] = "10.1.2.3/24"

    async def test_lan_host_starts_once_with_no_relay_no_lobby_and_announces_its_wifi_address(self):
        a, _ = await self.logged_in_app()
        await a.send({"t": "play_host", "rom": self.rom, "core": "snes9x2005_libretro.so", "lan": 1})
        ready = await a.until("play_ready", 10)
        self.assertEqual((ready["mode"], ready["addr"], ready["port"]), ("lan", "10.1.2.3", 55435))
        args = await self.wait_args(1); await asyncio.sleep(1.5)
        self.assertEqual(len(self.ra_args()), 1)                # never restarted
        self.assertIn("-H", args[0])
        cfg = open(self.dir + "/play.cfg").read()
        for k in ("netplay_use_mitm_server", "netplay_public_announce", "netplay_nat_traversal"): self.assertIn('%s = "false"' % k, cfg)

    async def test_tgb_dual_gets_the_link_cable_and_each_player_sees_their_own_game_boy(self):
        optdir = self.root + "/Saves/CurrentProfile/config/TGB Dual"; os.makedirs(optdir)
        opt = optdir + "/TGB Dual.opt"; open(opt, "w").write('tgbdual_audio_output = "Game Boy #1"\ntgbdual_gblink_enable = "disabled"\ntgbdual_single_screen_mp = "both players"\n')
        open(self.root + "/RetroArch/.retroarch/cores/tgbdual_libretro.so", "wb").write(b"core")
        a, _ = await self.logged_in_app()
        await a.send({"t": "play_host", "rom": self.rom, "core": "tgbdual_libretro.so", "lan": 1}); await a.until("play_ready", 10); await self.wait_args(1)
        o = open(opt).read(); self.assertIn('tgbdual_gblink_enable = "enabled"', o); self.assertIn('tgbdual_single_screen_mp = "player 1 only"', o); self.assertIn('tgbdual_audio_output = "Game Boy #1"', o)
        await a.send({"t": "play_stop"}); await asyncio.sleep(0.5)
        await a.send({"t": "play_join", "rom": self.rom, "core": "tgbdual_libretro.so", "mode": "lan", "addr": "10.1.2.9", "port": 55435}); await self.wait_args(2)
        o = open(opt).read(); self.assertIn('tgbdual_single_screen_mp = "player 2 only"', o); self.assertIn('tgbdual_audio_output = "Game Boy #2"', o); self.assertEqual(o.count("tgbdual_gblink_enable"), 1)
        await a.send({"t": "play_stop"}); await asyncio.sleep(0.5)                                                        # another core with a link cable: SameDuck (Mega Duck)
        os.makedirs(self.root + "/Saves/CurrentProfile/config/SameDuck"); open(self.root + "/RetroArch/.retroarch/cores/sameduck_libretro.so", "wb").write(b"core")
        await a.send({"t": "play_join", "rom": self.rom, "core": "sameduck_libretro.so", "mode": "lan", "addr": "10.1.2.9", "port": 55435}); await self.wait_args(3)
        o = open(self.root + "/Saves/CurrentProfile/config/SameDuck/SameDuck.opt").read(); self.assertIn('sameduck_link = "enabled"', o); self.assertIn('sameduck_audio_output = "Mega Duck #2"', o)

    async def test_lan_join_same_network_connects_directly_and_other_network_is_refused(self):
        a, _ = await self.logged_in_app()
        await a.send({"t": "play_join", "rom": self.rom, "core": "snes9x2005_libretro.so", "mode": "lan", "addr": "10.1.2.9", "port": 55435})
        args = await self.wait_args(1)
        self.assertIn("-C 10.1.2.9 --port=55435", args[0]); self.assertNotIn("mitm", args[0])
        await a.send({"t": "play_stop"})
        await a.send({"t": "play_join", "rom": self.rom, "core": "snes9x2005_libretro.so", "mode": "lan", "addr": "192.168.7.7", "port": 55435})
        err = await a.until("play_error", 5)
        self.assertIn("same network", err["msg"]); self.assertEqual(len(self.ra_args()), 1)


class RelayFallback(PlayBase):
    connectable = False

    async def test_unreachable_host_restarts_through_the_relay(self):
        a, _ = await self.logged_in_app()
        await a.send({"t": "play_host", "rom": self.rom, "core": "snes9x2005_libretro.so"})
        ready = await a.until("play_ready", 40)
        self.assertEqual(ready["mode"], "relay"); self.assertEqual(ready["session"], "k3dqZ+i/Wzw0rbox")
        self.assertEqual(ready["addr"], "relay.example"); self.assertEqual(ready["port"], 55435)
        args = await self.wait_args(2)
        self.assertEqual(len(args), 2)                         # direct first, then the relay restart
        self.assertIn('netplay_use_mitm_server = "true"', open(self.dir + "/play.cfg").read())
        self.assertNotIn("someoneelse", json.dumps(ready))     # nothing of other players' entries leaks

    async def test_relay_forced_skips_the_direct_attempt(self):
        a, _ = await self.logged_in_app()
        await a.send({"t": "play_host", "rom": self.rom, "core": "snes9x2005_libretro.so", "relay": 1})
        ready = await a.until("play_ready", 30)
        self.assertEqual(ready["mode"], "relay")
        self.assertEqual(len(await self.wait_args(1)), 1)


class Join(PlayBase):
    async def test_direct_and_relay_join_command_lines(self):
        a, _ = await self.logged_in_app()
        await a.send({"t": "play_join", "rom": self.rom, "core": "snes9x2005_libretro.so", "mode": "direct", "addr": "203.0.113.7", "port": 55435})
        args = await self.wait_args(1)
        self.assertIn("-C 203.0.113.7 --port=55435", args[0]); self.assertNotIn("-H", args[0].split()); self.assertNotIn("--mitm-session", args[0])
        await a.send({"t": "play_join", "rom": self.rom, "core": "snes9x2005_libretro.so", "mode": "relay", "addr": "relay.example", "port": 55435, "session": "k3dqZ+i/Wzw0rbox"})
        await a.until("play_error", 5)                        # busy: still joining the first one
        await a.send({"t": "play_stop"})
        await a.send({"t": "play_join", "rom": self.rom, "core": "snes9x2005_libretro.so", "mode": "relay", "addr": "relay.example", "port": 55435, "session": "k3dqZ+i/Wzw0rbox"})
        args = await self.wait_args(2)
        self.assertIn("-C relay.example --port=55435 --mitm-session=k3dqZ+i/Wzw0rbox", args[1])

    async def test_bad_input_is_refused_and_nothing_is_started(self):
        a, _ = await self.logged_in_app()
        good = {"t": "play_join", "rom": self.rom, "core": "snes9x2005_libretro.so", "mode": "direct", "addr": "1.2.3.4", "port": 55435}
        for bad in ({"rom": "/etc/passwd"}, {"rom": self.root + "/Roms/../../etc/passwd"}, {"core": "../evil.so"}, {"core": "nothere_libretro.so"},
                    {"addr": "1.2.3.4; reboot"}, {"addr": "a b"}, {"port": 0}, {"port": 70000}, {"mode": "relay", "session": "x y"}, {"mode": "relay", "session": ""}, {"mode": "sideways"}):
            await a.send(dict(good, **bad))
            err = await a.until("play_error", 5)
            self.assertTrue(err["msg"], bad)
        await asyncio.sleep(0.3)
        self.assertEqual(self.ra_args(), [])

    async def test_rom_with_an_apostrophe_is_passed_intact_and_shell_characters_are_refused(self):
        a, _ = await self.logged_in_app()
        rom = self.root + "/Roms/SFC/Bart's game.zip"; open(rom, "wb").write(b"x")
        await a.send({"t": "play_join", "rom": rom, "core": "snes9x2005_libretro.so", "mode": "direct", "addr": "1.2.3.4", "port": 55435})
        args = await self.wait_args(1)
        self.assertIn("-C 1.2.3.4 --port=55435", args[0])
        await a.send({"t": "play_stop"})
        for name in ("Bart $(touch pwned) game.zip", "a`b`.zip", 'q"x.zip', "back\\slash.zip"):
            bad = self.root + "/Roms/SFC/" + name; open(bad, "wb").write(b"x")
            await a.send({"t": "play_join", "rom": bad, "core": "snes9x2005_libretro.so", "mode": "direct", "addr": "1.2.3.4", "port": 55435})
            self.assertTrue((await a.until("play_error", 5))["msg"], name)
        self.assertFalse(os.path.exists("pwned") or os.path.exists(self.root + "/pwned"))
        self.assertEqual(len(self.ra_args()), 1)


class OnionCommandFile(PlayBase):
    """OnionOS runs cmd_to_run.sh and finds the game with a fixed pattern: LD_PRELOAD=... "script" "rom" (double quotes)."""
    async def test_command_file_has_the_shape_onionos_parses(self):
        cmd = self.tmp.name + "/cmd_to_run.sh"; self.env["MIYCHAT_PLAY_CMDFILE"] = cmd
        a, _ = await self.logged_in_app()
        await a.send({"t": "play_join", "rom": self.rom, "core": "snes9x2005_libretro.so", "mode": "direct", "addr": "1.2.3.4", "port": 55435})
        await a.until("play_launch", 5)
        line = open(cmd).read()
        self.assertEqual(line, 'LD_PRELOAD=%s/miyoo/lib/libpadsp.so "%s/play_run.sh" "%s"\n' % (self.root, self.dir, self.rom))
        self.assertNotIn("'", line)
        self.assertEqual(oct(os.stat(cmd).st_mode & 0o777), "0o755")


if __name__ == "__main__":
    unittest.main()
