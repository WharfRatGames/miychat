"""Full-stack UI tests: the real app (headless, scripted buttons) + real msgd + real server.
Run: cd miychat && make build/miychat-native build/fonts.dat && (cd ../msgd && ./build-native.sh) && python3 -m unittest discover -s tests -v"""
import asyncio, os, sys, tempfile, unittest, json

HERE = os.path.dirname(os.path.abspath(__file__)); ROOT = os.path.dirname(HERE)
sys.path.insert(0, os.path.join(ROOT, "..", "server"))
from client import WSClient  # noqa: E402
from server import Server  # noqa: E402

APP = os.path.join(ROOT, "build", "miychat-native"); MSGD = os.path.join(ROOT, "..", "msgd", "msgd-native")


class AppBase(unittest.IsolatedAsyncioTestCase):
    async def asyncSetUp(self):
        for f in (APP, MSGD):
            if not os.path.exists(f):
                self.skipTest("build first: " + f)
        self.tmp = tempfile.TemporaryDirectory(); t = self.tmp.name; self.keep = os.environ.get("KEEP_SHOTS")
        self.srv = Server(t + "/t.db", port=0, scrypt_n=2 ** 10, burst=20); await self.srv.start()
        self.url = "ws://127.0.0.1:%d/miychat/ws" % self.srv.port
        self.dir, self.sock, self.out = t + "/dev", t + "/msgd.sock", t + "/out"
        os.mkdir(self.dir); os.mkdir(self.out)
        with open(self.dir + "/config", "w") as f:
            f.write("host=127.0.0.1\nport=%d\ntls=0\nvibe=0\npopups=0\n" % self.srv.port)
        self.root = t + "/sd"; os.mkdir(self.root)
        self.env = dict(os.environ, MIYCHAT_DIR=self.dir, MIYCHAT_SOCK=self.sock, SDL_VIDEODRIVER="dummy",
                        MC_ASSETS=os.path.join(ROOT, "build"), MIYCHAT_ROOT=self.root, MIYCHAT_LOCAL_IP="127.0.0.1")
        self.msgd = await asyncio.create_subprocess_exec(MSGD, env=self.env, stderr=asyncio.subprocess.DEVNULL)
        self.clients = []

    async def asyncTearDown(self):
        for c in self.clients: await c.close()
        if self.msgd.returncode is None:
            self.msgd.terminate(); await self.msgd.wait()
        await self.srv.stop()
        if self.keep:
            import shutil; shutil.copytree(self.out, self.keep, dirs_exist_ok=True)
        self.tmp.cleanup()

    async def run_app(self, script, steps=None, timeout=60):
        """steps: {sync_name: coroutine function} run when the script reaches `sync name`."""
        path = self.tmp.name + "/script.txt"
        with open(path, "w") as f: f.write(script)
        p = await asyncio.create_subprocess_exec(APP, "--script", path, "--out", self.out, env=self.env,
                                                 stdout=asyncio.subprocess.PIPE, stderr=asyncio.subprocess.PIPE)
        async def driver():
            for name, fn in (steps or []):
                await fn()
                open(os.path.join(self.out, name), "w").close()
        d = asyncio.create_task(driver())
        out, err = await asyncio.wait_for(p.communicate(), timeout); d.cancel()
        return p.returncode, out.decode(), err.decode()

    async def user(self, name):
        c = await WSClient.connect(self.url); self.clients.append(c)
        await c.send({"t": "signup", "user": name, "pass": "secret1"})
        while (await c.recv())["t"] != "auth_ok": pass
        return c

    async def until(self, c, t, timeout=5):
        while True:
            m = await c.recv(timeout)
            if m["t"] == t: return m


SIGNUP = """
expect screen login
key up
key right
expect screen signup
shot signup_empty
key start
shot signup_error
key a
text Crumbo
key start
key a
text secret123
key start
key a
text secret123
key start
key a
text crumbo@example.com
key start
shot signup_filled
key a
expect screen friends
"""
LOGIN = """
expect screen login
shot login_start
key a
text Crumbo
key start
key a
text secret123
key start
key a
expect screen friends
shot friends_empty
"""


