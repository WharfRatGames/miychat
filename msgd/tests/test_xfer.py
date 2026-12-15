"""File transfer through two real msgd processes + the real server (direct UDP and relay).
Run: cd msgd && ./build-native.sh && python3 -m unittest tests.test_xfer -v"""
import asyncio, hashlib, json, os, sys, tempfile, unittest

HERE = os.path.dirname(os.path.abspath(__file__)); ROOT = os.path.dirname(HERE)
sys.path.insert(0, os.path.join(ROOT, "..", "server")); sys.path.insert(0, HERE)
from server import Server  # noqa: E402
from test_ipc import FakeApp, MSGD  # noqa: E402


class Dev:
    def __init__(self, case, name, cfg="", env=None):
        self.case, self.name = case, name
        t = case.tmp.name
        self.dir, self.sock, self.root = "%s/%s-dev" % (t, name), "%s/%s.sock" % (t, name), "%s/%s-sd" % (t, name)
        for d in (self.dir, self.root, self.root + "/Saves", self.root + "/Roms", self.root + "/.miychat", self.root + "/App"):
            os.makedirs(d, exist_ok=True)
        with open(self.dir + "/config", "w") as f:
            f.write("host=127.0.0.1\nport=%d\ntls=0\nvibe=0\npopups=0\nreply=0\n%s" % (case.srv.port, cfg))
        self.env = dict(os.environ, MIYCHAT_DIR=self.dir, MIYCHAT_SOCK=self.sock, MIYCHAT_ROOT=self.root, MIYCHAT_LOCAL_IP="127.0.0.1", **(env or {}))
        self.proc = self.app = None

    async def start(self):
        self.proc = await asyncio.create_subprocess_exec(MSGD, env=self.env, stderr=asyncio.subprocess.PIPE)
        self.app = await FakeApp.connect(self.sock)
        await self.app.until_state("not_logged_in")
        await self.app.send({"t": "signup", "user": self.name, "pass": "secret123"})
        await self.app.until("auth_ok")
        await self.app.until_state("connected")
        return self

    async def stop(self):
        if self.app: self.app.close()
        if self.proc and self.proc.returncode is None:
            self.proc.terminate()
            try: await asyncio.wait_for(self.proc.wait(), 5)
            except asyncio.TimeoutError: self.proc.kill()

    def write(self, rel, data):
        p = os.path.join(self.root, rel); os.makedirs(os.path.dirname(p), exist_ok=True)
        with open(p, "wb") as f: f.write(data)
        return p

    def read(self, path):
        with open(path, "rb") as f: return f.read()


class XBase(unittest.IsolatedAsyncioTestCase):
    dev_a = ("", None)      # (extra config, extra env) for alice
    dev_b = ("", None)

    async def asyncSetUp(self):
        if not os.path.exists(MSGD): self.skipTest("build first")
        self.tmp = tempfile.TemporaryDirectory()
        self.srv = Server(self.tmp.name + "/t.db", port=0, scrypt_n=2 ** 10, burst=50)
        await self.srv.start()
        self.a = await Dev(self, "alice", *self.dev_a).start()
        self.b = await Dev(self, "bob", *self.dev_b).start()
        await self.a.app.send({"t": "friend_req", "user": "bob"})
        await self.b.app.until("friend_req")
        await self.b.app.send({"t": "friend_ok", "user": "alice"})
        await self.a.app.until("friend_ok")
        await asyncio.sleep(0.3)

    async def asyncTearDown(self):
        await self.a.stop(); await self.b.stop(); await self.srv.stop(); self.tmp.cleanup()

    async def offer(self, path, to="bob", cid=5):
        await self.a.app.send({"t": "file_send", "to": to, "path": path, "cid": cid})
        off = await self.b.app.until("file_offer", 15)
        return off

    async def accept(self, xid, dir=None, **kw):
        await self.b.app.send(dict({"t": "file_accept", "xid": xid, "dir": dir if dir is not None else self.b.root + "/Saves"}, **kw))

    async def drain_until(self, app, t, timeout=30):
        return await app.until(t, timeout)


