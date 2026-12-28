"""End-to-end tests of msgd's local app socket: real server + real msgd-native binary + fake app.
Run:  cd msgd && ./build-native.sh && python3 -m unittest discover -s tests -v"""
import asyncio
import json
import os
import socket
import struct
import subprocess
import sys
import tempfile
import threading
import time
import unittest
import wave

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
        for n in range(40):                                        # the socket file is there a moment before msgd listens on it
            try: return cls(*await asyncio.open_unix_connection(path)); break
            except ConnectionRefusedError:
                if n == 39: raise
                await asyncio.sleep(0.05)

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
            f.write("host=127.0.0.1\nport=%d\ntls=0\nvibe=0\nreply=0\nra_port=%d\n"
                    % (self.srv.port, self.udp.getsockname()[1]))
        self.blog = t + "/banner.log"
        self.env = dict(os.environ, MIYCHAT_DIR=self.dir, MIYCHAT_SOCK=self.sock, MIYCHAT_BANNER_LOG=self.blog, MIYCHAT_IDLE_EVDEV="/dev/null", MIYCHAT_FORCE_RA="1")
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

    async def wait_banner(self, pred, timeout=5):
        end = time.time() + timeout
        while time.time() < end:
            if os.path.exists(self.blog):
                for l in open(self.blog).read().splitlines():
                    if pred(l):
                        return l
            await asyncio.sleep(0.05)
        self.fail("no banner; log: %r" % (open(self.blog).read() if os.path.exists(self.blog) else None))

    async def udp_recv(self, timeout):
        end = time.time() + timeout
        while True:                                  # msgd polls GET_STATUS for the activity line: not what these tests look for
            self.udp.settimeout(max(0.05, end - time.time()))
            try:
                d = (await asyncio.to_thread(self.udp.recvfrom, 512))[0]
            except socket.timeout:
                return None
            if d != b"GET_STATUS" or time.time() >= end:
                return d if d != b"GET_STATUS" else None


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
        self.assertFalse(os.path.exists(self.blog))
        with open(self.dir + "/inbox.jsonl") as f:
            self.assertIn("hi dev", f.read())
        # app closes -> pop-up works again
        a.close()
        await asyncio.sleep(0.5)
        await al.send({"t": "send", "to": "dev", "text": "popup now"})
        await self.wait_banner(lambda l: l == "alice|popup now|L+R twice to reply" or l == "alice|popup now|")

    async def test_group_message_reaches_the_app_and_pops_up_when_the_app_is_closed(self):
        a, _ = await self.logged_in_app()
        al = await self.alice()
        await al.send({"t": "friend_req", "user": "dev"})
        await a.until("friend_req")
        await a.send({"t": "friend_ok", "user": "alice"})
        await self.until(al, "friend_ok")
        await al.send({"t": "group_create", "name": "Crew", "members": ["dev"]})
        g = await a.until("group")
        gid = g["gid"]
        await al.send({"t": "group_send", "gid": gid, "text": "hi crew"})
        m = await a.until("gmsg")                                     # live, with the app open: forwarded, no pop-up
        while m["text"] != "hi crew": m = await a.until("gmsg")
        self.assertEqual((m["from"], m["gname"], m["fdisp"]), ("alice", "Crew", "alice"))
        self.assertFalse(os.path.exists(self.blog))
        await a.send({"t": "group_send", "gid": gid, "text": "hello from dev", "cid": 3})        # the app can write to the group through msgd
        self.assertEqual((await a.until("group_sent"))["cid"], 3)
        a.close()
        await asyncio.sleep(0.5)
        await al.send({"t": "group_send", "gid": gid, "text": "popup for the group"})
        await self.wait_banner(lambda l: l.startswith("alice in Crew|popup for the group|"))
        with open(self.dir + "/inbox.jsonl") as f:
            lines = f.read().splitlines()
        self.assertTrue(any('"from":"#%d"' % gid in l and "popup for the group" in l for l in lines))
        self.assertFalse(any("hello from dev" in l for l in lines))        # a user's own message is never "new"

    async def test_muted_chats_do_not_pop_up_or_count_as_unread(self):
        a, _ = await self.logged_in_app()
        al = await self.alice()
        await al.send({"t": "friend_req", "user": "dev"})
        await a.until("friend_req")
        await a.send({"t": "friend_ok", "user": "alice"})
        await self.until(al, "friend_ok")
        await a.send({"t": "chat_mute", "key": "alice", "on": True})
        await a.until("muted")
        a.close()
        await asyncio.sleep(0.5)
        await al.send({"t": "send", "to": "dev", "text": "shh, muted"})
        await asyncio.sleep(1.5)
        self.assertFalse(os.path.exists(self.blog))                      # no pop-up
        p = self.dir + "/inbox.jsonl"
        self.assertFalse(os.path.exists(p) and "shh, muted" in open(p).read())     # and nothing for the unread icon
        b = await self.app()
        await b.send({"t": "chat_mute", "key": "alice", "on": False})
        await b.until("muted")
        b.close()
        await asyncio.sleep(0.5)
        await al.send({"t": "send", "to": "dev", "text": "now loud"})
        await self.wait_banner(lambda l: l.startswith("alice|now loud|"))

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

    async def test_waking_from_sleep_checks_the_connection_at_once(self):
        """After the device sleeps the link is usually dead; msgd pings straight away instead of waiting out 30 s of silence."""
        a, _ = await self.logged_in_app()
        pings = []; orig = self.srv.h_ping
        self.srv.h_ping = lambda conn, msg: (pings.append(1), orig(conn, msg))
        await asyncio.sleep(1.5); self.assertEqual(pings, [])      # idle: no ping for 30 s
        open(self.dir + "/wake_now", "w").close()
        for _ in range(60):
            if pings: break
            await asyncio.sleep(0.05)
        self.assertTrue(pings, "no ping after waking")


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