class TestApp(AppBase):
    async def test_signup_through_the_ui(self):
        script = SIGNUP    # switch to the Sign up tab first
        rc, out, err = await self.run_app(script)
        self.assertEqual(rc, 0, err)
        self.assertEqual(self.srv.db.execute("select name,email from users").fetchall(), [("crumbo", "crumbo@example.com")])

    async def test_empty_friends_says_reconnecting_when_offline(self):
        c = await WSClient.connect(self.url); self.clients.append(c)         # the account LOGIN signs in to
        await c.send({"t": "signup", "user": "crumbo", "pass": "secret123"})
        while (await c.recv())["t"] != "auth_ok": pass
        async def drop():
            while not os.path.exists(self.out + "/friends_empty_online.bmp"): await asyncio.sleep(0.05)
            await self.srv.stop()
        script = LOGIN.replace("expect screen friends\nshot friends_empty", "expect screen friends\nexpect conn connected\nshot friends_empty_online\nsync drop\nwait 1500\nexpect conn offline\nshot friends_empty_offline")
        rc, out, err = await self.run_app(script, steps=[("drop", drop)])
        self.assertEqual(rc, 0, err + out)
        self.srv.stop = lambda: asyncio.sleep(0)       # already stopped: teardown must not stop it twice

    async def test_ra_page_from_settings(self):
        sys.path.insert(0, os.path.join(ROOT, "..", "server", "tests"))
        from test_server import FakeRA
        self.srv.ra = FakeRA()
        c = await WSClient.connect(self.url); self.clients.append(c)
        await c.send({"t": "signup", "user": "crumbo", "pass": "secret123"})
        while (await c.recv())["t"] != "auth_ok": pass
        await c.send({"t": "set_ra", "user": "CrumboRA"}); await self.until(c, "ra_set")
        b = await self.user("beyoo")                                   # a friend with a linked RA name
        await b.send({"t": "set_ra", "user": "BeyooRA"}); await self.until(b, "ra_set")
        await b.send({"t": "friend_req", "user": "crumbo"}); await self.until(c, "friend_req")
        await c.send({"t": "friend_ok", "user": "beyoo"}); await self.until(b, "friends")
        script = LOGIN.replace("expect screen friends\nshot friends_empty",
            "expect screen friends\nwait 800\nkey x\nexpect screen fmenu\nkey down\nkey down\nkey down\nkey down\nkey down\nshot ra_friend_menu\nkey a\nexpect screen ra\nwait 1000\nshot ra_friend_page\nkey b\nexpect screen friends\n"
            "key down\nkey right\nkey right\nkey a\nexpect screen profile\nkey right\nkey right\nshot ra_self_profile\nkey a\nexpect screen ra\nwait 1000\nshot ra_page\nkey b\nkey b\nexpect screen friends\n"
            "key y\nkey y\nkey y\nkey y\nkey right\nexpect screen settings\n" + "key down\n" * 13 + "shot ra_settings_row")
        rc, out, err = await self.run_app(script)
        self.assertEqual(rc, 0, err + out)

    async def test_status_and_bio_from_my_profile(self):
        c = await WSClient.connect(self.url); self.clients.append(c)
        await c.send({"t": "signup", "user": "crumbo", "pass": "secret123"})
        while (await c.recv())["t"] != "auth_ok": pass
        script = LOGIN.replace("expect screen friends\nshot friends_empty",
            "expect screen friends\nwait 800\nkey right\nkey right\nkey a\nexpect screen profile\nkey a\nexpect screen myfield\nshot my_status_empty\nkey a\nexpect screen keyboard\ntext grinding Zelda\nkey start\nexpect screen myfield\nwait 600\nshot my_status\nkey b\nexpect screen profile\nkey right\nkey a\nexpect screen myfield\nkey a\nexpect screen keyboard\ntext Miyoo tinkerer\nkey start\nexpect screen myfield\nwait 800\nshot my_about")
        rc, out, err = await self.run_app(script)
        self.assertEqual(rc, 0, err + out)
        self.assertEqual(self.srv.db.execute("select status,bio from users where name='crumbo'").fetchone(), ("grinding Zelda", "Miyoo tinkerer"))

    async def test_profile_picture_from_my_profile(self):
        c = await WSClient.connect(self.url); self.clients.append(c)
        await c.send({"t": "signup", "user": "crumbo", "pass": "secret123"})
        while (await c.recv())["t"] != "auth_ok": pass
        script = LOGIN.replace("expect screen friends\nshot friends_empty",
            "expect screen friends\nwait 800\nkey right\nkey right\nkey a\nexpect screen profile\nshot profile_no_picture\nkey right\nkey right\nkey right\nkey a\nexpect screen avatar\nshot avatar_picker\n"
            "key right\nkey right\nkey a\nwait 600\nkey down\nkey down\nkey down\nkey down\nkey down\nkey right\nkey a\nwait 800\nshot avatar_picked\nkey b\nexpect screen profile\nshot profile_picture\nkey b\nexpect screen friends")
        rc, out, err = await self.run_app(script)
        self.assertEqual(rc, 0, err + out)
        self.assertEqual(self.srv.db.execute("select icon,icon_bg from users where name='crumbo'").fetchone(), (2, 4))      # seven across: the last row has three icons, so the cursor keeps its column on the way down to the colours

    async def test_b_backs_out_of_an_empty_message(self):
        # the wait: the helper's "not logged in" must arrive before the demo data, or it puts the login screen over it
        rc, out, err = await self.run_app("wait 1500\ndemo\nkey a\nexpect screen chat\nkey a\nexpect screen keyboard\ntext hi\nkey b\nkey b\nexpect screen keyboard\nkey b\nexpect screen chat\n")      # B deletes; once nothing is left it backs out
        self.assertEqual(rc, 0, err + out)

    async def test_exit_asks_first(self):
        rc, out, err = await self.run_app("wait 1500\ndemo\nkey b\nexpect screen exit\nshot exit_stay\nkey b\n")      # B stays (the app goes on)
        self.assertEqual(rc, 0, err + out)
        rc, out, err = await self.run_app("wait 1500\ndemo\nkey b\nexpect screen exit\nkey right\nshot exit_exit\nkey a\n")                    # Exit leaves the app
        self.assertEqual(rc, 0, err + out)

    async def test_bad_password_shows_error_and_stays_on_login(self):
        await self.user("crumbo")
        rc, out, err = await self.run_app(LOGIN.replace("expect screen friends\nshot friends_empty", "wait 1500\nexpect screen login\nshot bad_login"))
        self.assertEqual(rc, 0, err)            # (crumbo exists with another password; the UI uses Log in by default)

    async def test_friend_and_chat_roundtrip(self):
        alice = await self.user("alice")
        async def befriend():
            dev = await WSClient.connect(self.url); self.clients.append(dev)
            await dev.send({"t": "login", "user": "crumbo", "pass": "secret123"})
            await self.until(dev, "auth_ok")
            await alice.send({"t": "friend_req", "user": "crumbo"}); await self.until(dev, "friend_req")
            await dev.send({"t": "friend_ok", "user": "alice"}); await self.until(alice, "friend_ok")
        async def alice_gets_and_replies():
            m = await self.until(alice, "msg"); self.assertEqual(m["text"], "hello alice")
            await alice.send({"t": "send", "to": "crumbo", "text": "hey crumbo, 😀 ok"})
        script = LOGIN + """
sync friends_ready
expect nf 1
shot friends_one
key a
expect screen chat
key x
key a
text hello alice
key start
sync alice_done
expect msg alice hey crumbo, 😀 ok
shot chat_roundtrip
key b
expect screen friends
shot friends_after
"""
        # signup account first so the LOGIN script's "Log in" works: do it with the real server beforehand
        c = await WSClient.connect(self.url); self.clients.append(c)
        await c.send({"t": "signup", "user": "crumbo", "pass": "secret123"}); await self.until(c, "auth_ok")
        rc, out, err = await self.run_app(script, [("friends_ready", befriend), ("alice_done", alice_gets_and_replies)])
        self.assertEqual(rc, 0, err + out)
        self.assertEqual(self.srv.db.execute("select count(*) from messages").fetchone()[0], 2)