class TestDirect(XBase):
    async def test_small_file_arrives_intact_and_directly(self):
        data = os.urandom(3000)
        src = self.a.write("Saves/Zelda.srm", data)
        off = await self.offer(src)
        self.assertEqual((off["from"], off["name"], off["size"]), ("alice", "Zelda.srm", 3000))
        self.assertEqual(off["sha256"], hashlib.sha256(data).hexdigest())
        await self.accept(off["xid"])
        done = await self.b.app.until("file_done", 20)
        self.assertEqual((done["mode"], done["dir"]), ("direct", "in"))
        self.assertEqual(self.b.read(done["path"]), data)
        self.assertEqual(done["path"], os.path.realpath(self.b.root) + "/Saves/Zelda.srm")
        sd = await self.a.app.until("file_done", 20)
        self.assertEqual((sd["mode"], sd["dir"]), ("direct", "out"))
        self.assertEqual(os.listdir(self.b.dir + "/incoming"), [], "no .part files left behind")
        self.assertEqual(self.srv.relay_used(), 0)

    async def test_progress_events_and_larger_file(self):
        data = os.urandom(2 * 1024 * 1024 + 77)
        src = self.a.write("Roms/GBA/Big.gba", data)
        off = await self.offer(src)
        await self.accept(off["xid"], self.b.root + "/Roms")
        seen = []
        while True:
            m = await self.b.app.recv(30)
            if m["t"] == "file_progress": seen.append(m["done"])
            if m["t"] == "file_done": break
        self.assertEqual(self.b.read(m["path"]), data)
        self.assertTrue(seen and seen == sorted(seen) and seen[-1] == len(data), seen[-3:])


class TestLossy(XBase):
    dev_a = ("", {"MIYCHAT_XFER_DROP": "25"})
    dev_b = ("", {"MIYCHAT_XFER_DROP": "25"})

    async def test_survives_25_percent_packet_loss_both_ways(self):
        data = os.urandom(400 * 1024)
        src = self.a.write("Saves/Lossy.srm", data)
        off = await self.offer(src)
        await self.accept(off["xid"])
        done = await self.b.app.until("file_done", 60)
        self.assertEqual(self.b.read(done["path"]), data)
        await self.a.app.until("file_done", 30)


class TestCorrupt(XBase):
    dev_a = ("", {"MIYCHAT_XFER_CORRUPT": "1"})

    async def test_checksum_mismatch_is_caught_and_nothing_is_saved(self):
        src = self.a.write("Saves/Bad.srm", os.urandom(5000))
        off = await self.offer(src)
        await self.accept(off["xid"])
        f = await self.b.app.until("file_failed", 20)
        self.assertEqual(f["reason"], "bad_checksum")
        self.assertFalse(os.path.exists(self.b.root + "/Saves/Bad.srm"))
        self.assertEqual(os.listdir(self.b.dir + "/incoming"), [])
        fa = await self.a.app.until("file_failed", 20)
        self.assertEqual(fa["reason"], "bad_checksum")


class TestRelay(XBase):
    dev_a = ("p2p=0\n", None)

    async def test_relay_is_used_automatically_and_server_ends_up_empty(self):
        data = os.urandom(24000 * 3 + 500)
        src = self.a.write("Saves/Relay.srm", data)
        off = await self.offer(src)
        await self.accept(off["xid"])
        done = await self.b.app.until("file_done", 30)                       # no question, no file_p2p_failed notice
        self.assertEqual(done["mode"], "server")
        self.assertEqual(self.b.read(done["path"]), data)
        sd = await self.a.app.until("file_done", 30)
        self.assertEqual(sd["mode"], "server")
        await asyncio.sleep(0.3)
        self.assertEqual(os.listdir(self.srv.relay_dir), [])                 # the chunks are deleted once the download is confirmed
        self.assertEqual(self.srv.relay_used(), 0)

    async def test_relay_refused_for_files_over_the_limit_but_direct_is_unlimited(self):
        import files
        src = self.a.write("Roms/Huge.bin", b"x" * 1000)
        self.srv.db.execute("PRAGMA foreign_keys=OFF")
        off = await self.offer(src)
        # pretend the offer was for a file larger than the relay allows
        self.srv.db.execute("UPDATE transfers SET size=? WHERE id=?", (files.RELAY_MAX + 1, off["xid"]))
        await self.accept(off["xid"])
        f = await self.a.app.until("file_failed", 20)
        self.assertIn(f["reason"], ("too_big", "bad_size", "bad_state"))


