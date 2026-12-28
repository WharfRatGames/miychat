"""Pokemon Bank through the real app (headless, scripted buttons) + real msgd + real server, synthetic save files.
Run: see test_app.py (needs build/miychat-native and ../msgd/msgd-native)."""
import asyncio, os, re, sys, time, unittest

HERE = os.path.dirname(os.path.abspath(__file__)); ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE); sys.path.insert(0, os.path.join(ROOT, "..", "msgd", "tests"))
from test_app import LOGIN  # noqa: E402
import test_files_app as TF  # noqa: E402
from test_gen1 import make_save, mon, enc, open_, check_sums, KADABRA, PIKA, EEVEE  # noqa: E402
from test_gen2 import mon as mon2, ABRA, SLOWPOKE, KINGS_ROCK  # noqa: E402
from test_trade_gen2 import crystal_save, CRYSTAL  # noqa: E402

RED = "Pokemon - Red Version (USA, Europe)"
OPEN = LOGIN + """
expect nf 1
key down
key down
key down
key right
key right
key a
expect screen profile
key left
shot bank_profile
key a
expect screen bank
wait 500
"""
PICK = "expect screen bank_games\nwait 600\n"
SAVED = "expect screen bank_notice\nkey down\nkey a\n"
HM = lambda sp, lv, nick: bytes(mon(sp, lv) if sp != KADABRA else mon(sp, lv, (93, 0, 0, 0))).hex() + enc("CRUMBO").hex() + enc(nick).hex()          # noqa: E731