class TestFileOfferBanner(Base):
    async def test_offer_shows_a_file_offer_card(self):
        a, _ = await self.logged_in_app()
        al = await self.alice()
        await al.send({"t": "friend_req", "user": "dev"})
        await a.until("friend_req")
        await a.send({"t": "friend_ok", "user": "alice"})
        await self.until(al, "friend_ok")
        a.close()
        await asyncio.sleep(0.5)
        await al.send({"t": "file_offer", "to": "dev", "name": "save.srm", "size": 2048, "sha256": "0" * 64, "cid": 1})
        line = await self.wait_banner(lambda l: l.startswith("alice|save.srm (2 KB)"))
        self.assertTrue(line.endswith("|FILE OFFER"), line)


class TestMessageSound(Base):
    async def test_chime_on_a_new_message(self):
        a, _ = await self.logged_in_app()
        al = await self.alice()
        await al.send({"t": "friend_req", "user": "dev"})
        await a.until("friend_req")
        await a.send({"t": "friend_ok", "user": "alice"})
        await self.until(al, "friend_ok")
        a.close()
        await asyncio.sleep(0.5)
        await al.send({"t": "send", "to": "dev", "text": "hello"})
        await self.wait_banner(lambda l: l.startswith("alice|hello"))
        self.assertIn("SOUND|message", open(self.blog).read())


class TestTradeSceneSound(Base):
    async def test_trade_scene_sound_is_played_by_the_helper_and_only_known_names(self):
        a, _ = await self.logged_in_app()
        await a.send({"t": "trade_sfx", "name": "../../etc/passwd"})
        await a.send({"t": "trade_sfx", "name": "message"})                     # not a trade sound
        await a.send({"t": "trade_sfx", "name": "trade_box_evo"})
        for _ in range(40):
            if os.path.exists(self.blog) and "SOUND|trade_box_evo" in open(self.blog).read(): break
            await asyncio.sleep(0.1)
        log = open(self.blog).read()
        self.assertIn("SOUND|trade_box_evo", log)
        self.assertNotIn("passwd", log); self.assertNotIn("SOUND|message", log)


