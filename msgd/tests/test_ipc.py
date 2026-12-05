"""End-to-end tests of msgd's local app socket: real server + real msgd-native binary + fake app.
Run:  cd msgd && ./build-native.sh && python3 -m unittest discover -s tests -v"""
import asyncio
import json
import os
import socket
import struct
import sys
import tempfile
import threading
import time
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, os.path.join(ROOT, "..", "server"))
from client import WSClient  # noqa: E402
from server import Server  # noqa: E402

MSGD = os.environ.get("MSGD_BIN") or os.path.join(ROOT, "msgd-native")


class FakeApp:
    def __init__(self, r, w):
        self.r, self.w = r, w

    @classmethod
    async def connect(cls, path):
        for _ in range(50):
            if os.path.exists(path):
                break
            await asyncio.sleep(0.1)
        return cls(*await asyncio.open_unix_connection(path))

    async def send(self, obj):
        self.w.write((json.dumps(obj) + "\n").encode())
        await self.w.drain()

    async def recv(self, timeout=5):
        line = await asyncio.wait_for(self.r.readline(), timeout)
        if not line:
            raise EOFError("msgd closed the socket")
        return json.loads(line)

    async def until(self, t, timeout=6):
        end = asyncio.get_event_loop().time() + timeout
        while True:
            m = await self.recv(max(0.1, end - asyncio.get_event_loop().time()))
            if m["t"] == t:
                return m

    async def until_state(self, state, timeout=8):
        end = asyncio.get_event_loop().time() + timeout
        while True:
            m = await self.until("status", max(0.1, end - asyncio.get_event_loop().time()))
            if m["state"] == state:
                return m

    def close(self):
        self.w.close()


class Base(unittest.IsolatedAsyncioTestCase):
    async def asyncSetUp(self):
        if not os.path.exists(MSGD):
            self.skipTest("run ./build-native.sh first")
        self.tmp = tempfile.TemporaryDirectory()
        t = self.tmp.name
        self.srv = Server(t + "/t.db", port=0, scrypt_n=2 ** 10, burst=20)
        await self.srv.start()
        self.url = "ws://127.0.0.1:%d/miychat/ws" % self.srv.port
        self.udp = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.udp.bind(("127.0.0.1", 0))
        self.dir, self.sock = t + "/dev", t + "/msgd.sock"
        os.mkdir(self.dir)
        self.cfg = self.dir + "/config"
        with open(self.cfg, "w") as f:
            f.write("host=127.0.0.1\nport=%d\ntls=0\nvibe=0\nforce_retroarch=1\nreply=0\nra_port=%d\n"
                    % (self.srv.port, self.udp.getsockname()[1]))
        self.env = dict(os.environ, MIYCHAT_DIR=self.dir, MIYCHAT_SOCK=self.sock)
        self.procs, self.clients, self.apps = [], [], []

    async def asyncTearDown(self):
        for a in self.apps:
            a.close()
        for c in self.clients:
            await c.close()
        for p in self.procs:
            if p.returncode is None:
                p.terminate()
                try:
                    await asyncio.wait_for(p.wait(), 5)
                except asyncio.TimeoutError:
                    p.kill()
        await self.srv.stop()
        self.udp.close()
        self.tmp.cleanup()

    async def start_msgd(self):
        p = await asyncio.create_subprocess_exec(MSGD, env=self.env, stderr=asyncio.subprocess.PIPE)
        self.procs.append(p)
        return p

    async def app(self):
        a = await FakeApp.connect(self.sock)
        self.apps.append(a)
        return a

    async def logged_in_app(self, name="dev"):
        await self.start_msgd()
        a = await self.app()
        await a.until_state("not_logged_in")
        await a.send({"t": "signup", "user": name, "pass": "secret123"})
        ok = await a.until("auth_ok")
        self.assertEqual(ok["user"], name)
        await a.until_state("connected")
        return a, ok

    async def alice(self):
        c = await WSClient.connect(self.url)
        self.clients.append(c)
        await c.send({"t": "signup", "user": "alice", "pass": "secret1"})
        await self.until(c, "auth_ok")
        return c

    async def until(self, c, t, timeout=5):
        while True:
            m = await c.recv(timeout)
            if m["t"] == t:
                return m

    def read_cfg(self):
        with open(self.cfg) as f:
            return dict(l.rstrip("\n").split("=", 1) for l in f if "=" in l)

    async def udp_recv(self, timeout):
        self.udp.settimeout(timeout)
        try:
            return (await asyncio.to_thread(self.udp.recvfrom, 512))[0]
        except socket.timeout:
            return None


