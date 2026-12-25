"""Play invitations end to end: two msgd + the real server + fake RetroArch + fake lobby.
Run: cd msgd && ./build-native.sh && python3 -m unittest tests.test_play_invite -v"""
import asyncio, os, sys, unittest

HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, HERE)
from test_xfer import XBase, MSGD  # noqa: E402
from test_ipc import FakeApp  # noqa: E402
from test_play import FAKE_RA, Lobby  # noqa: E402

CORE = "snes9x2005_libretro.so"


class InviteBase(XBase):
    connectable = True

    async def asyncSetUp(self):
        self.lobby = Lobby(None, None, self.connectable)
        env = {"MIYCHAT_PLAY_TEST": "1", "MIYCHAT_LOBBY": "127.0.0.1:%d" % self.lobby.port}
        if getattr(self, "ra_versions", None):
            self.dev_a = ("", dict(env, MIYCHAT_RA_VERSION=self.ra_versions[0])); self.dev_b = ("", dict(env, MIYCHAT_RA_VERSION=self.ra_versions[1]))
        else:
            self.dev_a = (getattr(self, "cfg_a", ""), dict(env, **getattr(self, "env_a", {}))); self.dev_b = ("", env)
        await super().asyncSetUp()
        self.lobby.dir = self.a.dir
        for d in (self.a, self.b):
            d.rom = d.write("Roms/SFC/Turtles in Time (USA).zip", b"rom")
            d.write("RetroArch/.retroarch/cores/" + CORE, b"core")
            ra = d.write("RetroArch/retroarch", (FAKE_RA % {"dir": d.dir, "root": d.root}).encode()); os.chmod(ra, 0o755)

    async def asyncTearDown(self):
        self.lobby.stop()
        for d in (self.a, self.b):
            pf = d.dir + "/play_ra.pid"
            if os.path.exists(pf):
                try: os.kill(int(open(pf).read()), 9)
                except (OSError, ValueError): pass
        await super().asyncTearDown()

    def args(self, d):
        p = d.root + "/ra_args.log"
        return open(p).read().strip().splitlines() if os.path.exists(p) else []

    async def host(self):
        await self.a.app.send({"t": "play_host", "to": "bob", "rom": self.a.rom, "core": CORE, "game": "Turtles in Time", "system": "SFC"})
        sent = await self.a.app.until("play_invited", 40)
        await self.a.app.until("play_ready", 60)                 # the invitation went out at once; RetroArch is hosting now
        return sent

    async def invite(self, app=None):
        """The invitation with a way in: the friend first gets it as "wait" (host still getting ready), then again with the details."""
        app = app or self.b.app
        while True:
            m = await app.until("play_invite", 40)
            if m["mode"] != "wait": return m


class RaVersion(InviteBase):
    ra_versions = ("1.22.2", "1.15.0")

    async def test_invite_carries_the_hosts_version_and_the_check_answers_with_the_friends(self):
        sent = await self.host()
        inv = await self.invite()
        self.assertEqual(inv["ra"], "1.22.2")
        await self.b.app.send({"t": "play_check", "iid": inv["iid"], "core": CORE, "core_sha": inv["core_sha"]})
        self.assertEqual((await self.b.app.until("play_checked", 5))["ra"], "1.15.0")


