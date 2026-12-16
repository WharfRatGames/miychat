"""File sharing through the real app (headless, scripted buttons) + real msgd on both ends + real server.
Run: see test_app.py (needs build/miychat-native and ../msgd/msgd-native)."""
import asyncio, os, sys, unittest

HERE = os.path.dirname(os.path.abspath(__file__)); ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE); sys.path.insert(0, os.path.join(ROOT, "..", "msgd", "tests"))
from test_app import AppBase, LOGIN, MSGD  # noqa: E402
from client import WSClient  # noqa: E402
from test_ipc import FakeApp  # noqa: E402


class TestFilesApp(AppBase):
    async def asyncSetUp(self):
        await super().asyncSetUp()
        t = self.tmp.name
        self.bdir, self.bsock, self.broot = t + "/bdev", t + "/b.sock", t + "/bsd"
        for d in (self.bdir, self.broot): os.mkdir(d)
        with open(self.bdir + "/config", "w") as f:
            f.write("host=127.0.0.1\nport=%d\ntls=0\nvibe=0\npopups=0\nreply=0\n" % self.srv.port)
        benv = dict(os.environ, MIYCHAT_DIR=self.bdir, MIYCHAT_SOCK=self.bsock, MIYCHAT_ROOT=self.broot, MIYCHAT_LOCAL_IP="127.0.0.1")
        self.bmsgd = await asyncio.create_subprocess_exec(MSGD, env=benv, stderr=asyncio.subprocess.DEVNULL)
        self.bob = await FakeApp.connect(self.bsock)
        await self.bob.until_state("not_logged_in")
        await self.bob.send({"t": "signup", "user": "bob", "pass": "secret123"})
        await self.bob.until("auth_ok"); await self.bob.until_state("connected")
        c = await WSClient.connect(self.url); self.clients.append(c)           # crumbo exists on the server before the app logs in
        await c.send({"t": "signup", "user": "crumbo", "pass": "secret123"})
        while (await c.recv())["t"] != "auth_ok": pass
        await self.bob.send({"t": "friend_req", "user": "crumbo"})
        while (await c.recv(5))["t"] != "friend_req": pass
        await c.send({"t": "friend_ok", "user": "bob"})
        await self.bob.until("friend_ok")

    async def asyncTearDown(self):
        self.bob.close()
        if self.bmsgd.returncode is None:
            self.bmsgd.terminate(); await self.bmsgd.wait()
        await super().asyncTearDown()

    @staticmethod
    def write(p, data):
        os.makedirs(os.path.dirname(p), exist_ok=True)
        with open(p, "wb") as f: f.write(data)

    async def test_my_own_messages_sit_on_my_side_even_if_i_typed_my_name_in_capitals(self):
        c = self.clients[0]                                   # crumbo's own connection; the app below logs in as "Crumbo"
        await c.send({"t": "send", "to": "bob", "text": "hi from me", "cid": 1})
        while (await c.recv(5))["t"] != "sent": pass
        rc, out, err = await self.run_app(LOGIN + """
expect nf 1
key a
expect screen chat
expect mine bob hi from me
""")
        self.assertEqual(rc, 0, err + out)

    async def test_remove_friend_from_the_profile(self):
        script = LOGIN + """
expect nf 1
key x
expect screen fmenu
shot friend_menu
key down
key down
key down
key down
key down
key down
key down
key a
expect screen rmfriend
shot rm_confirm
key b
expect screen friends
key right
expect screen profile
shot profile_no_buttons
key x
expect screen fmenu
key down
key down
key down
key down
key down
key down
key down
key a
expect screen rmfriend
key right
shot rm_yes
key a
expect screen friends
wait 800
expect nf 0
"""
        rc, out, err = await self.run_app(script)
        self.assertEqual(rc, 0, err + out)
        row = self.srv.db.execute("SELECT COUNT(*) FROM friends WHERE status='accepted'").fetchone()[0]
        self.assertEqual(row, 0)

    async def test_send_a_file_from_the_app(self):
        data = os.urandom(70000)
        self.write(self.root + "/Saves/Zelda.srm", data)
        async def bob_accepts():
            off = await self.bob.until("file_offer", 20)
            self.assertEqual((off["from"], off["name"], off["size"]), ("crumbo", "Zelda.srm", 70000))
            await self.bob.send({"t": "file_accept", "xid": off["xid"], "dir": self.broot + "/Miychat Downloads"})
            done = await self.bob.until("file_done", 30)
            with open(done["path"], "rb") as f: self.assertEqual(f.read(), data)
        script = LOGIN + """
expect nf 1
key a
expect screen chat
key x
shot send_menu
key down
key down
key a
expect screen sendcat
shot send_category
key a
expect screen browse
shot send_browse
key a
expect screen xfer
sync bob_done
expect xfer done
shot send_done
key a
expect screen chat
"""
        c = await WSClient.connect(self.url); self.clients.append(c)
        rc, out, err = await self.run_app(script, [("bob_done", bob_accepts)], timeout=90)
        self.assertEqual(rc, 0, err + out)

    async def test_receive_a_file_in_the_app(self):
        data = os.urandom(50000)
        self.write(self.broot + "/Saves/Pokemon.sav", data)
        async def bob_sends():
            await asyncio.sleep(1.0)
            await self.bob.send({"t": "file_send", "to": "crumbo", "path": self.broot + "/Saves/Pokemon.sav", "cid": 1})
            await self.bob.until("file_offered", 20)
        async def bob_finishes():
            await self.bob.until("file_done", 30)
        script = LOGIN + """
expect nf 1
sync bob_sent
expect xfer offer
expect screen offer
shot recv_offer
key a
expect screen dest
shot recv_dest
key a
expect screen xfer
sync bob_done
expect xfer done
shot recv_done
"""
        rc, out, err = await self.run_app(script, [("bob_sent", bob_sends), ("bob_done", bob_finishes)], timeout=90)
        self.assertEqual(rc, 0, err + out)
        got = os.path.join(self.root, "Miychat Downloads", "Pokemon.sav")
        self.assertTrue(os.path.exists(got), os.listdir(self.root))
        with open(got, "rb") as f: self.assertEqual(f.read(), data)

    async def test_decline_in_the_app(self):
        self.write(self.broot + "/Saves/No.srm", b"x" * 900)
        async def bob_sends():
            await asyncio.sleep(1.0)
            await self.bob.send({"t": "file_send", "to": "crumbo", "path": self.broot + "/Saves/No.srm", "cid": 1})
        async def bob_sees_decline():
            await self.bob.until("file_declined", 20)
        script = LOGIN + """
expect nf 1
sync bob_sent
expect xfer offer
expect screen offer
key b
sync bob_declined
expect xfer declined
"""
        rc, out, err = await self.run_app(script, [("bob_sent", bob_sends), ("bob_declined", bob_sees_decline)], timeout=60)
        self.assertEqual(rc, 0, err + out)
        self.assertFalse(os.path.exists(os.path.join(self.root, "Miychat Downloads")))


if __name__ == "__main__":
    unittest.main()