class TestSoundPipe(unittest.TestCase):
    """The helper writes scene sounds into the sound server's pipe itself: every byte has to arrive (OnionOS's ffplay quit after 0.8 s)."""
    def play(self, wav, start, secs, reader=True):
        with tempfile.TemporaryDirectory() as t:
            os.mkfifo(t + "/p"); got = []
            def read():
                with open(t + "/p", "rb") as f:
                    while True:
                        b = f.read(4096)
                        if not b: return
                        got.append(b)
            th = threading.Thread(target=read, daemon=True)
            if reader: th.start()
            r = subprocess.run([MSGD, "playtest", wav, str(start), str(secs)], env=dict(os.environ, MIYCHAT_AUDIO_PIPE=t + "/p", MIYCHAT_DIR=t), timeout=20)
            if reader and r.returncode == 0: th.join(5)
            return r.returncode, b"".join(got)

    def test_every_byte_arrives(self):
        W = os.path.join(ROOT, "..", "miychat", "dist-files", "App", "Miychat")
        pcm = lambda n: (lambda w: w.readframes(w.getnframes()))(wave.open(W + "/%s.wav" % n)); bank = pcm("bank"); sec = 192000
        self.assertEqual(self.play(W + "/bank.wav", 0, 7), (0, bank[:7 * sec])); self.assertEqual(self.play(W + "/bank.wav", 8, 7), (0, bank[8 * sec:15 * sec])); self.assertEqual(self.play(W + "/bank.wav", 16, 7), (0, bank[16 * sec:]))
        for n in ("message", "online", "trade_party", "trade_box", "trade_party_evo", "trade_box_evo", "trade_fail"):
            self.assertEqual(self.play(W + "/%s.wav" % n, 0, 14), (0, pcm(n)), n)

    def test_falls_back_when_nobody_reads_or_the_format_differs(self):
        W = os.path.join(ROOT, "..", "miychat", "dist-files", "App", "Miychat")
        self.assertEqual(self.play(W + "/message.wav", 0, 3, reader=False)[0], 3)
        with tempfile.TemporaryDirectory() as t:
            w = bytearray(open(W + "/message.wav", "rb").read()); i = w.index(b"fmt ") + 12; w[i:i + 4] = struct.pack("<I", 44100); open(t + "/x.wav", "wb").write(w)
            self.assertEqual(self.play(t + "/x.wav", 0, 3, reader=False)[0], 3)


class TestOnlineAlerts(Base):
    async def setup_pair(self):
        a, _ = await self.logged_in_app()
        al = await self.alice()
        await al.send({"t": "friend_req", "user": "dev"})
        await a.until("friend_req")
        await a.send({"t": "friend_ok", "user": "alice"})
        await self.until(al, "friend_ok")
        a.close()
        await al.close()
        self.clients.remove(al)
        await asyncio.sleep(1.0)

    async def alice_returns(self):
        c = await WSClient.connect(self.url)
        self.clients.append(c)
        await c.send({"t": "login", "user": "alice", "pass": "secret1"})
        await self.until(c, "auth_ok")
        return c

    async def test_alert_without_a_colon_when_a_friend_comes_online(self):
        with open(self.cfg, "a") as f:
            f.write("online_alerts=1\nalert_gap=0\n")
        await self.setup_pair()
        await self.alice_returns()
        line = await self.wait_banner(lambda l: l.startswith("alice|is online"))
        self.assertTrue(line.endswith("|FRIEND ONLINE"), line)
        self.assertNotIn(":", line)
        self.assertIn("SOUND|online", open(self.blog).read())

    async def test_alert_names_the_game_when_it_follows_right_away(self):
        with open(self.cfg, "a") as f:
            f.write("online_alerts=1\nalert_gap=0\n")
        await self.setup_pair()
        c = await self.alice_returns()
        await c.send({"t": "presence_set", "playing": "Mario Tennis", "system": "GBC"})
        line = await self.wait_banner(lambda l: l.startswith("alice|is playing Mario Tennis"))
        self.assertTrue(line.endswith("|FRIEND ONLINE"), line)

    async def test_a_friend_waking_from_sleep_alerts_again(self):
        with open(self.cfg, "a") as f:
            f.write("online_alerts=1\nalert_gap=0\n")
        await self.setup_pair()
        c = await self.alice_returns()
        await self.wait_banner(lambda l: l.startswith("alice|is online"))
        os.remove(self.blog)
        await c.send({"t": "presence_set", "level": "everything", "playing": "", "system": "", "idle": True})      # the screen went off: listed as online but idle
        await asyncio.sleep(1.5)
        await c.send({"t": "presence_set", "level": "everything", "playing": "", "system": "", "idle": False})     # woke up
        line = await self.wait_banner(lambda l: l.startswith("alice|is online"))
        self.assertTrue(line.endswith("|FRIEND ONLINE"), line)

    async def test_a_quick_drop_and_return_does_not_alert_again(self):
        with open(self.cfg, "a") as f:
            f.write("online_alerts=1\n")
        await self.setup_pair()
        await self.alice_returns()
        await asyncio.sleep(2)
        self.assertFalse(os.path.exists(self.blog) and "is online" in open(self.blog).read())

    async def test_off_by_default(self):
        await self.setup_pair()
        await self.alice_returns()
        await asyncio.sleep(2)
        self.assertFalse(os.path.exists(self.blog) and "is online" in open(self.blog).read())