class TestIPC(Base):
    async def test_login_via_app_saves_token_and_keeps_it_from_the_app(self):
        a, ok = await self.logged_in_app()
        self.assertNotIn("token", ok)
        cfg = self.read_cfg()
        self.assertEqual((cfg["user"], cfg["receive"]), ("dev", "1"))
        self.assertGreater(len(cfg["token"]), 20)
        fr = await a.until("hello")
        self.assertEqual(fr["friends"], [])

    async def test_bad_login_reports_error(self):
        await self.start_msgd()
        a = await self.app()
        await a.until_state("not_logged_in")
        await a.send({"t": "login", "user": "nobody", "pass": "whatever1"})
        e = await a.until("error")
        self.assertEqual(e["code"], "bad_credentials")
        self.assertNotIn("token", self.read_cfg())

    async def test_commands_before_login_are_refused(self):
        await self.start_msgd()
        a = await self.app()
        await a.until_state("not_logged_in")
        await a.send({"t": "send", "to": "alice", "text": "hi"})
        self.assertEqual((await a.until("error"))["code"], "offline")
        await a.send({"t": "bogus"})
        self.assertEqual((await a.until("error"))["code"], "unknown_command")

    async def test_chat_roundtrip_and_popup_suppression(self):
        a, _ = await self.logged_in_app()
        al = await self.alice()
        await al.send({"t": "friend_req", "user": "dev"})
        self.assertEqual((await a.until("friend_req"))["from"], "alice")
        await a.send({"t": "friend_ok", "user": "alice"})
        await self.until(al, "friend_ok")
        # app -> alice
        await a.send({"t": "send", "to": "alice", "text": "hello from the app", "cid": 7})
        self.assertEqual((await a.until("sent"))["cid"], 7)
        self.assertEqual((await self.until(al, "msg"))["text"], "hello from the app")
        # alice -> app: forwarded live, stored, and NO pop-up while the app is open
        await al.send({"t": "send", "to": "dev", "text": "hi dev"})
        m = await a.until("msg")
        self.assertEqual((m["from"], m["text"]), ("alice", "hi dev"))
        self.assertIsNone(await self.udp_recv(1.5))
        with open(self.dir + "/inbox.jsonl") as f:
            self.assertIn("hi dev", f.read())
        # app closes -> pop-up works again
        a.close()
        await asyncio.sleep(0.5)
        await al.send({"t": "send", "to": "dev", "text": "popup now"})
        self.assertEqual(await self.udp_recv(4), b"SHOW_MSG alice: popup now")

    async def test_app_attaching_mid_session_gets_status_and_fresh_roster(self):
        a, _ = await self.logged_in_app()
        al = await self.alice()
        await al.send({"t": "friend_req", "user": "dev"})
        await a.until("friend_req")
        await a.send({"t": "friend_ok", "user": "alice"})
        await a.until("friends")
        a.close()
        b = await self.app()
        self.assertEqual((await b.until("status"))["state"], "connected")
        fr = await b.until("friends")
        self.assertEqual([f["user"] for f in fr["friends"]], ["alice"])

    async def test_logout_clears_login(self):
        a, _ = await self.logged_in_app()
        await a.send({"t": "logout"})
        await a.until_state("not_logged_in", 10)
        cfg = self.read_cfg()
        self.assertEqual((cfg.get("token", ""), cfg.get("user", "")), ("", ""))
        self.assertEqual(self.srv.db.execute("select count(*) from tokens").fetchone()[0], 0)

    async def test_quit_exits_cleanly_and_removes_socket(self):
        await self.start_msgd()
        p = self.procs[-1]
        a = await self.app()
        await a.until_state("not_logged_in")
        await a.send({"t": "quit"})
        self.assertEqual(await asyncio.wait_for(p.wait(), 5), 0)
        self.assertFalse(os.path.exists(self.sock))

    async def test_second_instance_refuses_to_start(self):
        await self.start_msgd()
        a = await self.app()
        await a.until_state("not_logged_in")
        p2 = await self.start_msgd()
        self.assertEqual(await asyncio.wait_for(p2.wait(), 5), 0)
        err = (await p2.stderr.read()).decode()
        self.assertIn("already running", err)
        await a.send({"t": "status"})  # first instance still serves
        await a.until("status")

    async def test_reconnects_after_server_drop_keeping_the_app_attached(self):
        a, _ = await self.logged_in_app()
        for c in list(self.srv.conns.get("dev", [])):
            c.close()
        await a.until_state("offline", 6)
        await a.until_state("connected", 10)
        await a.send({"t": "status"})
        await a.until("status")


