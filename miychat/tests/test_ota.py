"""OTA updater tests: the real app (headless, scripted) + real curl against a local HTTP server serving signed releases.
Run: cd miychat && make build/miychat-native build/fonts.dat && python3 -m unittest tests.test_ota -v   (or discover -s tests)"""
import hashlib, http.server, json, os, subprocess, sys, tempfile, threading, unittest, functools
from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey
from cryptography.hazmat.primitives import serialization

HERE = os.path.dirname(os.path.abspath(__file__)); ROOT = os.path.dirname(HERE)
APP = os.path.join(ROOT, "build", "miychat-native")
OLD = "20260101.0000"; NEW = "20270101.0000"


def pub_hex(k):
    return k.public_key().public_bytes(serialization.Encoding.Raw, serialization.PublicFormat.Raw).hex()


class Quiet(http.server.SimpleHTTPRequestHandler):
    def log_message(self, *a): pass


class OtaCase(unittest.TestCase):
    def setUp(self):
        if not os.path.exists(APP): self.skipTest("build first")
        self.tmp = tempfile.TemporaryDirectory(); t = self.tmp.name
        self.sd = t + "/sd"; self.web = t + "/web"; self.out = t + "/out"
        for d in (self.sd + "/App/Miychat", self.sd + "/.miychat", self.sd + "/.tmp_update/startup", self.web + "/files", self.out): os.makedirs(d)
        self.key = Ed25519PrivateKey.generate()
        self.write(self.sd + "/App/Miychat/version.txt", OLD)
        self.write(self.sd + "/App/Miychat/miychat", "old-binary")
        self.write(self.sd + "/App/Miychat/launch.sh", "same-launcher")
        self.write(self.sd + "/.miychat/msgd", "old-msgd")
        self.srv = http.server.ThreadingHTTPServer(("127.0.0.1", 0), functools.partial(Quiet, directory=self.web))
        threading.Thread(target=self.srv.serve_forever, daemon=True).start()
        self.env = dict(os.environ, SDL_VIDEODRIVER="dummy", MC_ASSETS=os.path.join(ROOT, "build"), MC_ROOT=self.sd,
                        MC_OTA_URL="http://127.0.0.1:%d" % self.srv.server_port, MC_OTA_PUBKEY=pub_hex(self.key),
                        MIYCHAT_DIR=self.sd + "/.miychat", MIYCHAT_SOCK=t + "/none.sock")

    def tearDown(self):
        k = os.environ.get("KEEP_SHOTS")
        if k:
            import shutil; os.makedirs(k, exist_ok=True)
            for f in os.listdir(self.out): shutil.copy(os.path.join(self.out, f), os.path.join(k, self._testMethodName[5:25] + "_" + f))
        self.srv.shutdown(); self.srv.server_close(); self.tmp.cleanup()

    @staticmethod
    def write(p, data):
        os.makedirs(os.path.dirname(p), exist_ok=True)
        with open(p, "wb") as f: f.write(data if isinstance(data, bytes) else data.encode())

    def release(self, version=NEW, files=None, sign=True, key=None, tamper=None, notes="Test release"):
        files = files or {"App/Miychat/miychat": "new-binary", "App/Miychat/launch.sh": "same-launcher",
                          ".miychat/msgd": "new-msgd", "App/Miychat/version.txt": version}
        ent = []
        for p, data in files.items():
            b = data.encode()
            ent.append({"p": p, "size": len(b), "sha512": hashlib.sha512(b).hexdigest()})
            if ".." not in p and not p.startswith("/"):       # (never let the fixture itself write outside web/)
                self.write(self.web + "/files/" + p, tamper.get(p, b) if tamper and p in tamper else b)
        man = json.dumps({"version": version, "notes": notes, "files": ent}).encode()
        self.write(self.web + "/manifest.json", man)
        sig = (key or self.key).sign(man).hex() if sign else "00" * 64
        self.write(self.web + "/manifest.sig", sig + "\n")

    def run_app(self, script, **env):
        p = os.path.join(self.tmp.name, "s.txt"); self.write(p, script)
        r = subprocess.run([APP, "--script", p, "--out", self.out], env=dict(self.env, **env), capture_output=True, text=True, timeout=90)
        return r

    def read(self, rel):
        with open(os.path.join(self.sd, rel)) as f: return f.read()