class TestUnreadIcon(Base):
    async def befriend(self):
        a, _ = await self.logged_in_app()
        al = await self.alice()
        await al.send({"t": "friend_req", "user": "dev"})
        await a.until("friend_req")
        await a.send({"t": "friend_ok", "user": "alice"})
        await self.until(al, "friend_ok")
        a.close()
        await asyncio.sleep(0.5)
        return al

    def icon_lines(self):
        return [l for l in open(self.blog).read().splitlines() if l.startswith("ICON|")] if os.path.exists(self.blog) else []

    async def test_icon_counts_unread_until_the_app_is_opened(self):
        al = await self.befriend()
        await al.send({"t": "send", "to": "dev", "text": "one", "cid": 1})
        await self.wait_banner(lambda l: l == "ICON|1", 6)
        await al.send({"t": "send", "to": "dev", "text": "two", "cid": 2})
        await self.wait_banner(lambda l: l == "ICON|2", 6)
        a = await self.app()                                    # opening Miychat = seen
        await a.until_state("connected")
        a.close()
        await asyncio.sleep(2.5)
        n = len(self.icon_lines())
        await al.send({"t": "send", "to": "dev", "text": "three", "cid": 3})
        for _ in range(60):
            if len(self.icon_lines()) > n:
                break
            await asyncio.sleep(0.1)
        self.assertEqual(self.icon_lines()[n:], ["ICON|1"])

    async def test_icon_can_be_switched_off(self):
        with open(self.cfg, "a") as f:
            f.write("icon=0\n")
        al = await self.befriend()
        await al.send({"t": "send", "to": "dev", "text": "one", "cid": 1})
        await self.wait_banner(lambda l: l.startswith("alice|one"))
        await asyncio.sleep(3)
        self.assertEqual(self.icon_lines(), [])


class TestStaleHelpers(Base):
    """A leftover msgd process with no parent (an old icon helper) is killed when msgd starts; our own and unrelated processes are not."""
    async def test_orphaned_msgd_is_killed_on_start(self):
        import subprocess, signal
        link = os.path.join(self.tmp.name, "msgd"); os.symlink("/bin/sleep", link)
        other = os.path.join(self.tmp.name, "sleeper"); os.symlink("/bin/sleep", other)
        subprocess.run(["sh", "-c", "%s 120 </dev/null >/dev/null 2>&1 & echo $! > %s/pid1; %s 120 </dev/null >/dev/null 2>&1 & echo $! > %s/pid2" % (link, self.tmp.name, other, self.tmp.name)], check=True)
        await asyncio.sleep(0.3)
        old = int(open(self.tmp.name + "/pid1").read()); unrelated = int(open(self.tmp.name + "/pid2").read())
        try:
            with open("/proc/%d/stat" % old) as f: ppid = int(f.read().rsplit(")", 1)[1].split()[1])
            if ppid != 1: self.skipTest("orphans are not re-parented to pid 1 here (subreaper)")
            await self.start_msgd(); await asyncio.sleep(1.0)
            self.assertFalse(os.path.exists("/proc/%d" % old) and open("/proc/%d/stat" % old).read().rsplit(")", 1)[1].split()[0] != "Z", "the orphan is still running")
            self.assertTrue(os.path.exists("/proc/%d" % unrelated), "an unrelated process was killed")
        finally:
            for pid in (old, unrelated):
                try: os.kill(pid, signal.SIGKILL)
                except OSError: pass