class Invite(InviteBase):
    async def test_direct_invite_reaches_the_friend_who_joins(self):
        sent = await self.host()
        inv = await self.invite()
        self.assertEqual((inv["iid"], inv["from"], inv["game"], inv["system"], inv["core"], inv["mode"]), (sent["iid"], "alice", "Turtles in Time", "SFC", CORE, "direct"))
        self.assertEqual((inv["addr"], inv["port"]), ("203.0.113.7", 55435)); self.assertEqual(len(inv["core_sha"]), 64)
        await self.b.app.send({"t": "play_join", "iid": inv["iid"], "rom": self.b.rom, "core": CORE, "mode": inv["mode"], "addr": inv["addr"], "port": inv["port"], "session": inv["session"]})
        ans = await self.a.app.until("play_answer", 10)
        self.assertEqual((ans["by"], ans["answer"]), ("bob", "accept"))
        for _ in range(100):
            if self.args(self.b): break
            await asyncio.sleep(0.05)
        self.assertIn("-C 203.0.113.7 --port=55435", self.args(self.b)[0])

    async def test_invite_waits_for_an_app_that_opens_later(self):
        await self.host()
        await self.b.app.until("play_invite", 10)
        self.b.app.close()
        late = await FakeApp.connect(self.b.sock)
        got = await late.until("play_invite", 10)
        self.assertEqual(got["from"], "alice")
        await late.send({"t": "play_decline", "iid": got["iid"]})
        ans = await self.a.app.until("play_answer", 10)
        self.assertEqual(ans["answer"], "decline")
        late.close()
        again = await FakeApp.connect(self.b.sock)
        with self.assertRaises(Exception):
            await again.until("play_invite", 1.5)                   # declined invitations are not shown again
        again.close()


ELF_ARM = b"\x7fELF" + bytes([1, 1, 1, 0]) + bytes(8) + b"\x03\x00\x28\x00" + bytes(range(256)) * 40


class CoreSharing(InviteBase):
    """The friend has no (or another) core: pressing the button gets the host's core for this session only."""
    host_core = ELF_ARM

    async def asyncSetUp(self):
        await super().asyncSetUp()
        self.a.write("RetroArch/.retroarch/cores/" + CORE, self.host_core)
        os.remove(self.b.root + "/RetroArch/.retroarch/cores/" + CORE)

    async def invited(self):
        await self.host()
        inv = await self.invite()
        await self.b.app.send({"t": "play_check", "iid": inv["iid"], "core": CORE, "core_sha": inv["core_sha"]})
        self.assertEqual((await self.b.app.until("play_checked", 5))["core"], "missing")
        return inv

    async def test_missing_core_is_fetched_from_the_host_used_for_this_game_and_removed_later(self):
        inv = await self.invited()
        await self.b.app.send({"t": "play_getcore", "iid": inv["iid"], "rom": self.b.rom})
        for _ in range(400):
            if self.args(self.b): break
            await asyncio.sleep(0.05)
        a = self.args(self.b)
        self.assertTrue(a, "no game started")
        used = a[0].split("-L ")[1].split(" ")[0] if "-L " in a[0] else ""
        self.assertIn("/play/cores/%s/%s" % (inv["iid"], CORE), used)
        self.assertEqual(open(used, "rb").read(), ELF_ARM)
        self.assertNotIn("/RetroArch/.retroarch/cores/", used)                     # the real cores folder is never touched
        self.assertFalse(os.path.exists(self.b.root + "/RetroArch/.retroarch/cores/" + CORE))
        self.assertIn("-C 203.0.113.7 --port=55435", a[0])
        ans = await self.a.app.until("play_answer", 10)
        while ans["answer"] != "accept": ans = await self.a.app.until("play_answer", 10)
        self.assertEqual(ans["by"], "bob")

    async def test_a_borrowed_core_is_deleted_when_msgd_starts_again(self):
        inv = await self.invited()
        await self.b.app.send({"t": "play_getcore", "iid": inv["iid"], "rom": self.b.rom})
        for _ in range(400):
            if self.args(self.b): break
            await asyncio.sleep(0.05)
        d = self.b.dir + "/play/cores"; self.assertTrue(os.path.isdir(d))
        self.b.proc.terminate()
        for _ in range(100):                                                       # not proc.wait(): the game still running holds msgd's stderr pipe, and asyncio waits for that too
            if self.b.proc.returncode is not None: break
            await asyncio.sleep(0.05)
        self.assertEqual(self.b.proc.returncode, 0)
        self.b.proc = await asyncio.create_subprocess_exec(MSGD, env=self.b.env, stderr=asyncio.subprocess.DEVNULL)
        for _ in range(100):
            if not os.path.exists(d): break
            await asyncio.sleep(0.05)
        self.assertFalse(os.path.exists(d))