class TestOta(OtaCase):
    def test_check_install_replaces_only_changed_files_and_updates_version(self):
        self.release()
        r = self.run_app("ota check\nota wait available\nshot avail\nota install\nshot dl\nota wait ready\nshot ready\n")
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertEqual(self.read("App/Miychat/miychat"), "new-binary")
        self.assertEqual(self.read(".miychat/msgd"), "new-msgd")
        self.assertEqual(self.read("App/Miychat/version.txt"), NEW)
        self.assertFalse(os.path.exists(self.sd + "/.miychat/update"), "staging dir cleaned up")
        self.assertTrue(os.path.exists(self.sd + "/.miychat/restart_msgd"), "msgd was replaced: flag for launch.sh")
        self.assertFalse([f for f in os.listdir(self.sd + "/App/Miychat") if f.endswith(".new")])

    def test_an_install_cut_short_is_rolled_back_at_the_next_start(self):
        self.release()
        r = self.run_app("ota check\nota wait available\nota install\nota wait ready\n", MC_OTA_DIE_AFTER="1")      # power cut after the first file
        self.assertEqual(r.returncode, 7, r.stderr)
        self.assertTrue(os.path.exists(self.sd + "/.miychat/ota-undo/journal"))
        changed = [f for f in ("App/Miychat/miychat", ".miychat/msgd") if self.read(f).startswith("new")]
        self.assertEqual(len(changed), 1, "exactly one file was replaced before the cut")
        r = self.run_app("wait 300\n")                                      # the next start undoes it
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertEqual((self.read("App/Miychat/miychat"), self.read(".miychat/msgd"), self.read("App/Miychat/version.txt")), ("old-binary", "old-msgd", OLD))
        self.assertFalse(os.path.exists(self.sd + "/.miychat/ota-undo"))
        self.assertFalse([f for f in os.listdir(self.sd + "/App/Miychat") if f.endswith(".new")])
        self.release()
        r = self.run_app("ota check\nota wait available\nota install\nota wait ready\n")          # and the update still installs afterwards
        self.assertEqual((r.returncode, self.read("App/Miychat/version.txt")), (0, NEW))
        self.assertFalse(os.path.exists(self.sd + "/.miychat/ota-undo"))

    def test_up_to_date_when_version_is_not_newer(self):
        self.release(version=OLD, files={"App/Miychat/version.txt": OLD})
        r = self.run_app("ota check\nota wait uptodate\nshot uptodate\n")
        self.assertEqual(r.returncode, 0, r.stderr)

    def test_never_downgrades(self):
        self.release(version="20250101.0000", files={"App/Miychat/miychat": "ancient", "App/Miychat/version.txt": "20250101.0000"})
        r = self.run_app("ota check\nota wait uptodate\n")
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertEqual(self.read("App/Miychat/miychat"), "old-binary")

    def test_bad_signature_is_refused(self):
        self.release(sign=False)
        r = self.run_app("ota check\nota wait error\nshot err\n")
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertEqual(self.read("App/Miychat/miychat"), "old-binary")

    def test_signed_by_someone_else_is_refused(self):
        self.release(key=Ed25519PrivateKey.generate())
        r = self.run_app("ota check\nota wait error\n")
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertEqual(self.read("App/Miychat/miychat"), "old-binary")

    def test_tampered_file_installs_nothing(self):
        self.release(tamper={".miychat/msgd": b"evil-msgd"})
        r = self.run_app("ota check\nota wait available\nota install\nota wait error\n")
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertEqual(self.read(".miychat/msgd"), "old-msgd")
        self.assertEqual(self.read("App/Miychat/miychat"), "old-binary", "all-or-nothing")
        self.assertEqual(self.read("App/Miychat/version.txt"), OLD)

    def test_unsafe_paths_in_a_signed_manifest_are_refused(self):
        for bad in ("../../etc/passwd", "/etc/passwd", "App/Miychat/../../x", "App/Other/x", ".miychat/config"):
            self.release(files={bad: "x", "App/Miychat/version.txt": NEW})
            r = self.run_app("ota check\nota wait error\n")
            self.assertEqual(r.returncode, 0, bad + r.stderr)
        self.assertFalse(os.path.exists(os.path.join(self.tmp.name, "etc")))

    def test_unreachable_server_is_an_error_not_a_crash(self):
        self.srv.shutdown(); self.srv.server_close()
        r = self.run_app("ota check\nota wait error\n")
        self.assertEqual(r.returncode, 0, r.stderr)

    def test_update_screen_flow(self):
        self.release()
        r = self.run_app("demo\nkey down\nkey down\nkey down\nkey down\nkey down\nkey right\nkey a\nkey down\nkey down\nkey down\nkey down\nkey down\nkey down\nkey down\nkey down\nkey down\nkey down\nkey down\nkey down\nkey down\nkey a\nexpect screen update\nota wait available\nshot u1\n"
                         "key a\nota wait ready\nshot u2\nkey b\nexpect screen settings\nshot settings_ready\n")
        self.assertEqual(r.returncode, 0, r.stderr + r.stdout)
        self.assertEqual(self.read("App/Miychat/version.txt"), NEW)

    def test_launch_prompt_shows_over_the_first_screen_and_not_now_continues(self):
        self.release()
        r = self.run_app("expect screen nohelper\nota quiet\nota wait available\nexpect screen update\nshot launch\nkey b\nexpect screen nohelper\nota quiet\nota wait available\nexpect screen nohelper\n")
        self.assertEqual(r.returncode, 0, r.stderr + r.stdout)
        self.assertEqual(self.read("App/Miychat/version.txt"), OLD)

    def test_long_release_notes_are_shown_in_full_and_scroll(self):
        notes = "\n".join("- Change number %d: something that was fixed or added in this release of Miychat" % i for i in range(1, 13))
        self.release(notes=notes)
        r = self.run_app("expect screen nohelper\nota quiet\nota wait available\nexpect screen update\nshot notes1\n" + "key down\n" * 30 + "shot notes2\nkey up\nshot notes3\n")
        self.assertEqual(r.returncode, 0, r.stderr + r.stdout)
        import hashlib as h
        d = lambda n: h.md5(open(os.path.join(self.out, n + ".bmp"), "rb").read()).hexdigest()
        self.assertNotEqual(d("notes1"), d("notes2")); self.assertNotEqual(d("notes2"), d("notes3"))

    def test_update_screen_error_and_up_to_date(self):
        go = "demo\nkey down\nkey down\nkey down\nkey down\nkey down\nkey right\nkey a\nkey down\nkey down\nkey down\nkey down\nkey down\nkey down\nkey down\nkey down\nkey down\nkey down\nkey down\nkey down\nkey down\nkey a\nexpect screen update\n"
        self.release(sign=False)
        r = self.run_app(go + "ota wait error\nshot e1\n")
        self.assertEqual(r.returncode, 0, r.stderr + r.stdout)
        self.release(version=OLD, files={"App/Miychat/version.txt": OLD})
        r = self.run_app(go + "ota wait uptodate\nshot e2\n")
        self.assertEqual(r.returncode, 0, r.stderr + r.stdout)