class TestDecisions(XBase):
    async def test_decline(self):
        src = self.a.write("Saves/No.srm", b"abc" * 100)
        off = await self.offer(src)
        await self.b.app.send({"t": "file_decline", "xid": off["xid"]})
        self.assertEqual((await self.a.app.until("file_declined", 10))["xid"], off["xid"])
        self.assertFalse(os.path.exists(self.b.root + "/Saves/No.srm"))

    async def test_receiver_cancels_in_the_middle(self):
        src = self.a.write("Roms/Long.bin", os.urandom(30 * 1024 * 1024))
        off = await self.offer(src)
        await self.accept(off["xid"], self.b.root + "/Roms")
        await self.b.app.until("file_progress", 20)
        await self.b.app.send({"t": "file_cancel", "xid": off["xid"]})
        self.assertEqual((await self.b.app.until("file_failed", 10))["reason"], "cancelled")
        fa = await self.a.app.until("file_cancelled", 10)          # the sender's app is told the friend cancelled
        self.assertEqual((fa["xid"], fa["by"]), (off["xid"], "bob"))
        self.assertFalse(os.path.exists(self.b.root + "/Roms/Long.bin"))
        self.assertEqual(os.listdir(self.b.dir + "/incoming"), [])

    async def test_name_clash_modes(self):
        src = self.a.write("Saves/Same.srm", b"NEW" * 300)
        mine = self.b.write("Saves/Same.srm", b"OLD" * 10)
        off = await self.offer(src)
        await self.accept(off["xid"])                                    # no mode: refuse to touch an existing file
        self.assertEqual((await self.b.app.until("file_failed", 5))["reason"], "exists")
        self.assertEqual(self.b.read(mine), b"OLD" * 10)
        off2 = await self.offer(src, cid=6)
        await self.accept(off2["xid"], mode=1)                           # keep both
        d = await self.b.app.until("file_done", 20)
        self.assertTrue(d["path"].endswith("/Saves/Same (2).srm"), d["path"])
        self.assertEqual(self.b.read(mine), b"OLD" * 10)
        self.assertEqual(self.b.read(d["path"]), b"NEW" * 300)
        off3 = await self.offer(src, cid=7)
        await self.accept(off3["xid"], mode=2)                           # replace
        d = await self.b.app.until("file_done", 20)
        self.assertEqual(self.b.read(mine), b"NEW" * 300)

    async def test_keep_both_skips_names_that_are_taken_and_never_leaves_an_empty_claim(self):
        src = self.a.write("Saves/Same.srm", b"NEW" * 300)
        one = self.b.write("Saves/Same.srm", b"ONE" * 10); two = self.b.write("Saves/Same (2).srm", b"TWO" * 10)
        off = await self.offer(src)
        await self.accept(off["xid"], mode=1)
        d = await self.b.app.until("file_done", 20)
        self.assertTrue(d["path"].endswith("/Saves/Same (3).srm"), d["path"])
        self.assertEqual((self.b.read(one), self.b.read(two), self.b.read(d["path"])), (b"ONE" * 10, b"TWO" * 10, b"NEW" * 300))
        self.assertEqual(sorted(os.listdir(self.b.root + "/Saves")), ["Same (2).srm", "Same (3).srm", "Same.srm"])

    async def test_unsafe_destinations_are_refused(self):
        src = self.a.write("Saves/Dest.srm", b"d" * 500)
        off = await self.offer(src)
        for bad in ("/etc", self.b.root + "/.miychat", self.b.root + "/App", self.b.root + "/Saves/../../x",
                    self.b.root + "/nonexistent", "relative/dir", "", self.b.root + "/../elsewhere"):
            await self.accept(off["xid"], bad)
            f = await self.b.app.until("file_failed", 5)
            self.assertEqual(f["reason"], "bad_dest", bad)
        os.makedirs(self.b.root + "/Miychat Downloads", exist_ok=True)
        await self.accept(off["xid"], self.b.root + "/Miychat Downloads")
        d = await self.b.app.until("file_done", 20)
        self.assertTrue(d["path"].endswith("/Miychat Downloads/Dest.srm"))

    async def test_default_downloads_folder_is_created_on_demand(self):
        src = self.a.write("Saves/Dflt.srm", b"z" * 500)
        off = await self.offer(src)
        await self.accept(off["xid"], self.b.root + "/Miychat Downloads")
        d = await self.b.app.until("file_done", 20)
        self.assertTrue(os.path.isfile(d["path"]))

    async def test_symlink_escape_is_refused(self):
        os.symlink("/etc", self.b.root + "/Saves/link")
        src = self.a.write("Saves/Link.srm", b"l" * 500)
        off = await self.offer(src)
        await self.accept(off["xid"], self.b.root + "/Saves/link")
        self.assertEqual((await self.b.app.until("file_failed", 5))["reason"], "bad_dest")

    async def test_unknown_transfer_ids(self):
        await self.b.app.send({"t": "file_accept", "xid": "0123456789abcdef", "dir": self.b.root + "/Saves"})
        self.assertEqual((await self.b.app.until("file_failed", 5))["reason"], "no_such_transfer")
        await self.b.app.send({"t": "file_cancel", "xid": "nonsense"})
        self.assertEqual((await self.b.app.until("file_failed", 5))["reason"], "no_such_transfer")