class BankApp(TF.TestFilesApp):
    async def asyncSetUp(self):
        if "older_save" in self._testMethodName: os.environ["MIYCHAT_GUARD_MS"] = "300"; self.addCleanup(os.environ.pop, "MIYCHAT_GUARD_MS")          # msgd looks more often
        await super().asyncSetUp()
        self.write(self.root + "/Roms/GB/%s.zip" % RED, b"rom"); self.red = self.root + "/Saves/CurrentProfile/saves/Gambatte/%s.srm" % RED
        self.write(self.red, bytes(make_save([(mon(PIKA, 30), "CRUMBO", "SPARKY"), (mon(KADABRA, 38, (93, 0, 0, 0)), "CRUMBO", "KADABRA"), (mon(EEVEE, 10), "CRUMBO", "Fluffy")])))
        self.write(self.root + "/Roms/GBC/%s.zip" % CRYSTAL, b"rom"); crystal_save(self.root + "/Saves/CurrentProfile/saves/Gambatte/%s.srm" % CRYSTAL, [mon2(SLOWPOKE, 20, KINGS_ROCK, nick="SLOWPOKE", ot="CRUMBO"), mon2(ABRA, 12, nick="ABRA", ot="CRUMBO")])

    def rows(self): return self.srv.db.execute("SELECT state,game FROM bank WHERE state IN ('held','in','out') ORDER BY created,rowid").fetchall()
    def fill(self, n, **kw):
        sps = [s for s in range(1, 0xBF) if s not in (0x1F, 0x20, 0x32, 0x34, 0x38, 0x3D, 0x3E, 0x3F, 0x43, 0x44, 0x45, 0x4F, 0x50, 0x51, 0x56, 0x57, 0x5E, 0x5F, 0x73, 0x79, 0x7A, 0x7F, 0x86, 0x87, 0x89, 0x8C, 0x92, 0x9C, 0x9F, 0xA0, 0xA1, 0xA2, 0xAC, 0xAE, 0xAF, 0xB5)]
        for k in range(n): self.srv.bank_add("crumbo", "%016x" % (k + 1), {"mon": "%02x0018%02x" % (sps[k % len(sps)], 5 + k % 60) + "00" * 29 + "8c" + "50" * 10 + "80" + "50" * 10, "game": "red", "lang": "en"}, "held")

    async def go(self, script, steps=None, timeout=60):
        rc, out, err = await self.run_app(script, steps or [], timeout=timeout)
        if rc and os.path.exists(self.dir + "/msgd.log"): print(open(self.dir + "/msgd.log").read()[-1500:], file=sys.stderr)
        self.assertEqual(rc, 0, err + out)

    def listen(self):
        """A stand-in for the Miyoo's sound server: collects what the app writes into its pipe, sound by sound."""
        import threading; d = self.root + "/snd"; os.mkdir(d); os.mkfifo(d + "/pipe"); got = []; build = os.path.join(ROOT, "build"); W = os.path.join(ROOT, "dist-files", "App", "Miychat")
        for src in (build, W):
            for f in os.listdir(src):
                if f.startswith("fonts") or f.endswith(".wav"): os.path.lexists(d + "/" + f) or os.symlink(src + "/" + f, d + "/" + f)
        for k, v in (("MIYCHAT_AUDIO_PIPE", d + "/pipe"), ("MIYCHAT_SOUND_LOG", d + "/log"), ("MC_ASSETS", d)): self.env[k] = v
        def run():
            while True:
                with open(d + "/pipe", "rb") as f: got.append(f.read())
        threading.Thread(target=run, daemon=True).start(); return got, d + "/log"

    MOVES = OPEN + "key a\n" + PICK + "key a\nexpect screen bank_notice\nkey a\n" + PICK + "key a\n" + SAVED + "expect screen bank_mons\nwait 600\nkey down\nkey a\nexpect screen bank_confirm\nkey a\nexpect screen bank_move\nwait 7500\nkey a\nexpect screen bank_done\nkey a\nexpect screen bank\nwait 500\nkey a\n" + \
        PICK + "key a\nexpect screen bank_notice\nkey down\nkey a\nexpect screen bank_confirm\nkey a\nexpect screen bank_move\nwait 7500\nkey a\nexpect screen bank_done\n"

    async def test_the_app_plays_both_scene_sounds_itself_to_the_end(self):
        import wave; got, log = self.listen(); w = wave.open(os.path.join(ROOT, "dist-files", "App", "Miychat", "bank.wav")); pcm = w.readframes(w.getnframes()); await self.go(self.MOVES, timeout=80)
        self.assertEqual(open(log).read(), "SOUND|bank@0\nSOUND|bank@8\n"); self.assertEqual([len(g) for g in got[:2]], [7 * 192000] * 2); self.assertEqual(got[:2], [pcm[:7 * 192000], pcm[8 * 192000:15 * 192000]])

    async def test_no_scene_sound_when_message_sound_is_off(self):
        got, log = self.listen(); open(self.dir + "/config", "a").write("sound=0\n"); await self.go(self.MOVES, timeout=80); self.assertFalse(os.path.exists(log)); self.assertEqual(got, [])

    def test_app_and_helper_share_the_same_player(self):
        self.assertEqual(open(ROOT + "/src/snd.h").read(), open(ROOT + "/../msgd/src/snd.h").read())

    async def test_deposit_and_withdraw_with_both_scenes(self):
        shots = lambda p, ts: "".join("wait %d\nshot %s_%d\n" % (b - a, p, b) for a, b in zip([0] + ts, ts))
        await self.go(OPEN + "shot bank_empty\nkey a\n" + PICK + "shot bank_games_in\nkey a\nexpect screen bank_notice\nshot bank_notice_in\nkey a\n" + PICK + "key a\n" + SAVED +
                      "expect screen bank_mons\nwait 600\nkey down\nshot bank_mons\nkey a\nexpect screen bank_confirm\nshot bank_confirm_in\nkey a\nexpect screen bank_move\n" + shots("bank_in", [300, 950, 1450, 3000, 3860, 4500, 5300]) +
                      "wait 3000\nshot bank_x\nexpect screen bank_done\nshot bank_done_in\nkey a\nexpect screen bank\nwait 500\nshot bank_one\nkey a\n" + PICK + "shot bank_games_out\nkey a\nexpect screen bank_notice\nshot bank_notice_out\nkey down\nkey a\n"
                      "expect screen bank_confirm\nkey right\nshot bank_confirm_out\nkey left\nkey a\nexpect screen bank_move\n" + shots("bank_out", [700, 1400, 2700, 3000, 3800, 4850, 5700]) + "wait 2600\nshot bank_y\nexpect screen bank_done\nshot bank_done_out\nkey a\nexpect screen bank\nwait 500\nshot bank_empty_again\nkey b\nexpect screen profile\n", timeout=80)
        b = open_(self.red); check_sums(self, bytearray(b)); self.assertEqual(sorted(b[0x2F2D:0x2F30]), sorted([PIKA, EEVEE, KADABRA])); self.assertEqual(self.rows(), [])

    async def test_app_pictures_in_recent_activity(self):
        """the Miyoo sends the picture of each app in the recent list: found by its label, and by its folder name (recorded by helpers before 2026-12-28)"""
        from PIL import Image
        self.env["MC_ROOT"] = self.root
        for d, cfg in (("BatteryMonitorUI", '{\n\t"label":\t"RedOnion Battery Monitor",\n\t"icon":\t"%s/Icons/battery.png"\n}' % self.root), ("BetterWifi", '{\n\t"label":\t"Better WiFi",\n\t"icon":\t"icon/icon.png"\n}')):
            self.write(self.root + "/App/%s/config.json" % d, cfg.encode())
        os.makedirs(self.root + "/Icons"); os.makedirs(self.root + "/App/BetterWifi/icon")
        Image.new("RGBA", (72, 72), (220, 60, 40, 255)).save(self.root + "/Icons/battery.png"); Image.new("RGBA", (100, 100), (40, 160, 90, 255)).save(self.root + "/App/BetterWifi/icon/icon.png")
        for i, g in enumerate(("BatteryMonitorUI", "Better WiFi")): self.srv.db.execute("INSERT INTO sessions(user,game,system,start,end) VALUES('crumbo',?,'APP',?,?)", (g, int(time.time()) - 900 + i, int(time.time()) - 300 + i))
        await self.go(OPEN.split("expect screen profile")[0] + "expect screen profile\nwait 1500\nkey b\nexpect screen friends\nkey a\nexpect screen profile\nshot act_ask\nwait 1200\nshot act_app_icons\n")
        self.assertEqual([bool(e.get("icon")) for e in self.srv.activity("crumbo")], [True, True])
        im = Image.open(self.out + "/act_app_icons.bmp").convert("RGB"); self.assertEqual((im.getpixel((48, 188)), im.getpixel((48, 244))), ((40, 160, 90), (220, 60, 40)))          # and they are shown at once

    async def test_a_full_bank_boxes_and_list(self):
        self.fill(100); self.srv.db.execute("UPDATE bank SET state='out',op='00000000000000ff',to_game='red' WHERE id='0000000000000003'")
        await self.go(OPEN + "shot bank_boxes\nkey r\nkey down\nshot bank_sea\nkey x\nexpect screen bank_msg\nshot bank_full\nkey a\nexpect screen bank\nkey l\nkey right\nkey right\nkey a\nexpect screen bank_lock\nshot bank_lock\nkey a\nexpect screen bank\nkey y\nshot bank_list\nkey up\nkey up\nkey up\nwait 600\nshot bank_list_end\n")

    async def test_settle_after_a_week(self):
        self.fill(2); self.srv.db.execute("UPDATE bank SET state='out',op='00000000000000ff',to_game='red',moved=? WHERE id='0000000000000001'", (int(time.time()) - 8 * 86400,))
        await self.go(OPEN + "key a\nexpect screen bank_settle\nshot bank_settle\nkey a\nexpect screen bank\nwait 600\nshot bank_settled\nkey a\nexpect screen bank_games\n"); self.assertEqual([r[0] for r in self.rows()], ["held", "held"])

    async def test_connection_lost_in_the_scene(self):
        """the save is written, then the connection goes before the bank could confirm: the scene can be left, and the move finishes later"""
        real = self.srv.h_bank_done
        async def cut():
            for _ in range(200):
                if getattr(self, "cutnow", 0): break
                await asyncio.sleep(0.05)
        def swallow(conn, msg):
            self.cutnow = 1; self.port = self.srv.port
            for c in list(self.srv.conns.get("crumbo", [])): c.close()
        self.srv.h_bank_done = swallow
        async def hold():                                                   # no new connection until the player has left the scene
            await cut(); self.srv.srv.close()
        async def back():
            self.srv.h_bank_done = real; self.srv.srv = await asyncio.start_server(self.srv.handle, "127.0.0.1", self.port, limit=8192)
        await self.go(OPEN + "key a\n" + PICK + "key a\n" + SAVED + "expect screen bank_mons\nwait 600\nkey down\nkey a\nexpect screen bank_confirm\nkey a\nexpect screen bank_move\nsync cut\nexpect conn offline\nwait 300\nshot bank_offline\n"
                      "key b\nexpect screen bank\nshot bank_offline_list\nsync back\nexpect screen bank\nexpect conn connected\nwait 1500\nshot bank_back_online\n", [("cut", hold), ("back", back)], timeout=60)
        self.assertEqual([r[0] for r in self.rows()], ["held"]); self.assertEqual(open_(self.red)[0x2F2C], 2)

    async def test_what_does_not_fit_says_why(self):
        self.srv.bank_add("crumbo", "%016x" % 1, {"mon": mon2(SLOWPOKE, 20, KINGS_ROCK, nick="SLOWPOKE", ot="CRUMBO"), "game": "crystal", "lang": "en"}, "held")
        await self.go(OPEN + "key a\n" + PICK + "shot bank_games_nofit\nkey a\nexpect screen bank_msg\nshot bank_nofit\nkey a\nexpect screen bank_games\nkey down\nkey a\nexpect screen bank_notice\n")

    DEPOSIT0 = "key a\n" + PICK + "key a\n" + SAVED + "expect screen bank_mons\nwait 600\nkey down\nkey a\nexpect screen bank_confirm\nkey a\nexpect screen bank_move\nwait 2500\nkey a\nexpect screen bank_done\nkey a\nexpect screen bank\nwait 500\n"

    def lost(self):
        """a Graveler from a trade that is in no save"""
        self.srv.db.execute("INSERT INTO mon_log(ref,kind,a,b,a_mon,b_mon,a_game,b_game,a_from,b_from,a_to,b_to,lang,state,created,updated) VALUES('00000000000000aa','trade','crumbo','bob',?,?,'red','blue','red','blue','red','blue','en','done',1766880000,1766880000)", (HM(PIKA, 5, "X"), HM(0x27, 33, "ROCKY")))

    async def test_a_missing_one_comes_back_into_the_bank(self):
        before = open_(self.red); self.lost()
        await self.go(LOGIN + "expect nf 1\nwait 2000\nexpect screen trade_note\nshot safe_lost\nkey a\nwait 1200\nshot safe_back\nkey a\nexpect screen friends\n"); self.assertEqual([r[0] for r in self.rows()], ["held"]); self.assertEqual(open_(self.red), before)

    async def test_a_released_one_stays_away(self):
        self.lost(); await self.go(LOGIN + "expect nf 1\nwait 2000\nexpect screen trade_note\nkey b\nexpect screen friends\n"); self.assertEqual(self.rows(), [])
        await self.go("wait 2000\nexpect screen trade_note\nkey down\nkey a\nwait 600\nexpect screen friends\n"); self.assertEqual((self.rows(), self.srv.db.execute("SELECT state FROM mon_mark").fetchall()), ([], [("gone",)]))

    async def test_a_cut_off_move(self):
        self.srv.bank_add("crumbo", "%016x" % 1, {"mon": HM(PIKA, 30, "SPARKY"), "game": "red", "lang": "en"}, "held"); self.srv.db.execute("UPDATE bank SET state='out',op='00000000000000ff',to_game='red'"); self.srv.ms_cut("crumbo", "00000000000000ff")
        await self.go(LOGIN + "expect nf 1\nwait 1200\nexpect screen trade_note\nshot safe_cut\nkey a\nexpect screen friends\n"); self.assertEqual([r[0] for r in self.rows()], ["held"])

    async def test_one_given_back_by_the_owner(self):
        self.lost(); e = self.srv.db.execute("SELECT id FROM mon_log").fetchone()[0]; self.srv.ml_cmd("mon_give", "%d:a" % e)
        await self.go(LOGIN + "expect nf 1\nwait 1500\nexpect screen trade_note\nshot safe_given\nkey a\nwait 500\nexpect screen friends\n"); self.assertEqual([r[0] for r in self.rows()], ["held"])

    async def test_restore_does_the_moves_again(self):
        self.write(self.root + "/Saves/Trade backups/%s - 20261216-054000.srm" % RED, open_(self.red))
        await self.go(OPEN + self.DEPOSIT0 + "key x\n" + PICK + "key x\nexpect screen trade_backups\nwait 600\nkey up\nkey a\nexpect screen trade_restore\nwait 900\nshot safe_restore\nkey down\nkey a\nwait 1200\nexpect screen trade_restore_done\nshot safe_restored\nkey a\nexpect screen trade_backups\n")
        self.assertEqual((open_(self.red)[0x2F2C], [r[0] for r in self.rows()]), (2, ["held"]))

    async def test_restoring_an_old_backup_warns(self):
        self.write(self.root + "/Saves/Trade backups/%s - 20261216-054000.srm" % RED, open_(self.red))                       # an older backup, last in the list
        await self.go(OPEN + "key a\n" + PICK + "key a\n" + SAVED + "expect screen bank_mons\nwait 600\nkey down\nkey a\nexpect screen bank_confirm\nkey a\nexpect screen bank_move\nwait 2500\nkey a\nexpect screen bank_done\nkey a\nexpect screen bank\nwait 400\nkey x\n" + PICK +
                      "key x\nexpect screen trade_backups\nwait 600\nkey up\nkey a\nexpect screen trade_restore\nshot bank_restore\nkey a\nexpect screen trade_backups\n")

    DEPOSIT = "key a\n" + PICK + "key a\n" + SAVED + "expect screen bank_mons\nwait 600\nkey down\nkey a\nexpect screen bank_confirm\nkey a\nexpect screen bank_move\nwait 2500\nkey a\nexpect screen bank_done\nkey a\nexpect screen bank\nwait 500\n"

    async def older(self):
        """the game was started from an older save state and played on"""
        for _ in range(400):                                                # steps run at once: wait until the deposit is done and the app is back on the bank screen
            if [r[0] for r in self.rows()] == ["held"]: break
            await asyncio.sleep(0.05)
        await asyncio.sleep(2.5); self.good = open_(self.red)
        self.old = bytes(make_save([(mon(PIKA, 31), "CRUMBO", "SPARKY"), (mon(KADABRA, 38, (93, 0, 0, 0)), "CRUMBO", "KADABRA"), (mon(EEVEE, 10), "CRUMBO", "Fluffy")])); self.write(self.red, self.old)
        await asyncio.sleep(1)

    async def test_older_save_put_back(self):
        """B = later; the next bank move with that game asks again"""
        await self.go(OPEN + self.DEPOSIT + "sync old\nwait 1500\nexpect screen trade_old\nshot old_bank\nkey a\nexpect screen trade_msg\nshot old_bank_put\nkey a\nexpect screen bank\n", [("old", self.older)])
        self.assertEqual((open_(self.red), [r[0] for r in self.rows()]), (self.good, ["held"]))

    async def test_older_save_kept(self):
        await self.go(OPEN + self.DEPOSIT + "sync old\nwait 1500\nexpect screen trade_old\nkey down\nshot old_bank_keep\nkey a\nwait 600\nexpect screen trade_msg\nshot old_bank_kept\nkey a\nexpect screen bank\nwait 500\nshot old_bank_empty\n", [("old", self.older)])
        self.assertEqual((open_(self.red), self.rows()), (self.old, []))

    async def test_older_save_decided_later(self):
        await self.go(OPEN + self.DEPOSIT + "sync old\nwait 1500\nexpect screen trade_old\nkey b\nexpect screen bank\nwait 1500\nexpect screen bank\nkey a\n" + PICK + "key a\n" + SAVED +
                      "expect screen bank_confirm\nkey a\nwait 900\nexpect screen trade_old\nkey a\nexpect screen trade_msg\n", [("old", self.older)])
        self.assertEqual((open_(self.red), len(self.rows())), (self.good, 1))

    async def test_a_server_without_a_bank(self):
        self.srv.h_bank_list = None
        await self.go(OPEN + "shot bank_noserver\nkey b\nexpect screen profile\n")


for _n in dir(TF.TestFilesApp):
    if _n.startswith("test_") and _n not in BankApp.__dict__: setattr(BankApp, _n, None)

if __name__ == "__main__":
    unittest.main()