class TestGroupChat(AppBase):
    async def test_group_names_who_read_the_newest_message(self):
        """The names go under the newest message of mine that somebody has read, and follow the readers; a refresh of the group or the friends list keeps them."""
        import json
        ev = lambda **k: "event " + json.dumps(k, separators=(",", ":")) + "\n"
        mem = [{"user": u, "display": d} for u, d in (("crumbo", "crumbo"), ("ann", "Ann"), ("bob", "bob"))]
        grp = dict(gid=1, name="Crew", owner="ann", members=mem)
        msgs = [{"id": i, "from": f, "text": "m%d" % i, "ts": 1796427660 + i} for i, f in ((1, "crumbo"), (2, "ann"), (3, "crumbo"))]
        s = "wait 1500\ndemo\n" + ev(t="friends", friends=[], groups=[grp]) + "key a\nexpect screen chat\n"
        s += ev(t="group_history", gid=1, msgs=msgs, reads={"crumbo": 3, "ann": 0, "bob": 0}) + "expect seen\nshot seen_none\n"
        s += ev(t="group_read", gid=1, by="ann", upto=2) + "expect seen seen by Ann\nshot seen_older\n"
        s += ev(t="group_read", gid=1, by="crumbo", upto=3) + "expect seen seen by Ann\n"          # my own reading is not shown
        s += ev(t="group_read", gid=1, by="bob", upto=3) + "expect seen seen by bob\n"
        s += ev(t="group_read", gid=1, by="ann", upto=3) + "expect seen seen by Ann, bob\n"
        s += ev(t="group", **grp) + "expect seen seen by Ann, bob\n" + ev(t="friends", friends=[], groups=[grp]) + "expect seen seen by Ann, bob\nshot seen_all\n"
        s += ev(t="gmsg", gid=1, id=4, text="m4", ts=1796427670, **{"from": "crumbo"}) + "expect seen seen by Ann, bob\nshot seen_newer_sent\n"
        late = dict(grp, members=mem + [{"user": "cat", "display": "cat", "since": 4}])                # joined after message 4
        s += ev(t="group", **late) + ev(t="group_read", gid=1, by="cat", upto=4) + "expect seen seen by Ann, bob\n"
        s += ev(t="gmsg", gid=1, id=5, text="m5", ts=1796427680, **{"from": "crumbo"}) + ev(t="group_read", gid=1, by="cat", upto=5) + "expect seen seen by cat\n"
        rc, out, err = await self.run_app(s); self.assertEqual(rc, 0, err + out)

    async def test_group_chat_in_the_app(self):
        alice = await self.user("alice")
        async def make_group():
            dev = await WSClient.connect(self.url); self.clients.append(dev)
            await dev.send({"t": "login", "user": "crumbo", "pass": "secret123"}); await self.until(dev, "auth_ok")
            await alice.send({"t": "friend_req", "user": "crumbo"}); await self.until(dev, "friend_req")
            await dev.send({"t": "friend_ok", "user": "alice"}); await self.until(alice, "friend_ok")
            await alice.send({"t": "group_create", "name": "Crew", "members": ["crumbo"]}); await self.until(alice, "group")
            await alice.send({"t": "group_send", "gid": 1, "text": "hi crew"})
        async def alice_replies():
            while True:
                m = await self.until(alice, "gmsg")
                if m["text"] == "hello group": break
            await alice.send({"t": "group_read", "gid": 1, "upto": m["id"]})
            await alice.send({"t": "group_send", "gid": 1, "text": "welcome!"})
        script = LOGIN + """
sync made
expect nf 2
shot group_list
key a
expect screen chat
expect msg #1 hi crew
shot group_chat
key a
text hello group
key start
sync alice_done
expect msg #1 welcome!
expect seen seen by alice
key down
key right
key right
key a
expect screen group
shot group_people
key down
key down
key down
key a
wait 600
shot group_muted
key b
key b
expect screen friends
"""
        c = await WSClient.connect(self.url); self.clients.append(c)
        await c.send({"t": "signup", "user": "crumbo", "pass": "secret123"}); await self.until(c, "auth_ok")
        rc, out, err = await self.run_app(script, [("made", make_group), ("alice_done", alice_replies)])
        self.assertEqual(rc, 0, err + out)
        self.assertEqual(self.srv.db.execute("select count(*) from group_msgs where sender!='*'").fetchone()[0], 3)
        self.assertEqual(self.srv.db.execute("select user,key from chat_mutes").fetchall(), [("crumbo", "#1")])