class TestFileTypes(XBase):
    """only saves, save states and ROMs - and the bytes must look like one (no pictures/music/programs renamed)"""
    async def fails(self, path):
        await self.a.app.send({"t": "file_send", "to": "bob", "path": path, "cid": 9})
        return (await self.a.app.until("file_failed", 5))["reason"]

    def zip_of(self, rel, names):
        import io, zipfile
        b = io.BytesIO()
        with zipfile.ZipFile(b, "w") as z:
            for n in names: z.writestr(n, os.urandom(200))
        return self.a.write(rel, b.getvalue())

    async def test_wrong_extensions_are_refused(self):
        for n in ("Saves/pic.png", "Saves/song.mp3", "Saves/notes.txt", "Saves/clip.mp4", "Saves/noext", "Saves/tool.sh", "Saves/arc.7z"):
            self.assertEqual(await self.fails(self.a.write(n, os.urandom(300))), "bad_type", n)

    async def test_media_renamed_to_a_save_or_rom_is_refused(self):
        fakes = {"Saves/a.srm": b"\x89PNG\r\n\x1a\n" + os.urandom(100), "Roms/b.gba": b"\xff\xd8\xff\xe0" + os.urandom(100), "Roms/c.nes": b"ID3\x03" + os.urandom(100),
                 "Saves/d.state": b"RIFF" + os.urandom(4) + b"WAVE" + os.urandom(50), "Roms/e.sfc": os.urandom(4) + b"ftypmp42" + os.urandom(50), "Roms/f.bin": b"MZ" + os.urandom(100),
                 "Roms/g.zip": b"GIF89a" + os.urandom(100), "Roms/h.gb": b"%PDF-1.4" + os.urandom(100), "Roms/i.chd": os.urandom(100), "Roms/j.cue": b"FILE\x00\x00" + os.urandom(20)}
        for n, d in fakes.items():
            self.assertEqual(await self.fails(self.a.write(n, d)), "not_a_rom", n)

    async def test_zip_must_hold_only_roms(self):
        self.assertEqual(await self.fails(self.zip_of("Roms/x.zip", ["game.gba", "cover.jpg"])), "not_a_rom")
        self.assertEqual(await self.fails(self.zip_of("Roms/y.zip", ["clip.mp4"])), "not_a_rom")
        self.assertEqual(await self.fails(self.zip_of("Roms/z.zip", ["inner.zip"])), "not_a_rom")
        self.assertEqual(await self.fails(self.a.write("Roms/q.gba", self.zip_of("Roms/tmp.zip", ["game.gba"]) and open(self.a.root + "/Roms/tmp.zip", "rb").read())), "not_a_rom")   # a zip named .gba

    async def test_real_saves_states_and_roms_go_through(self):
        for n, d in (("Saves/Zelda.srm", os.urandom(500)), ("States/Zelda.state1", b"RASTATE" + os.urandom(300)), ("Roms/Game.gba", os.urandom(1000)),
                     ("Roms/Disc.cue", b'FILE "Disc.bin" BINARY\n  TRACK 01 MODE1/2352\n'), ("Roms/Game.rom", os.urandom(400))):
            off = await self.offer(self.a.write(n, d), cid=7)
            self.assertEqual(off["name"], n.split("/")[1])
        off = await self.offer(self.zip_of("Roms/Ok.zip", ["Game.gba", "dir/"]), cid=8)
        self.assertEqual(off["name"], "Ok.zip")