class TestApps(Base):
    """An app opened from Apps shows up as playing (system APP); RetroArch wins when both run."""
    async def asyncSetUp(self):
        await super().asyncSetUp()
        self.proc = self.tmp.name + "/proc"
        self.root = self.tmp.name + "/App"
        os.makedirs(self.proc + "/321")
        os.makedirs(self.root + "/Mixtape")
        os.makedirs(self.root + "/Miychat")
        with open(self.root + "/Mixtape/config.json", "w") as f:
            f.write('{"label":"Mixtape Player","icon":"x.png"}')
        os.symlink(self.root + "/Mixtape", self.proc + "/321/cwd")
        os.makedirs(self.proc + "/322")
        os.symlink(self.root + "/Miychat", self.proc + "/322/cwd")
        self.env["MIYCHAT_PROC"] = self.proc
        self.env["MIYCHAT_APPS_ROOT"] = self.root

    async def pair(self):
        a, _ = await self.logged_in_app()
        al = await self.alice()
        await al.send({"t": "friend_req", "user": "dev"})
        await a.until("friend_req")
        await a.send({"t": "friend_ok", "user": "alice"})
        await self.until(al, "friend_ok")
        await asyncio.sleep(1)
        await al.send({"t": "roster"})
        r = await self.until(al, "friends")
        return [f for f in r["friends"] if f["user"] == "dev"][0]

    async def test_open_app_is_shown_with_its_label(self):
        p = await self.pair()
        self.assertEqual((p["playing"], p["system"]), ("Mixtape Player", "APP"))

    async def test_label_after_a_tab_is_read(self):
        with open(self.root + "/Mixtape/config.json", "w") as f: f.write('{\n\t"label":\t"RedOnion Battery Monitor",\n\t"labelshort":\t"Battery"\n}\n')          # as OnionOS writes them
        p = await self.pair()
        self.assertEqual(p["playing"], "RedOnion Battery Monitor")

    async def test_miychat_itself_is_not_an_activity(self):
        os.unlink(self.proc + "/321/cwd")
        p = await self.pair()
        self.assertNotIn("playing", p)


class TestIdle(Base):
    """A friend sees you as idle when the screen is off, or after idle_secs without a button press."""
    async def asyncSetUp(self):
        await super().asyncSetUp()
        self.bl = self.tmp.name + "/bl"
        os.mkdir(self.bl)
        self.setbl(1, 50)
        self.env["MIYCHAT_BACKLIGHT"] = self.bl
        self.fifo = self.tmp.name + "/ev"
        os.mkfifo(self.fifo)
        self.env["MIYCHAT_IDLE_EVDEV"] = self.fifo

    def setbl(self, en, duty):
        open(self.bl + "/enable", "w").write("%d\n" % en)
        open(self.bl + "/duty_cycle", "w").write("%d\n" % duty)

    async def pair(self):
        a, _ = await self.logged_in_app()
        al = await self.alice()
        await al.send({"t": "friend_req", "user": "dev"})
        await a.until("friend_req")
        await a.send({"t": "friend_ok", "user": "alice"})
        await self.until(al, "friend_ok")
        return a, al

    async def dev_status(self, al):
        await al.send({"t": "roster"})
        r = await self.until(al, "friends")
        return [f for f in r["friends"] if f["user"] == "dev"][0]

    async def test_screen_off_means_idle(self):
        self.setbl(0, 0)
        a, al = await self.pair()
        await asyncio.sleep(1)
        p = await self.dev_status(al)
        self.assertEqual((p["online"], p.get("idle")), (True, True))

    async def test_screen_on_and_active_is_not_idle(self):
        a, al = await self.pair()
        await asyncio.sleep(1)
        p = await self.dev_status(al)
        self.assertEqual((p["online"], "idle" in p), (True, False))