class FakeMailer:
    def __init__(self):
        self.sent = []

    def send(self, to, subject, body):
        self.sent.append((to, body))


class TestRecoveryViaMsgd(Base):
    async def test_forgot_password_through_the_helper(self):
        self.srv.mailer = mail = FakeMailer()
        c = await WSClient.connect(self.url)
        self.clients.append(c)
        await c.send({"t": "signup", "user": "dev", "pass": "oldpass1", "email": "dev@example.com"})
        await self.until(c, "auth_ok")
        await self.start_msgd()
        a = await self.app()
        await a.until_state("not_logged_in")
        await a.send({"t": "reset_request", "user": "dev"})
        self.assertEqual((await a.until("reset_sent"))["minutes"], 15)
        code = mail.sent[-1][1].split("code is ")[1][:6]
        await a.send({"t": "reset_confirm", "user": "dev", "code": "123456", "pass": "newpass1"})
        self.assertEqual((await a.until("error"))["code"], "bad_code")
        await a.send({"t": "reset_confirm", "user": "dev", "code": code, "pass": "newpass1"})
        await a.until("reset_ok")
        await a.send({"t": "login", "user": "dev", "pass": "newpass1"})
        self.assertEqual((await a.until("auth_ok"))["user"], "dev")

    async def test_signup_with_email_and_set_email(self):
        self.srv.mailer = FakeMailer()
        await self.start_msgd()
        a = await self.app()
        await a.until_state("not_logged_in")
        await a.send({"t": "signup", "user": "dev", "pass": "secret123", "email": "dev@example.com"})
        await a.until("auth_ok")
        self.assertEqual(self.srv.db.execute("select email from users").fetchone()[0], "dev@example.com")
        hello = await a.until("hello")
        self.assertTrue(hello["has_email"])
        await a.send({"t": "set_email", "email": ""})
        self.assertFalse((await a.until("email_set"))["has_email"])