class TestLoginFocus(AppBase):
    async def test_focus_reaches_forgot_password(self):
        rc, out, err = await self.run_app("""
expect screen login
key down
key down
shot focus_go
key right
shot focus_forgot
key left
key right
key a
expect screen reset
""")
        self.assertEqual(rc, 0, err + out)


class TestActionBars(AppBase):
    """Friends and Chat have a bar of D-pad selectable buttons; X/Y shortcuts keep working (demo data: 5 friends)."""
    DOWN = "key down\n"

    async def asyncSetUp(self):
        await super().asyncSetUp()
        self.msgd.terminate(); await self.msgd.wait()                 # demo data only: no helper to log in / route screens

    async def test_friends_bar_with_dpad(self):
        rc, out, err = await self.run_app("demo\nshot bar_friends_list\n" + self.DOWN * 5 + """shot bar_friends_bar
key right
shot bar_friends_settings
key a
expect screen settings
key b
expect screen friends
key left
key a
expect screen addfriend
key b
key up
key a
expect screen chat
""")
        self.assertEqual(rc, 0, err + out)

    async def test_profile_buttons_work_and_the_x_menu_too(self):
        rc, out, err = await self.run_app("demo\nkey right\nexpect screen profile\nshot profile_buttons\nkey a\nexpect screen chat\nkey b\nexpect screen profile\nkey right\nkey a\nexpect screen quick\nkey b\nexpect screen profile\nkey x\nexpect screen fmenu\nkey b\nexpect screen profile\nkey b\nexpect screen friends\n")
        self.assertEqual(rc, 0, err + out)

    async def test_friends_shortcuts_still_work(self):
        rc, out, err = await self.run_app("demo\nkey x\nexpect screen fmenu\nkey b\nexpect screen friends\nkey y\nexpect screen friends\n")
        self.assertEqual(rc, 0, err + out)

    async def test_friends_activity_sort_and_profile(self):
        rc, out, err = await self.run_app("""demo
shot act_friends
key y
shot act_sort_playing
key y
shot act_sort_unread
key y
shot act_sort_az
key y
expect screen friends
key right
expect screen profile
shot act_profile
key b
expect screen friends
key x
expect screen fmenu
shot act_friend_menu
key a
expect screen chat
key b
expect screen friends
key x
expect screen fmenu
key down
key a
expect screen quick
key b
expect screen friends
""")
        self.assertEqual(rc, 0, err + out)

    async def test_syncthing_skips_trade_files_toggle(self):
        """Settings > "Syncthing skips trade files" writes/removes "*.before-trade*" in the .stignore of the synced saves and states folders (other lines stay)."""
        base = self.root + "/Saves/CurrentProfile"
        os.makedirs(base + "/saves"); os.makedirs(base + "/states")
        with open(base + "/saves/.stignore", "w") as f: f.write("// mine\n*.cfg\n")
        self.env["MC_ROOT"] = self.root
        go = "demo\n" + "key down\n" * 5 + "key right\nkey a\nexpect screen settings\n" + "key down\n" * 9 + "shot st_row\nkey a\nshot st_on\n"
        rc, out, err = await self.run_app(go); self.assertEqual(rc, 0, err + out)
        for d in ("saves", "states"): self.assertIn("*.before-trade*", open(base + "/" + d + "/.stignore").read())
        txt = open(base + "/saves/.stignore").read(); self.assertIn("*.cfg", txt); self.assertIn("// mine", txt)
        self.assertIn("st_ignore=1", open(self.dir + "/config").read())
        rc, out, err = await self.run_app(go); self.assertEqual(rc, 0, err + out)
        for d in ("saves", "states"): self.assertNotIn("before-trade", open(base + "/" + d + "/.stignore").read())
        self.assertEqual(open(base + "/saves/.stignore").read(), "// mine\n*.cfg\n")
        self.assertIn("st_ignore=0", open(self.dir + "/config").read())

    async def test_activity_setting_screen(self):
        rc, out, err = await self.run_app("""demo
key down
key down
key down
key down
key down
key right
key a
expect screen settings
key down
key down
key down
key down
key down
key down
key down
key down
key down
key down
key a
expect screen activity
shot act_setting
key down
key a
key b
shot act_settings_row
""")
        self.assertEqual(rc, 0, err + out)
        self.assertIn("activity=game", open(self.dir + "/config").read())

    async def test_chat_bar_with_dpad(self):
        rc, out, err = await self.run_app("""demo
key a
expect screen chat
shot bar_chat_list
key down
shot bar_chat_bar
key right
shot bar_chat_quick
key a
expect screen quick
key b
expect screen chat
key down
key right
key right
key a
expect screen sendmenu
key b
key down
key a
expect screen keyboard
key select
expect screen chat
key x
expect screen sendmenu
""")
        self.assertEqual(rc, 0, err + out)