class TestEmailVerifyScreens(unittest.TestCase):
    """Settings -> Recovery email: the code screen opens when the server says a code was sent, shows wrong-code errors, and closes when the email is verified."""
    def test_flow(self):
        downs = "key down\n" * 12
        script = ("demo\n" + "key down\n" * 5 + "key right\nkey a\nexpect screen settings\n" + downs +
                  'event {"t":"email_code_sent","email":"a@example.com","minutes":15}\nexpect screen verify\nshot v1\n'
                  'key a\nkey a\nshot vk\nevent {"t":"error","code":"bad_code","msg":"That code didn\'t work (4 tries left)"}\nshot v2\n'
                  'event {"t":"email_set","has_email":true,"email":"a@example.com","pending_email":""}\nexpect screen settings\nshot s1\n'
                  'event {"t":"email_set","has_email":true,"email":"a@example.com","pending_email":"b@example.com"}\nshot s2\n')
        with tempfile.TemporaryDirectory() as t:
            env = dict(os.environ, SDL_VIDEODRIVER="dummy", MC_ASSETS=os.path.dirname(APP), MIYCHAT_ROOT=t)
            open(t + "/s.txt", "w").write(script)
            r = subprocess.run([APP, "--script", t + "/s.txt", "--out", t], env=env, capture_output=True, text=True, timeout=60)
            self.assertEqual(r.returncode, 0, r.stderr)
            h = lambda n: hashlib.md5(open("%s/%s.bmp" % (t, n), "rb").read()).hexdigest()
            self.assertEqual(len({h("v1"), h("vk"), h("v2"), h("s1"), h("s2")}), 5)       # pad presses fill the boxes; a wrong-code error clears them


if __name__ == "__main__":
    unittest.main()