class TestReplyFromGame(Base):
    """L+R after a pop-up pauses the game, offers canned replies, and resumes (fake RetroArch UDP + fake buttons via a FIFO)."""
    K = {"L": 18, "R": 20, "A": 57, "B": 29, "X": 42, "Y": 56}

    async def asyncSetUp(self):
        await super().asyncSetUp()
        with open(self.cfg, "a") as f:
            f.write("reply=1\nreply_window=%d\n" % getattr(self, "window", 6))
        self.fifo = self.tmp.name + "/ev"
        os.mkfifo(self.fifo)
        self.env["MIYCHAT_EVDEV"] = self.fifo
        self.ra_log, self.ra_state, self.ra_stop, self.ev = [], b"PLAYING", False, None
        self.udp.settimeout(0.1)
        self.ra_thread = threading.Thread(target=self._ra, daemon=True)
        self.ra_thread.start()

    def _ra(self):
        while not self.ra_stop:
            try:
                d, addr = self.udp.recvfrom(512)
            except (socket.timeout, OSError):
                continue
            self.ra_log.append(d.decode())
            if d == b"GET_STATUS":
                self.udp.sendto(b"GET_STATUS " + self.ra_state + b" game,00000000", addr)

    async def asyncTearDown(self):
        self.ra_stop = True
        self.ra_thread.join(2)
        if self.ev is not None:
            os.close(self.ev)
        await super().asyncTearDown()

    async def setup_friends(self):
        a, _ = await self.logged_in_app()
        al = await self.alice()
        await al.send({"t": "friend_req", "user": "dev"})
        await a.until("friend_req")
        await a.send({"t": "friend_ok", "user": "alice"})
        await self.until(al, "friend_ok")
        a.close()
        await asyncio.sleep(0.5)
        return al

    async def wait_ra(self, pred, timeout=5):
        end = time.time() + timeout
        while time.time() < end:
            for m in self.ra_log:
                if pred(m):
                    return m
            await asyncio.sleep(0.05)
        self.fail("RetroArch never got the expected command; saw %r" % self.ra_log)

    async def press(self, *keys):
        """open the button FIFO (msgd opens its end when the pop-up arms it) and press the keys"""
        for _ in range(100):
            try:
                self.ev = os.open(self.fifo, os.O_WRONLY | os.O_NONBLOCK) if self.ev is None else self.ev
                break
            except OSError:
                await asyncio.sleep(0.05)
        def ev(k, v):
            os.write(self.ev, struct.pack("@llHHi", 0, 0, 1, self.K[k], v))
        if keys == ("L", "R"):                           # the reply chord is L+R pressed twice
            for _ in range(2):
                for k in keys:
                    ev(k, 1)
                await asyncio.sleep(0.1)
                for k in keys:
                    ev(k, 0)
                await asyncio.sleep(0.1)
            return
        for k in keys:
            ev(k, 1)
            await asyncio.sleep(0.05)

    async def popup_and_chord(self, al, text="want to play?"):
        await al.send({"t": "send", "to": "dev", "text": text})
        await self.wait_ra(lambda m: m.startswith("SHOW_MSG alice: " + text))
        await self.press("L", "R")

    async def test_chord_pauses_sends_the_reply_and_resumes(self):
        al = await self.setup_friends()
        await al.send({"t": "send", "to": "dev", "text": "want to play?"})
        hint = await self.wait_ra(lambda m: m.startswith("SHOW_MSG alice: want to play?"))
        self.assertTrue(hint.endswith("[L+R twice to reply]"), hint)
        await self.press("L", "R")
        await self.wait_ra(lambda m: m == "GET_STATUS")
        await self.wait_ra(lambda m: m == "PAUSE_TOGGLE")
        lst = await self.wait_ra(lambda m: m.startswith("SHOW_MSG Reply to alice:"))
        self.assertIn("A brb", lst)
        self.assertIn("X cancel", lst)
        await self.press("A")
        self.assertEqual((await self.until(al, "msg"))["text"], "brb")
        await self.wait_ra(lambda m: m.startswith("SHOW_MSG Sent to alice:"))
        await asyncio.sleep(0.3)
        self.assertEqual(self.ra_log.count("PAUSE_TOGGLE"), 2, self.ra_log)       # paused, then resumed

    async def test_one_press_of_the_chord_is_not_enough(self):
        al = await self.setup_friends()
        await al.send({"t": "send", "to": "dev", "text": "hey"})
        await self.wait_ra(lambda m: m.startswith("SHOW_MSG alice: hey"))
        for _ in range(100):
            try:
                self.ev = os.open(self.fifo, os.O_WRONLY | os.O_NONBLOCK)
                break
            except OSError:
                await asyncio.sleep(0.05)
        for v in (1, 0):
            for k in ("L", "R"):
                os.write(self.ev, struct.pack("@llHHi", 0, 0, 1, self.K[k], v))
            await asyncio.sleep(0.1)
        await asyncio.sleep(2)                            # too slow for a second press to count
        for k in ("L", "R"):
            os.write(self.ev, struct.pack("@llHHi", 0, 0, 1, self.K[k], 1))
        await asyncio.sleep(0.5)
        self.assertNotIn("GET_STATUS", self.ra_log)

    async def test_second_choice_uses_quick_txt(self):
        with open(self.dir + "/quick.txt", "w") as f:
            f.write("one\ntwo\nthree\nfour\n")
        al = await self.setup_friends()
        await self.popup_and_chord(al)
        await self.wait_ra(lambda m: m.startswith("SHOW_MSG Reply to alice:  A one   B two   Y three"))
        await self.press("Y")
        self.assertEqual((await self.until(al, "msg"))["text"], "three")

    async def test_cancel_sends_nothing_and_resumes(self):
        al = await self.setup_friends()
        await self.popup_and_chord(al)
        await self.wait_ra(lambda m: m.startswith("SHOW_MSG Reply to alice:"))
        await self.press("X")
        await self.wait_ra(lambda m: m == "SHOW_MSG Reply cancelled")
        await asyncio.sleep(0.3)
        self.assertEqual(self.ra_log.count("PAUSE_TOGGLE"), 2, self.ra_log)
        end = time.time() + 1.5                          # alice must not get a message from dev
        while time.time() < end:
            try:
                m = await al.recv(0.3)
            except asyncio.TimeoutError:
                continue
            self.assertNotEqual(m["t"], "msg", m)

    async def test_already_paused_game_is_not_toggled(self):
        self.ra_state = b"PAUSED"
        al = await self.setup_friends()
        await self.popup_and_chord(al)
        await self.wait_ra(lambda m: m.startswith("SHOW_MSG Reply to alice:"))
        await self.press("B")
        self.assertEqual((await self.until(al, "msg"))["text"], "gg!")
        await asyncio.sleep(0.3)
        self.assertNotIn("PAUSE_TOGGLE", self.ra_log)

    async def test_chord_after_the_window_does_nothing(self):
        with open(self.cfg, "a") as f:
            f.write("reply_window=3\n")
        al = await self.setup_friends()
        await al.send({"t": "send", "to": "dev", "text": "late"})
        await self.wait_ra(lambda m: m.startswith("SHOW_MSG alice: late"))
        await asyncio.sleep(4)
        with self.assertRaises(OSError):                 # msgd closed the button device again
            for _ in range(20):
                fd = os.open(self.fifo, os.O_WRONLY | os.O_NONBLOCK)
                os.close(fd)
                await asyncio.sleep(0.05)
        self.assertNotIn("GET_STATUS", self.ra_log)

    async def test_switched_off_means_no_hint_and_no_listening(self):
        with open(self.cfg, "a") as f:
            f.write("reply=0\n")
        al = await self.setup_friends()
        await al.send({"t": "send", "to": "dev", "text": "plain"})
        m = await self.wait_ra(lambda m: m.startswith("SHOW_MSG alice: plain"))
        self.assertEqual(m, "SHOW_MSG alice: plain")
        with self.assertRaises(OSError):
            os.open(self.fifo, os.O_WRONLY | os.O_NONBLOCK)

    async def test_reply_while_offline_says_so_and_resumes(self):
        al = await self.setup_friends()
        await self.popup_and_chord(al)
        await self.wait_ra(lambda m: m.startswith("SHOW_MSG Reply to alice:"))
        for c in list(self.srv.conns.get("dev", [])):
            c.close()
        await asyncio.sleep(0.3)
        await self.press("A")
        await self.wait_ra(lambda m: m.startswith("SHOW_MSG Offline") or m.startswith("SHOW_MSG Not sent") or m.startswith("SHOW_MSG Sent"))
        await asyncio.sleep(0.3)
        self.assertEqual(self.ra_log.count("PAUSE_TOGGLE"), 2, self.ra_log)


if __name__ == "__main__":
    unittest.main()