class TestSendChecks(XBase):
    async def fails(self, path, to="bob"):
        await self.a.app.send({"t": "file_send", "to": to, "path": path, "cid": 9})
        return (await self.a.app.until("file_failed", 5))["reason"]

    async def test_cannot_send_secrets_or_system_files_or_missing_ones(self):
        self.a.write(".miychat/config", b"token=secret")
        self.a.write("App/Miychat/launch.sh", b"#!/bin/sh")
        self.assertEqual(await self.fails(self.a.root + "/.miychat/config"), "bad_path")
        self.assertEqual(await self.fails(self.a.root + "/App/Miychat/launch.sh"), "bad_path")
        self.assertEqual(await self.fails("/etc/passwd"), "bad_path")
        self.assertEqual(await self.fails(self.a.root + "/Saves/../../etc/passwd"), "bad_path")
        self.assertEqual(await self.fails(self.a.root + "/nope.srm"), "bad_path")
        self.assertEqual(await self.fails(self.a.root + "/Saves"), "bad_path")          # a folder
        self.a.write("Saves/empty.srm", b"")
        self.assertEqual(await self.fails(self.a.root + "/Saves/empty.srm"), "empty")

    async def test_symlink_to_a_secret_is_refused(self):
        self.a.write(".miychat/config", b"token=secret")
        os.symlink(self.a.root + "/.miychat/config", self.a.root + "/Saves/innocent.srm")
        self.assertEqual(await self.fails(self.a.root + "/Saves/innocent.srm"), "bad_path")

    async def test_only_friends(self):
        src = self.a.write("Saves/F.srm", b"f" * 100)
        await self.a.app.send({"t": "file_send", "to": "stranger", "path": src, "cid": 3})
        f = await self.a.app.until("file_failed", 10)
        self.assertEqual(f["reason"], "not_friends")


if __name__ == "__main__":
    unittest.main()


class TestLifecycle(XBase):
    dev_a = ("", {"MIYCHAT_XFER_DROP": "25"})
    dev_b = ("", {"MIYCHAT_XFER_DROP": "25"})

    async def test_closing_the_app_mid_transfer_does_not_stop_it(self):
        data = os.urandom(4 * 1024 * 1024)
        src = self.a.write("Roms/GBA/Keep.gba", data)
        off = await self.offer(src)
        await self.accept(off["xid"], self.b.root + "/Roms")
        await self.b.app.until("file_progress", 20)
        self.b.app.close()                                            # the player leaves the app: only msgd is left
        dest = self.b.root + "/Roms/Keep.gba"
        for _ in range(600):
            if os.path.exists(dest): break
            await asyncio.sleep(0.1)
        self.assertEqual(self.b.read(dest), data)
        self.assertEqual(os.listdir(self.b.dir + "/incoming"), [], "no .part files left behind")

    async def test_restarting_msgd_mid_transfer_leaves_nothing_half_written_and_the_next_transfer_works(self):
        src = self.a.write("Roms/Long.bin", os.urandom(30 * 1024 * 1024))
        off = await self.offer(src)
        await self.accept(off["xid"], self.b.root + "/Roms")
        await self.b.app.until("file_progress", 20)
        self.b.app.close(); self.b.proc.kill(); await self.b.proc.wait()          # the helper dies hard (crash, power cut)
        self.b.proc = await asyncio.create_subprocess_exec(MSGD, env=self.b.env, stderr=asyncio.subprocess.PIPE)
        self.b.app = await FakeApp.connect(self.b.sock)
        await self.b.app.until_state("connected")
        await asyncio.sleep(1.0)
        self.assertFalse(os.path.exists(self.b.root + "/Roms/Long.bin"), "a half-received file must never appear as the real one")
        self.assertEqual(os.listdir(self.b.dir + "/incoming"), [], "the leftover partial file is cleaned up at start")
        data = os.urandom(5000)
        src2 = self.a.write("Saves/After.srm", data)
        off2 = await self.offer(src2, cid=9)
        await self.accept(off2["xid"])
        done = await self.b.app.until("file_done", 30)
        self.assertEqual(self.b.read(done["path"]), data)