class TestBattery(unittest.TestCase):
    """Friends title bar shows the battery % (device file) left of the online text; nothing when there is no battery."""
    def shot(self, bat, wl=None):
        import hashlib
        with tempfile.TemporaryDirectory() as t:
            env = dict(os.environ, SDL_VIDEODRIVER="dummy", MC_ASSETS=os.path.join(os.path.dirname(APP)), MIYCHAT_ROOT=t,
                       MIYCHAT_BATTERY_DIR=os.path.join(t, "none"), MIYCHAT_WIRELESS=os.path.join(t, "nowl"), MIYCHAT_SOCK=os.path.join(t, "no.sock"))
            if wl is not None: open(t + "/wl", "w").write("Inter-| sta\n face | tus\n wlan0: 0000   88.  %s.  -256.  0 0 0 0 0 0\n" % wl); env["MIYCHAT_WIRELESS"] = t + "/wl"
            if bat:
                os.mkdir(t + "/b"); open(t + "/b/percBat", "w").write("%d\n" % bat[0]); open(t + "/b/status", "w").write(bat[1] + "\n"); env["MIYCHAT_BATTERY_DIR"] = t + "/b"
            open(t + "/s.txt", "w").write("demo\nshot f\n")
            r = subprocess.run([APP, "--script", t + "/s.txt", "--out", t], env=env, capture_output=True, text=True, timeout=60)
            self.assertEqual(r.returncode, 0, r.stderr)
            return hashlib.md5(open(t + "/f.bmp", "rb").read()).hexdigest()
    def test_battery_icon_drawn_only_when_reported(self):
        none = self.shot(None); a = self.shot((87, "Discharging")); b = self.shot((15, "Discharging")); c = self.shot((87, "Charging"))
        self.assertEqual(len({none, a, b, c}), 4)

    def test_charger_opens_the_pop_up_for_four_seconds_and_again_when_full(self):
        """plugged in: "Charging" for 4 s, a button closes it; 100%: "Battery full" for 4 s, once; the small icon keeps filling"""
        import shutil, time
        from PIL import Image
        with tempfile.TemporaryDirectory() as t:
            os.mkdir(t + "/b"); put = lambda n, v: (open(t + "/b/." + n, "w").write(v), os.replace(t + "/b/." + n, t + "/b/" + n)); put("percBat", "64"); put("status", "Discharging")
            env = dict(os.environ, SDL_VIDEODRIVER="dummy", MC_ASSETS=os.path.dirname(APP), MIYCHAT_ROOT=t, MIYCHAT_BATTERY_DIR=t + "/b", MIYCHAT_WIRELESS=t + "/wl", MIYCHAT_SOCK=t + "/no.sock", MIYCHAT_SOUND_LOG=t + "/snd", MIYCHAT_DIR=t); open(t + "/wl", "w").write(" wlan0: 0000   88.  -50.  -256.  0 0 0 0 0 0\n")
            open(t + "/s.txt", "w").write("demo\nwait 1200\nshot off\nsync plug\nwait 1500\nshot pop\nwait 360\nshot pop2\nkey down\nshot closed\nsync again\nwait 1500\nsync plug2\nwait 1300\nshot open2\nwait 4100\n" + "".join("shot run%d\nwait 480\n" % i for i in range(3)) + "sync full\nwait 5300\nshot full\nwait 4100\nshot gone\nwait 1500\nshot still\n")
            pr = subprocess.Popen([APP, "--script", t + "/s.txt", "--out", t], env=env, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
            def after(shot, name, *vals):
                for _ in range(400):
                    if os.path.exists(t + "/%s.bmp" % shot): break
                    time.sleep(.05)
                for v in vals: put(*v)
                open(t + "/" + name, "w").close()
            after("off", "plug", ("status", "Charging")); after("closed", "again", ("status", "Discharging")); time.sleep(1.4); after("closed", "plug2", ("status", "Charging")); after("run2", "full", ("percBat", "100"), ("status", "Full"))
            out, err = pr.communicate(timeout=60); self.assertEqual(pr.returncode, 0, out + err)
            self.assertEqual(open(t + "/snd").read(), "SOUND|bank@15\nSOUND|bank@15\nSOUND|bank@16\n")          # the charger's chirp twice, the "full" tune once
            lcd = {n: Image.open(t + "/%s.bmp" % n).convert("RGB").getpixel((172 + 3, 332 - 20)) == (0xa9, 0xbf, 0x52) for n in ("off", "pop", "pop2", "closed", "open2", "run0", "full", "gone", "still")}
            self.assertEqual(lcd, dict(off=False, pop=True, pop2=True, closed=False, open2=True, run0=False, full=True, gone=False, still=False))
            md = lambda n: Image.open(t + "/%s.bmp" % n).crop((0, 0, 640, 36)).tobytes()
            self.assertGreater(len({md("run%d" % i) for i in range(3)}), 1); self.assertEqual(md("gone"), md("still"))
            if os.environ.get("KEEP_SHOTS"): [shutil.copy(t + "/%s.bmp" % n, os.environ["KEEP_SHOTS"] + "/chg_%s.bmp" % n) for n in lcd]

    def test_charging_sounds_have_their_own_switch(self):
        """Settings > Charging sounds: off = the pop-up stays silent; Message sound off does not matter to it"""
        import time
        for cfg, toggle, want in (("sound=0\n", False, "SOUND|bank@15\n"), ("sound=1\n", True, None)):
            with tempfile.TemporaryDirectory() as t:
                os.mkdir(t + "/b"); open(t + "/b/percBat", "w").write("64"); open(t + "/b/status", "w").write("Discharging"); open(t + "/config", "w").write(cfg)
                env = dict(os.environ, SDL_VIDEODRIVER="dummy", MC_ASSETS=os.path.dirname(APP), MIYCHAT_ROOT=t, MIYCHAT_BATTERY_DIR=t + "/b", MIYCHAT_WIRELESS=t + "/wl", MIYCHAT_SOCK=t + "/no.sock", MIYCHAT_SOUND_LOG=t + "/snd", MIYCHAT_DIR=t)
                open(t + "/s.txt", "w").write("demo\n" + "key down\n" * 5 + "key right\nkey a\nexpect screen settings\n" + "key down\n" * 7 + ("key a\n" if toggle else "") + "wait 1200\nshot chs_%d\nsync plug\nwait 1500\nshot pop\n" % toggle)
                pr = subprocess.Popen([APP, "--script", t + "/s.txt", "--out", t], env=env, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
                for _ in range(200):
                    if os.path.exists(t + "/chs_%d.bmp" % toggle): break
                    time.sleep(.05)
                open(t + "/b/status", "w").write("Charging"); open(t + "/plug", "w").close(); out, err = pr.communicate(timeout=30); self.assertEqual(pr.returncode, 0, out + err)
                from PIL import Image; self.assertEqual(Image.open(t + "/pop.bmp").convert("RGB").getpixel((175, 312)), (0xa9, 0xbf, 0x52))
                self.assertEqual(open(t + "/snd").read() if os.path.exists(t + "/snd") else None, want); self.assertEqual("charge_sound=0" in open(t + "/config").read(), toggle)
                if os.environ.get("KEEP_SHOTS"): import shutil; shutil.copy(t + "/chs_%d.bmp" % toggle, os.environ["KEEP_SHOTS"])

    def test_the_battery_moves_on_every_screen(self):
        from PIL import Image
        with tempfile.TemporaryDirectory() as t:
            os.mkdir(t + "/b"); open(t + "/b/percBat", "w").write("40"); open(t + "/b/status", "w").write("Charging")
            env = dict(os.environ, SDL_VIDEODRIVER="dummy", MC_ASSETS=os.path.dirname(APP), MIYCHAT_ROOT=t, MIYCHAT_BATTERY_DIR=t + "/b", MIYCHAT_WIRELESS=t + "/nowl", MIYCHAT_SOCK=t + "/no.sock"); shots = lambda n: "".join("shot %s%d\nwait 490\n" % (n, i) for i in range(3))
            open(t + "/s.txt", "w").write("demo\nkey a\nexpect screen chat\n" + shots("chat") + "key b\n" + "key down\n" * 5 + "key right\nkey a\nexpect screen settings\n" + shots("set"))
            r = subprocess.run([APP, "--script", t + "/s.txt", "--out", t], env=env, capture_output=True, text=True, timeout=60); self.assertEqual(r.returncode, 0, r.stderr)
            for n in ("chat", "set"): self.assertGreater(len({Image.open(t + "/%s%d.bmp" % (n, i)).crop((0, 0, 640, 36)).tobytes() for i in range(3)}), 1, n)

    def test_wifi_bars_follow_signal_and_hide_without_interface(self):
        none = self.shot(None); shots = [self.shot(None, w) for w in ("-50", "-60", "-70", "-80", "-95")]
        self.assertEqual(len(set(shots + [none])), 6)          # 4,3,2,1 bars, no signal, and no wireless at all all look different