class FakeMailer:
    def __init__(self):
        self.sent = []

    def send(self, to, subject, body):
        self.sent.append((to, body))


class TestRecoveryUI(AppBase):
    async def test_forgot_password_flow(self):
        self.srv.mailer = mail = FakeMailer()
        c = await WSClient.connect(self.url); self.clients.append(c)
        await c.send({"t": "signup", "user": "crumbo", "pass": "oldpass1", "email": "crumbo@example.com"})
        await self.until(c, "auth_ok")
        async def read_code():
            for _ in range(100):
                if mail.sent: break
                await asyncio.sleep(0.1)
            self.code = mail.sent[-1][1].split("code is ")[1][:6]
            with open(self.tmp.name + "/code.txt", "w") as f: f.write(self.code)
        script = """
expect screen login
key down
key down
key down
key a
expect screen reset
key a
text crumbo
key start
shot reset_step1
key a
sync_wait_code
expect screen reset
shot reset_step2
key a
textfile code.txt
key start
key a
text newpass1
key start
key a
text newpass1
key start
shot reset_step2_filled
key a
expect screen login
shot login_after_reset
key a
text crumbo
key start
key a
text newpass1
key start
key a
expect screen friends
"""
        script = script.replace("sync_wait_code", "sync code_ready")
        rc, out, err = await self.run_app(script, [("code_ready", read_code)])
        self.assertEqual(rc, 0, err + out)


if __name__ == "__main__":
    unittest.main()