class TestActivity(Base):
    """msgd tells friends what game is running (fake RetroArch answers GET_STATUS)."""
    async def asyncSetUp(self):
        await super().asyncSetUp()
        self.reply = b"GET_STATUS PLAYING gbc,Mario Tennis (U) [C][!],crc32=2e7b26cc"
        self.stop = False
        self.udp.settimeout(0.1)
        def ra():
            while not self.stop:
                try:
                    d, addr = self.udp.recvfrom(512)
                except (socket.timeout, OSError):
                    continue
                if d == b"GET_STATUS":
                    self.udp.sendto(self.reply, addr)
        self.th = threading.Thread(target=ra, daemon=True)
        self.th.start()

    async def asyncTearDown(self):
        self.stop = True
        self.th.join(2)
        await super().asyncTearDown()

    async def friends(self):
        a, _ = await self.logged_in_app()
        al = await self.alice()
        await al.send({"t": "friend_req", "user": "dev"})
        await a.until("friend_req")
        await a.send({"t": "friend_ok", "user": "alice"})
        await self.until(al, "friend_ok")
        return a, al

    async def test_game_name_and_system_reach_friends(self):
        a, al = await self.friends()
        await asyncio.sleep(1)
        await al.send({"t": "roster"})
        r = await self.until(al, "friends")
        p = [f for f in r["friends"] if f["user"] == "dev"][0]
        self.assertEqual((p["playing"], p["system"]), ("Mario Tennis", "GBC"))

    async def test_online_only_hides_the_game(self):
        with open(self.cfg, "a") as f:
            f.write("activity=online\n")
        a, al = await self.friends()
        await asyncio.sleep(1.5)
        await al.send({"t": "roster"})
        r = await self.until(al, "friends")
        d = [f for f in r["friends"] if f["user"] == "dev"][0]
        self.assertEqual((d["online"], "playing" in d), (True, False))