class NotACore(CoreSharing):
    host_core = b"not an ELF file at all" * 40

    async def test_missing_core_is_fetched_from_the_host_used_for_this_game_and_removed_later(self): pass
    async def test_a_borrowed_core_is_deleted_when_msgd_starts_again(self): pass

    async def test_the_host_never_sends_something_that_is_not_an_arm_library(self):
        inv = await self.invited()
        await self.b.app.send({"t": "play_getcore", "iid": inv["iid"], "rom": self.b.rom})
        await asyncio.sleep(6)
        self.assertEqual(self.args(self.b), [])
        self.assertFalse(os.path.exists(self.b.dir + "/play/cores/%s/%s" % (inv["iid"], CORE)))


class RomSharing(InviteBase):
    """The friend has not got the game: pressing the button gets the host's copy, into Roms/<system>/ only."""
    rom_bytes = bytes(range(256)) * 300

    async def asyncSetUp(self):
        await super().asyncSetUp()
        self.a.rom = self.a.write("Roms/SFC/Turtles in Time.sfc", self.rom_bytes)
        os.remove(self.b.rom)

    async def ask(self):
        await self.host()
        inv = await self.invite()
        await self.b.app.send({"t": "play_getrom", "iid": inv["iid"]})
        return inv

    async def test_missing_game_is_fetched_from_the_host_and_stored_in_its_system_folder(self):
        inv = await self.ask()
        got = await self.b.app.until("play_rom_ready", 20)
        self.assertEqual(got["iid"], inv["iid"])
        self.assertEqual(open(self.b.root + "/Roms/SFC/Turtles in Time.sfc", "rb").read(), self.rom_bytes)

    async def test_nothing_is_sent_to_a_friend_who_was_not_invited(self):
        await self.host()
        inv = await self.invite()
        await self.b.app.send({"t": "play_getrom", "iid": "nope"})
        with self.assertRaises(Exception):
            await self.b.app.until("play_rom_ready", 3)
        self.assertFalse(os.path.exists(self.b.root + "/Roms/SFC/Turtles in Time.sfc"))


class RomTooBig(RomSharing):
    rom_bytes = bytes(range(256)) * 300

    async def test_missing_game_is_fetched_from_the_host_and_stored_in_its_system_folder(self): pass
    async def test_nothing_is_sent_to_a_friend_who_was_not_invited(self): pass

    async def test_a_game_over_the_limit_is_not_sent(self):
        with open(self.a.rom, "r+b") as f: f.truncate(65 * 1024 * 1024)
        await self.ask()
        with self.assertRaises(Exception):
            await self.b.app.until("play_rom_ready", 4)
        self.assertFalse(os.path.exists(self.b.root + "/Roms/SFC/Turtles in Time.sfc"))


class InviteAtOnce(InviteBase):
    async def test_friend_is_invited_at_once_then_the_way_in_follows_with_the_same_id(self):
        await self.a.app.send({"t": "play_host", "to": "bob", "rom": self.a.rom, "core": CORE, "game": "Turtles in Time", "system": "SFC"})
        first = await self.b.app.until("play_invite", 20)
        self.assertEqual((first["mode"], first["addr"], first["port"]), ("wait", "", 0))
        second = await self.b.app.until("play_invite", 60)
        self.assertEqual(second["iid"], first["iid"])
        self.assertIn(second["mode"], ("direct", "relay")); self.assertTrue(second["addr"]); self.assertGreater(second["port"], 0)

    async def test_joining_works_after_the_details_arrive(self):
        await self.host()
        inv = await self.invite()
        await self.b.app.send({"t": "play_join", "iid": inv["iid"], "rom": self.b.rom, "core": CORE, "mode": inv["mode"], "addr": inv["addr"], "port": inv["port"], "session": inv["session"]})
        await self.a.app.until("play_answer", 10)

    async def test_a_host_session_that_fails_cancels_the_waiting_invitation(self):
        await self.a.app.send({"t": "play_host", "to": "bob", "rom": self.a.rom, "core": CORE, "game": "Turtles in Time", "system": "SFC"})
        first = await self.b.app.until("play_invite", 20)
        await self.a.app.send({"t": "play_host", "to": "bob", "rom": self.a.rom, "core": CORE, "game": "Turtles in Time", "system": "SFC"})      # "already busy": the session fails
        cancelled = await self.b.app.until("play_cancelled", 20)
        self.assertEqual(cancelled["iid"], first["iid"])


class RelayInvite(InviteBase):
    connectable = False

    async def test_relay_invite_carries_the_session(self):
        await self.host()
        inv = await self.invite()
        self.assertEqual((inv["mode"], inv["session"], inv["addr"]), ("relay", "k3dqZ+i/Wzw0rbox", "relay.example"))
        await self.b.app.send({"t": "play_join", "iid": inv["iid"], "rom": self.b.rom, "core": CORE, "mode": "relay", "addr": inv["addr"], "port": inv["port"], "session": inv["session"]})
        await self.a.app.until("play_answer", 10)
        for _ in range(100):
            if self.args(self.b): break
            await asyncio.sleep(0.05)
        self.assertIn("-C relay.example --port=55435 --mitm-session=k3dqZ+i/Wzw0rbox", self.args(self.b)[0])


class Alerts(InviteBase):
    """The host gets no "bob is online" alert for the friend they are playing with; with no game running, they do."""
    cfg_a = "online_alerts=1\npopups=1\nalert_gap=0\n"

    async def asyncSetUp(self):
        self.blog = os.path.join(os.environ.get("TMPDIR", "/tmp"), "alerts-%d.log" % os.getpid())
        if os.path.exists(self.blog): os.remove(self.blog)
        self.env_a = {"MIYCHAT_BANNER_LOG": self.blog}
        await super().asyncSetUp()

    async def asyncTearDown(self):
        await super().asyncTearDown()
        if os.path.exists(self.blog): os.remove(self.blog)

    async def bob_wakes(self):
        await self.b.app.send({"t": "presence_set", "level": "everything", "playing": "", "system": "", "idle": True}); await asyncio.sleep(1.5)
        await self.b.app.send({"t": "presence_set", "level": "everything", "playing": "", "system": "", "idle": False}); await asyncio.sleep(3.5)

    def banners(self): return open(self.blog).read() if os.path.exists(self.blog) else ""

    async def test_no_alert_for_the_friend_we_are_playing_with(self):
        await self.host(); self.a.app.close()
        await self.bob_wakes()
        self.assertNotIn("bob|", self.banners())

    async def test_alert_still_comes_when_no_game_is_running(self):
        self.a.app.close()
        await self.bob_wakes()
        self.assertIn("bob|is online", self.banners())


class Delay(InviteBase):
    """Frame delay by connection type, an override, and the one-line session log."""
    def cfg(self, d): return open(d.dir + "/play.cfg").read()

    async def test_direct_game_uses_4_frames_and_logs_the_start(self):
        await self.host()
        self.assertIn('netplay_delay_frames = "4"', self.cfg(self.a))
        self.assertIn("start mode=direct delay=4", open(self.a.dir + "/play_stats.log").read())


class DelayRelay(InviteBase):
    connectable = False

    async def test_relay_game_uses_6_frames(self):
        await self.host()
        self.assertIn('netplay_delay_frames = "6"', open(self.a.dir + "/play.cfg").read())
        self.assertIn("start mode=relay delay=6", open(self.a.dir + "/play_stats.log").read())


class DelayOverride(InviteBase):
    cfg_a = "play_delay=9\n"

    async def test_config_overrides_the_delay(self):
        await self.host()
        self.assertIn('netplay_delay_frames = "9"', open(self.a.dir + "/play.cfg").read())


if __name__ == "__main__":
    unittest.main()