class TestReplyFromGame(Base):
    """L+R twice after a pop-up saves the game, closes it and opens the chat (fake RetroArch UDP + fake buttons via a FIFO)."""
    K = {"L": 18, "R": 20, "A": 57, "B": 29, "X": 42, "Y": 56}

    async def asyncSetUp(self):
        await super().asyncSetUp()
        with open(self.cfg, "a") as f:
            f.write("reply=1\nreply_window=%d\n" % getattr(self, "window", 6))
        self.cmdfile = self.tmp.name + "/cmd_to_run.sh"
        with open(self.cfg, "a") as f:
            f.write("app_cmd_file=%s\nquick_flag=%s\n" % (self.cmdfile, self.tmp.name + "/quick_switch"))
        with open(self.cmdfile, "w") as f:
            f.write('LD_PRELOAD=/x/libpadsp.so "/mnt/SDCARD/Emu/FC/launch.sh" "/roms/Blades of Steel.zip"\n')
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
            try:
                os.write(self.ev, struct.pack("@llHHi", 0, 0, 1, self.K[k], v))
            except BrokenPipeError:                      # msgd already closed the buttons after the jump
                pass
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
        await self.wait_banner(lambda l: l.startswith("alice|" + text))
        await self.press("L", "R")

    async def test_double_chord_saves_quits_and_opens_the_chat(self):
        al = await self.setup_friends()
        await al.send({"t": "send", "to": "dev", "text": "want to play?"})
        line = await self.wait_banner(lambda l: l.startswith("alice|want to play?"))
        self.assertEqual(line, "alice|want to play?|L+R twice to reply")
        await self.press("L", "R")
        await self.wait_ra(lambda m: m == "SAVE_STATE")
        await self.wait_ra(lambda m: m == "QUIT")
        self.assertLess(self.ra_log.index("SAVE_STATE"), self.ra_log.index("QUIT"))
        self.assertEqual(open(self.dir + "/open_chat").read(), "alice")
        resume = open(self.dir + "/resume.sh").read()
        self.assertIn('"/roms/Blades of Steel.zip"', resume)                 # the command that started the game, to start it again
        self.assertEqual(open(self.cmdfile).read().strip(), "sh /mnt/SDCARD/App/Miychat/launch.sh")
        self.assertTrue(os.path.exists(self.tmp.name + "/quick_switch"))     # OnionOS quick switch: run cmd_to_run.sh next
        self.assertNotIn("PAUSE_TOGGLE", self.ra_log)

    async def test_no_save_state_means_stay_in_the_game(self):
        os.mkdir(self.tmp.name + "/states")                               # RetroArch writes nothing here (hardcore mode)
        with open(self.tmp.name + "/ra.cfg", "w") as f:
            f.write('savestate_directory = "%s/states"\n' % self.tmp.name)
        with open(self.cfg, "a") as f:
            f.write("ra_cfg=%s/ra.cfg\n" % self.tmp.name)
        al = await self.setup_friends()
        await al.send({"t": "send", "to": "dev", "text": "hardcore"})
        await self.wait_banner(lambda l: l.startswith("alice|hardcore"))
        await self.press("L", "R")
        await self.wait_ra(lambda m: m == "SAVE_STATE")
        await self.wait_ra(lambda m: m.startswith("SHOW_MSG Cannot save"))
        await asyncio.sleep(0.5)
        self.assertNotIn("QUIT", self.ra_log)
        self.assertFalse(os.path.exists(self.dir + "/open_chat"))

    async def test_hardcore_mode_warns_first_then_leaves_without_saving(self):
        with open(self.tmp.name + "/ra.cfg", "w") as f:
            f.write('cheevos_enable = "true"\ncheevos_hardcore_mode_enable = "true"\n')
        with open(self.cfg, "a") as f:
            f.write("ra_cfg=%s/ra.cfg\n" % self.tmp.name)
        al = await self.setup_friends()
        await al.send({"t": "send", "to": "dev", "text": "hc"})
        await self.wait_banner(lambda l: l.startswith("alice|hc"))
        await self.press("L", "R")
        await self.wait_banner(lambda l: l.startswith("Hardcore mode|The game restarts"))
        await asyncio.sleep(0.5)
        self.assertNotIn("QUIT", self.ra_log)
        self.assertFalse(os.path.exists(self.dir + "/open_chat"))
        await self.press("L", "R")
        await self.wait_ra(lambda m: m == "QUIT")
        self.assertNotIn("SAVE_STATE", self.ra_log)
        self.assertEqual(open(self.dir + "/open_chat").read(), "alice")

    async def test_one_press_of_the_chord_is_not_enough(self):
        al = await self.setup_friends()
        await al.send({"t": "send", "to": "dev", "text": "hey"})
        await self.wait_banner(lambda l: l.startswith("alice|hey"))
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
        self.assertNotIn("SAVE_STATE", self.ra_log)

    async def test_chord_after_the_window_does_nothing(self):
        with open(self.cfg, "a") as f:
            f.write("reply_window=3\n")
        al = await self.setup_friends()
        await al.send({"t": "send", "to": "dev", "text": "late"})
        await self.wait_banner(lambda l: l.startswith("alice|late"))
        await asyncio.sleep(4)
        with self.assertRaises(OSError):                 # msgd closed the button device again
            for _ in range(20):
                fd = os.open(self.fifo, os.O_WRONLY | os.O_NONBLOCK)
                os.close(fd)
                await asyncio.sleep(0.05)
        self.assertNotIn("SAVE_STATE", self.ra_log)

    async def test_switched_off_means_no_hint_and_no_listening(self):
        with open(self.cfg, "a") as f:
            f.write("reply=0\n")
        al = await self.setup_friends()
        await al.send({"t": "send", "to": "dev", "text": "plain"})
        m = await self.wait_banner(lambda l: l.startswith("alice|plain"))
        self.assertEqual(m, "alice|plain|")
        with self.assertRaises(OSError):
            os.open(self.fifo, os.O_WRONLY | os.O_NONBLOCK)


if __name__ == "__main__":
    unittest.main()


class TestWhy(Base):
    """A failed sign-in says why in words (and the clock is shown when the certificate dates are the problem)."""
    async def test_cannot_connect_says_so(self):
        import socket
        s = socket.socket(); s.bind(("127.0.0.1", 0)); dead = s.getsockname()[1]; s.close()      # a port nobody listens on
        cfg = self.read_cfg(); cfg["port"] = str(dead)
        with open(self.cfg, "w") as f:
            f.write("".join("%s=%s\n" % kv for kv in cfg.items()))
        await self.start_msgd()
        a = await self.app()
        await a.until_state("not_logged_in")
        await a.send({"t": "signup", "user": "dev", "pass": "secret123"})
        err = await a.until("error")
        self.assertEqual(err["code"], "unreachable")
        self.assertIn("Can't connect", err["msg"])
