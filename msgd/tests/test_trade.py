"""Pokemon save-swap trade end to end: two msgd + the real server, synthetic Gen 1 saves.
Run: cd msgd && ./build-native.sh && python3 -m unittest tests.test_trade -v"""
import asyncio, glob, os, sys, unittest

HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, HERE)
from test_xfer import XBase  # noqa: E402
from test_gen1 import make_save, mon, enc, cs, check_sums, open_, KADABRA, PIKA, EEVEE, MACHOKE  # noqa: E402

RED, BLUE = "Pokemon - Red Version (USA, Europe)", "Pokemon - Blue Version (USA, Europe)"
GRAVELER = 0x27


def run_stats(path):
    import json, subprocess
    r = subprocess.run([os.path.join(os.path.dirname(HERE), "msgd-native"), "g1", "stats", path], capture_output=True, text=True)
    return r.returncode, json.loads(r.stdout)


class TradeBase(XBase):
    async def asyncSetUp(self):
        import shutil, tempfile
        self.fakeproc = tempfile.mkdtemp(); self.addCleanup(shutil.rmtree, self.fakeproc, True)             # alice's msgd looks for RetroArch here instead of in the real /proc
        self.dev_a = ("", dict(getattr(type(self), "env_a", {}), MIYCHAT_PROC=self.fakeproc, MIYCHAT_GUARD_MS="300"))
        await super().asyncSetUp()
        self.save_a = self.put(self.a, RED, make_save([(mon(PIKA, 30), "ALICE", "SPARKY"), (mon(KADABRA, 38, (93, 0, 0, 0)), "ALICE", "KADABRA"), (mon(EEVEE, 10), "ALICE", "Fluffy")], curbox=0))
        self.save_b = self.put(self.b, BLUE, make_save([(mon(PIKA, 31), "BOB", "PIKA"), (mon(GRAVELER, 33), "BOB", "Rocky")], curbox=2))

    def put(self, d, game, data):
        d.write("Roms/GB/%s.zip" % game, b"rom"); return d.write("Saves/CurrentProfile/saves/Gambatte/%s.srm" % game, bytes(data))

    async def start_trade(self, dest="box"):
        """alice offers her Kadabra (party slot 1), bob answers with his Graveler (party slot 1), alice confirms; returns the trade id"""
        await self.a.app.send({"t": "trade_offer", "to": "bob", "v": "red", "w": "p", "b": 0, "i": 1})
        offer = await self.b.app.until("trade_offer", 15); tid = offer["tid"]
        await self.b.app.send({"t": "trade_pick", "tid": tid, "v": "blue", "w": "p", "b": 0, "i": 1, "dest": dest})
        await self.a.app.until("trade_counter", 15)
        await self.a.app.send({"t": "trade_confirm", "tid": tid, "dest": dest}); await self.b.app.send({"t": "trade_confirm", "tid": tid})
        return tid

    def put_state(self, d, game):
        for ext in (".state.auto", ".state.auto.png"): d.write("Saves/CurrentProfile/states/Gambatte/%s%s" % (game, ext), b"old state")
        return d.root + "/Saves/CurrentProfile/states/Gambatte/%s.state.auto" % game

    def srm_list(self, d): return sorted(glob.glob(d.root + "/Saves/Trade backups/*.srm"))


class TestTrade(TradeBase):
    async def test_games_and_mons_listing(self):
        await self.a.app.send({"t": "trade_games"}); g = await self.a.app.until("trade_games", 10)
        self.assertEqual([(x["v"], x["save"], x["lang"]) for x in g["games"]], [("red", True, "en")])
        await self.a.app.send({"t": "trade_mons", "v": "red"}); m = await self.a.app.until("trade_mons", 10)
        self.assertEqual([(x["name"], x["lv"], x["w"]) for x in m["mons"]], [("PIKACHU", 30, "p"), ("KADABRA", 38, "p"), ("EEVEE", 10, "p")])

    async def test_full_trade_swaps_both_saves_with_backups_and_evolution(self):
        before_a, before_b = open_(self.save_a), open_(self.save_b)
        tid = await self.start_trade()
        self.assertEqual(len(self.srm_list(self.a)), 1); self.assertEqual(len(self.srm_list(self.b)), 1)     # backed up when the offers were made
        for d in (self.a, self.b): await d.app.until("trade_prepare", 15)
        for d in (self.a, self.b): self.assertEqual((await d.app.until("trade_status", 15))["state"], "ready")
        for d in (self.a, self.b): await d.app.until("trade_go", 15)
        for d in (self.a, self.b): await d.app.until("trade_complete", 15)
        a, b = bytearray(open_(self.save_a)), bytearray(open_(self.save_b)); check_sums(self, a); check_sums(self, b)
        self.assertEqual(a[0x2F2C], 2); self.assertEqual(a[0x2F2D:0x2F30], bytes([PIKA, EEVEE, 0xFF]))                       # Kadabra left alice's party
        self.assertEqual((a[0x30C0], a[0x30C1]), (1, 0x31))                                                              # Graveler arrived, evolved into Golem, in her box
        self.assertEqual(a[0x30C0 + 682:0x30C0 + 693], enc("BOB")); self.assertEqual(a[0x30C0 + 902:0x30C0 + 913], enc("Rocky"))   # kept trainer and its own nickname
        self.assertEqual(b[0x2F2C], 1); self.assertEqual((b[0x30C0], b[0x30C1]), (1, 0x95))                                 # Alakazam in bob's box (default name follows)
        self.assertEqual(b[0x30C0 + 902:0x30C0 + 913], enc("ALAKAZAM"))
        self.assertTrue(len(self.srm_list(self.a)) >= 2 and len(self.srm_list(self.b)) >= 2)
        self.assertIn(before_a, [open_(p) for p in self.srm_list(self.a)]); self.assertIn(before_b, [open_(p) for p in self.srm_list(self.b)])   # the originals are in the backups
        self.assertIn(bytes(a), [bytes(open_(p)) for p in self.srm_list(self.a)]); self.assertIn(bytes(b), [bytes(open_(p)) for p in self.srm_list(self.b)])   # and so are the traded saves (to restore if something reverts them)

    async def test_a_done_report_lost_to_a_dropped_connection_is_sent_again_after_login(self):
        real, seen = self.srv.h_trade_done, []
        def swallow(conn, msg):                                       # alice's "done" never arrives: her connection drops right then (the server restarting in the write window)
            if conn.user == "alice" and not seen:
                seen.append(1)
                for c in list(self.srv.conns.get("alice", [])): c.close()
                return
            return real(conn, msg)
        self.srv.h_trade_done = swallow
        tid = await self.start_trade()
        for d in (self.a, self.b): await d.app.until("trade_complete", 40)
        self.assertEqual(seen, [1]); self.assertEqual(self.srv.tr_get(tid)["state"], "done")

    async def test_both_players_must_confirm_before_anything_is_prepared(self):
        before_a, before_b = open_(self.save_a), open_(self.save_b)
        await self.a.app.send({"t": "trade_offer", "to": "bob", "v": "red", "w": "p", "b": 0, "i": 1})
        tid = (await self.b.app.until("trade_offer", 15))["tid"]
        await self.b.app.send({"t": "trade_pick", "tid": tid, "v": "blue", "w": "p", "b": 0, "i": 1}); await self.a.app.until("trade_counter", 15)
        r = await self.b.app.until("trade_review", 15); self.assertEqual((r["with"], r["mine"][:2], r["theirs"][:2]), ("alice", "27", "26"))      # bob's own confirm screen: Graveler for Kadabra
        await self.a.app.send({"t": "trade_confirm", "tid": tid})
        self.assertEqual((await self.a.app.until("trade_await", 15))["who"], "bob"); self.assertEqual((await self.b.app.until("trade_confirmed", 15))["by"], "alice")
        await asyncio.sleep(1.5)
        self.assertEqual((open_(self.save_a), open_(self.save_b)), (before_a, before_b)); self.assertEqual(len(self.srm_list(self.b)), 1)      # nothing prepared, nothing written (only the offer backups)
        await self.b.app.send({"t": "trade_confirm", "tid": tid})
        for d in (self.a, self.b): await d.app.until("trade_prepare", 15)
        for d in (self.a, self.b): await d.app.until("trade_complete", 20)
        self.assertNotEqual(open_(self.save_a), before_a)

    async def test_game_running_blocks_the_prepare_and_a_retry_finishes_the_trade(self):
        fake = self.fakeproc + "/100"
        await self.a.app.send({"t": "trade_offer", "to": "bob", "v": "red", "w": "p", "b": 0, "i": 1})
        tid = (await self.b.app.until("trade_offer", 15))["tid"]
        await self.b.app.send({"t": "trade_pick", "tid": tid, "v": "blue", "w": "p", "b": 0, "i": 1}); await self.a.app.until("trade_counter", 15)
        before_a = open_(self.save_a)
        os.makedirs(fake); open(fake + "/comm", "w").write("retroarch\n")                                   # alice's game is running (her msgd looks at this fake /proc)
        await self.a.app.send({"t": "trade_confirm", "tid": tid}); await self.b.app.send({"t": "trade_confirm", "tid": tid})
        st = await self.a.app.until("trade_status", 15); self.assertEqual((st["state"], st["reason"]), ("blocked", "game_running"))
        self.assertEqual((await self.b.app.until("trade_blocked", 15))["reason"], "game_running")
        self.assertEqual(open_(self.save_a), before_a)                                                         # nothing written while the game runs
        os.remove(fake + "/comm"); os.rmdir(fake)
        await self.a.app.send({"t": "trade_retry", "tid": tid})                                                # the player closed the game and pressed Retry
        for d in (self.a, self.b): await d.app.until("trade_complete", 15)
        self.assertNotEqual(open_(self.save_a), before_a)

    async def test_a_pokemon_that_changed_before_the_prepare_blocks_it(self):
        before_b = None
        await self.a.app.send({"t": "trade_offer", "to": "bob", "v": "red", "w": "p", "b": 0, "i": 1})
        tid = (await self.b.app.until("trade_offer", 15))["tid"]
        await self.b.app.send({"t": "trade_pick", "tid": tid, "v": "blue", "w": "p", "b": 0, "i": 1}); await self.a.app.until("trade_counter", 15)
        raw = bytearray(open_(self.save_b)); raw[0x2F34 + 44 + 33] = 40; raw[0x3523] = cs(raw, 0x2598, 0x3523)       # bob played on: his Graveler is level 40 now
        with open(self.save_b, "wb") as f: f.write(bytes(raw))
        before_b = open_(self.save_b); before_a = open_(self.save_a)
        await self.a.app.send({"t": "trade_confirm", "tid": tid}); await self.b.app.send({"t": "trade_confirm", "tid": tid})
        st = await self.b.app.until("trade_status", 15); self.assertEqual((st["state"], st["reason"]), ("blocked", "changed"))
        await self.a.app.until("trade_blocked", 15)
        self.assertEqual((open_(self.save_a), open_(self.save_b)), (before_a, before_b))

    async def test_the_automatic_save_state_is_set_aside_so_the_trade_is_not_reverted(self):
        sa, sb = self.put_state(self.a, RED), self.put_state(self.b, BLUE)
        await self.a.app.send({"t": "trade_offer", "to": "bob", "v": "red", "w": "p", "b": 0, "i": 1}); tid = (await self.b.app.until("trade_offer", 15))["tid"]
        await self.b.app.send({"t": "trade_pick", "tid": tid, "v": "blue", "w": "p", "b": 0, "i": 1}); await self.a.app.until("trade_counter", 15)
        await self.a.app.send({"t": "trade_confirm", "tid": tid}); await self.b.app.send({"t": "trade_confirm", "tid": tid})
        for d in (self.a, self.b):
            w = None
            while not w:
                m = await d.app.until("trade_status", 20)
                if m["state"] == "written": w = m
            self.assertEqual(w["auto_state"], 1)
            await d.app.until("trade_complete", 20)
        for st in (sa, sb):
            self.assertFalse(os.path.exists(st)); self.assertFalse(os.path.exists(st + ".png"))
            self.assertEqual(open(st + ".before-trade", "rb").read(), b"old state"); self.assertTrue(os.path.exists(st + ".before-trade.png"))

    async def test_a_failed_write_on_one_side_is_undone_on_the_other(self):
        before_a = open_(self.save_a); sa = self.put_state(self.a, RED)
        await self.a.app.send({"t": "trade_offer", "to": "bob", "v": "red", "w": "p", "b": 0, "i": 1})
        tid = (await self.b.app.until("trade_offer", 15))["tid"]
        await self.b.app.send({"t": "trade_pick", "tid": tid, "v": "blue", "w": "p", "b": 0, "i": 1}); await self.a.app.until("trade_counter", 15)
        bdir = os.path.dirname(self.save_b); os.chmod(bdir, 0o555)                                          # bob's save cannot be replaced
        try: await self._confirm_and_wait(tid, before_a)
        finally: os.chmod(bdir, 0o755)

    async def _confirm_and_wait(self, tid, before_a):
        await self.a.app.send({"t": "trade_confirm", "tid": tid}); await self.b.app.send({"t": "trade_confirm", "tid": tid})
        st = await self.b.app.until("trade_status", 15); self.assertEqual(st["state"], "ready")
        go = await self.b.app.until("trade_status", 15); self.assertEqual(go["state"], "go")                 # the scene starts, then the failure ends it
        fail = await self.b.app.until("trade_status", 15); self.assertEqual((fail["state"], fail["reason"]), ("failed", "write_failed"))
        und = None
        while True:
            m = await self.a.app.recv(15)
            if m["t"] == "trade_status" and m["state"] in ("undone", "undo_failed"): und = m; break
        self.assertEqual(und["state"], "undone"); self.assertEqual(open_(self.save_a), before_a)               # alice's save is back as it was
        st = self.a.root + "/Saves/CurrentProfile/states/Gambatte/%s.state.auto" % RED
        await self.a.app.send({"t": "trade_backups", "v": "red"}); r = await self.a.app.until("trade_backups", 10); self.assertGreaterEqual(len(r["items"]), 2); self.assertEqual({x["bank"] for x in r["items"]}, {""})          # an undone trade gives no restore warning
        self.assertEqual(open(st, "rb").read(), b"old state"); self.assertFalse(os.path.exists(st + ".before-trade"))          # and so is her automatic save state

    async def test_boxes_full_is_reported_and_nothing_changes(self):
        full = [(mon(PIKA), "T", "P%d" % i) for i in range(20)]
        self.put(self.a, RED, make_save([(mon(PIKA, 30), "ALICE", "SPARKY"), (mon(KADABRA, 38, (93, 0, 0, 0)), "ALICE", "KADABRA"), (mon(EEVEE, 10), "ALICE", "Fluffy")], curbox=0, boxes={n: full for n in range(12)}))
        orig = open_(self.save_a); tid = await self.start_trade()
        # alice's Kadabra leaves her party, but her boxes cannot take bob's Pokemon: prepare says boxes_full
        for d in (self.a, self.b): await d.app.until("trade_prepare", 15)
        st = await self.a.app.until("trade_status", 15); self.assertEqual((st["state"], st["reason"]), ("blocked", "boxes_full"))
        self.assertEqual(open_(self.save_a), orig)

    async def test_no_save_no_offer(self):
        os.remove(self.save_a)
        await self.a.app.send({"t": "trade_offer", "to": "bob", "v": "red", "w": "p", "b": 0, "i": 1})
        self.assertEqual((await self.a.app.until("trade_error", 10))["reason"], "no_save")

    async def test_cancel_before_go_changes_nothing(self):
        before_a = open_(self.save_a); tid = await self.start_trade()
        await self.b.app.send({"t": "trade_cancel", "tid": tid}); await self.a.app.until("trade_cancelled", 15)
        self.assertEqual(open_(self.save_a), before_a)


class TestRunningGame(TradeBase):
    env_a = {"MIYCHAT_FORCE_RA": "1"}                                                                          # alice's msgd believes RetroArch is running

    async def test_offer_is_refused_while_a_game_is_running_and_the_save_is_not_touched(self):
        before = open_(self.save_a)
        await self.a.app.send({"t": "trade_offer", "to": "bob", "v": "red", "w": "p", "b": 0, "i": 1})
        self.assertEqual((await self.a.app.until("trade_error", 10))["reason"], "game_running")
        self.assertEqual(open_(self.save_a), before); self.assertEqual(self.srm_list(self.a), [])


class TestParty(TradeBase):
    """the received Pokemon can go straight into the party (stats worked out) or into a PC box; a full party falls back to a box"""
    async def run_trade(self, dest):
        await self.start_trade(dest)
        for d in (self.a, self.b): await d.app.until("trade_prepare", 15)
        st = [await d.app.until("trade_status", 15) for d in (self.a, self.b)]
        for d in (self.a, self.b): await d.app.until("trade_complete", 20)
        return st

    async def test_the_party_option_puts_it_in_the_party_with_stats_and_full_hp(self):
        st = await self.run_trade("party"); self.assertEqual([(s["state"], s["dest"], s["full"]) for s in st], [("ready", "party", 0)] * 2)
        a = bytearray(open_(self.save_a)); check_sums(self, a)
        self.assertEqual(a[0x2F2C], 3); self.assertEqual(a[0x2F2D:0x2F31], bytes([PIKA, EEVEE, 0x31, 0xFF]))
        self.assertEqual(a[0x2F2C + 1 + 2], 0x31)                                                          # slot 3: Golem (Graveler evolved)
        p = a[0x2F2C + 8 + 2 * 44: 0x2F2C + 8 + 3 * 44]; self.assertEqual((p[33], p[0]), (33, 0x31))
        self.assertEqual(a[0x30C0], 0)                                                                    # nothing went to the box
        mx = (p[34] << 8) | p[35]; self.assertEqual((p[1] << 8) | p[2], mx); self.assertGreater(mx, 50)  # full HP
        rc, j = run_stats(self.save_a); self.assertTrue(all(m["ok"] for m in j if m["species"] == "GOLEM"), j)   # the stats are what the formula gives
        self.assertEqual(a[0x303C + 2 * 11:0x303C + 3 * 11], enc("BOB"))                                   # trainer kept

    async def test_the_box_option_still_puts_it_in_a_box(self):
        st = await self.run_trade("box"); self.assertEqual([(s["dest"], s["full"]) for s in st], [("box", 0)] * 2)
        a = bytearray(open_(self.save_a)); self.assertEqual(a[0x2F2C], 2); self.assertEqual((a[0x30C0], a[0x30C1]), (1, 0x31))

    async def test_a_full_party_falls_back_to_a_box_and_says_so(self):
        party = [(mon(PIKA, 30), "A", "P%d" % i) for i in range(6)]
        self.save_a = self.put(self.a, RED, make_save(party, curbox=0, boxes={0: [(mon(KADABRA, 38, (93, 0, 0, 0)), "ALICE", "KADABRA")]}))      # alice's Kadabra waits in a box
        await self.a.app.send({"t": "trade_offer", "to": "bob", "v": "red", "w": "b", "b": 0, "i": 0}); tid = (await self.b.app.until("trade_offer", 15))["tid"]
        await self.b.app.send({"t": "trade_pick", "tid": tid, "v": "blue", "w": "p", "b": 0, "i": 1, "dest": "party"}); await self.a.app.until("trade_counter", 15)
        await self.a.app.send({"t": "trade_confirm", "tid": tid, "dest": "party"}); await self.b.app.send({"t": "trade_confirm", "tid": tid}); st = await self.a.app.until("trade_status", 15)
        for d in (self.a, self.b): await d.app.until("trade_complete", 20)
        a = bytearray(open_(self.save_a)); self.assertEqual((st["dest"], st["full"]), ("box", 1)); self.assertEqual(a[0x2F2C], 6); self.assertEqual((a[0x30C0], a[0x30C1]), (1, 0x31))

    async def test_no_choice_means_the_party(self):
        await self.a.app.send({"t": "trade_offer", "to": "bob", "v": "red", "w": "p", "b": 0, "i": 1}); tid = (await self.b.app.until("trade_offer", 15))["tid"]
        await self.b.app.send({"t": "trade_pick", "tid": tid, "v": "blue", "w": "p", "b": 0, "i": 1}); await self.a.app.until("trade_counter", 15)
        await self.a.app.send({"t": "trade_confirm", "tid": tid}); await self.b.app.send({"t": "trade_confirm", "tid": tid}); st = await self.a.app.until("trade_status", 15)
        self.assertEqual(st["dest"], "party")


class TestRestore(TradeBase):
    async def trade_done(self):
        await self.start_trade()
        for d in (self.a, self.b): await d.app.until("trade_complete", 20)

    async def test_backups_are_listed_newest_first_and_a_restore_puts_the_old_save_back(self):
        before = open_(self.save_a); await self.trade_done(); after = open_(self.save_a); self.assertNotEqual(before, after)
        await self.a.app.send({"t": "trade_backups", "v": "red"}); r = await self.a.app.until("trade_backups", 10)
        self.assertGreaterEqual(len(r["items"]), 2); first_old = [x for x in r["items"] if open_(self.a.root + "/Saves/Trade backups/" + x["f"]) == before][0]
        self.assertRegex(first_old["bank"], r"^KADABRA was traded for [A-Z]+$"); self.assertEqual([x["bank"] for x in r["items"] if open_(self.a.root + "/Saves/Trade backups/" + x["f"]) == after], [""])          # the restore warning
        self.assertEqual((first_old["party"], first_old["boxes"], first_old["ok"]), (3, 0, True)); self.assertRegex(first_old["when"], r"^\d{4}-\d\d-\d\d \d\d:\d\d$")
        self.assertEqual(r["items"], sorted(r["items"], key=lambda x: x["f"], reverse=True))
        st = self.put_state(self.a, RED)                                                                    # an automatic state appeared since: a restore must not be reverted by it
        await self.a.app.send({"t": "trade_restore", "v": "red", "f": first_old["f"]}); got = await self.a.app.until("trade_restored", 10); self.assertEqual(got["f"], first_old["f"])
        self.assertEqual(got["auto_state"], 1); self.assertFalse(os.path.exists(st)); self.assertTrue(os.path.exists(st + ".before-trade"))
        with open(st, "wb") as f: f.write(b"newer state")                                                   # a second one: the first is kept under its date, not overwritten
        await self.a.app.send({"t": "trade_restore", "v": "red", "f": got["f"]}); await self.a.app.until("trade_restored", 10)
        import glob
        self.assertEqual(open(st + ".before-trade", "rb").read(), b"newer state"); kept = [k for k in glob.glob(glob.escape(st) + ".before-trade-*") if not k.endswith(".png")]
        self.assertEqual([open(k, "rb").read() for k in kept], [b"old state"]); self.assertTrue(os.path.exists(kept[0] + ".png"))
        acts = sorted(x["act"] for x in got["items"]); self.assertEqual((got["checked"], acts), (True, ["put", "take"]))          # the trade is done again in the restored save
        party = lambda b: sorted(list(b[0x2F2D:0x2F2D + b[0x2F2C]]) + list(b[0x30C1:0x30C1 + b[0x30C0]])); self.assertEqual(party(open_(self.save_a)), party(after)); self.assertNotIn(KADABRA, party(after))
        self.assertIn(after, [open_(p) for p in self.srm_list(self.a)])                                    # and the save we replaced was backed up first

    async def test_restore_refuses_odd_names_a_running_game_and_a_half_done_trade(self):
        before = open_(self.save_a)
        for f in ("../../x.srm", "Other game - 20261216-000000.srm", RED + " - 20261216-000000.txt", RED + " - 20261216-000000.srm"):          # last: well formed but missing
            await self.a.app.send({"t": "trade_restore", "v": "red", "f": f}); self.assertEqual((await self.a.app.until("trade_error", 10))["reason"], "bad_backup")
        await self.a.app.send({"t": "trade_backups", "v": "blue"}); self.assertEqual((await self.a.app.until("trade_error", 10))["reason"], "no_save")
        self.assertEqual(open_(self.save_a), before)
        await self.trade_done(); await self.a.app.send({"t": "trade_backups", "v": "red"}); f = (await self.a.app.until("trade_backups", 10))["items"][-1]["f"]
        os.mkdir(self.fakeproc + "/123"); open(self.fakeproc + "/123/comm", "w").write("retroarch\n")
        cur = open_(self.save_a); await self.a.app.send({"t": "trade_restore", "v": "red", "f": f}); self.assertEqual((await self.a.app.until("trade_error", 10))["reason"], "game_running")
        self.assertEqual(open_(self.save_a), cur)

    async def test_backups_below_the_limit_are_all_kept(self):
        for _ in range(12):
            await self.a.app.send({"t": "trade_offer", "to": "bob", "v": "red", "w": "p", "b": 0, "i": 1}); tid = (await self.a.app.until("trade_offered", 10))["tid"]
            await self.a.app.send({"t": "trade_cancel", "tid": tid})                                      # (the server allows 5 open offers)
        self.assertEqual(len(self.srm_list(self.a)), 12)                                                   # (the limit of 20 is checked in test_gen1)


class TestGuard(TradeBase):
    """The revert guard: a game that puts the old save back after a trade gets the traded save back (only when the file is byte-identical to the pre-trade one)."""
    async def trade_done(self):
        await self.start_trade()
        for d in (self.a, self.b): await d.app.until("trade_complete", 20)

    async def wait_for(self, cond, secs=6):
        for _ in range(int(secs * 10)):
            if cond(): return True
            await asyncio.sleep(0.1)
        return cond()

    async def test_a_reverted_save_is_put_back_and_the_state_set_aside_again(self):
        before = open_(self.save_a); await self.trade_done(); after = open_(self.save_a); self.assertNotEqual(before, after)
        open(self.save_a, "wb").write(before)                                                               # what RetroArch did on 110: the old save written back
        st = self.put_state(self.a, RED)                                                                    # ... after loading its old automatic state
        self.assertTrue(await self.wait_for(lambda: open_(self.save_a) == after))
        self.assertEqual((await self.a.app.until("trade_reverted", 10))["auto_state"], 1); self.assertFalse(os.path.exists(st)); self.assertTrue(os.path.exists(st + ".before-trade"))

    async def test_a_save_that_was_played_is_left_alone(self):
        before = open_(self.save_a); await self.trade_done()
        played = bytearray(before); played[0x2000] ^= 0xFF; played[0x3523] = (sum(played[0x2598:0x3523]) & 0xFF) ^ 0xFF              # differs from both and has a valid-looking checksum
        open(self.save_a, "wb").write(bytes(played)); await asyncio.sleep(1.5); self.assertEqual(open_(self.save_a), bytes(played))

    async def test_nothing_is_written_while_the_game_is_running_and_it_is_after_it_closes(self):
        before = open_(self.save_a); await self.trade_done(); after = open_(self.save_a)
        os.makedirs(self.fakeproc + "/4242"); open(self.fakeproc + "/4242/comm", "w").write("retroarch\n")
        open(self.save_a, "wb").write(before); await asyncio.sleep(1.5); self.assertEqual(open_(self.save_a), before)       # the game is open: hands off
        os.remove(self.fakeproc + "/4242/comm"); os.rmdir(self.fakeproc + "/4242")
        self.assertTrue(await self.wait_for(lambda: open_(self.save_a) == after))

    async def test_a_state_that_cannot_be_set_aside_stops_the_trade_and_the_restore(self):
        """else the game would start from it and undo the change"""
        before = open_(self.save_a); st = self.a.root + "/Saves/CurrentProfile/states/Gambatte/%s.state.auto" % RED; self.a.write(st[len(self.a.root) + 1:], b"old state"); d = os.path.dirname(st)
        os.chmod(d, 0o555)
        try:
            with self.assertRaises((asyncio.TimeoutError, AssertionError)): await asyncio.wait_for(self.trade_done(), 6)
            self.assertEqual((open_(self.save_a), open_(st)), (before, b"old state"))
        finally: os.chmod(d, 0o755)

    async def test_a_restore_stops_too(self):
        before = open_(self.save_a); await self.trade_done(); after = open_(self.save_a); self.srv.h_trade_where = lambda conn, msg: None
        await self.a.app.send({"t": "trade_backups", "v": "red"}); r = await self.a.app.until("trade_backups", 10); f = [x["f"] for x in r["items"] if open_(self.a.root + "/Saves/Trade backups/" + x["f"]) == before][0]
        st = self.a.root + "/Saves/CurrentProfile/states/Gambatte/%s.state.auto" % RED; self.a.write(st[len(self.a.root) + 1:], b"old state"); os.chmod(os.path.dirname(st), 0o555)
        try: await self.a.app.send({"t": "trade_restore", "v": "red", "f": f}); self.assertEqual((await self.a.app.until("trade_error", 12))["reason"], "write_failed"); self.assertEqual(open_(self.save_a), after)
        finally: os.chmod(os.path.dirname(st), 0o755)
        await self.a.app.send({"t": "trade_restore", "v": "red", "f": f}); await self.a.app.until("trade_restored", 12); self.assertEqual(open_(self.save_a), before); self.assertFalse(os.path.exists(st))

    async def test_a_restore_the_server_was_not_asked_about_switches_the_guard_off(self):
        before = open_(self.save_a); await self.trade_done(); self.srv.h_trade_where = lambda conn, msg: None          # no answer: the backup goes back as it is
        await self.a.app.send({"t": "trade_backups", "v": "red"}); r = await self.a.app.until("trade_backups", 10)
        old = [x for x in r["items"] if open_(self.a.root + "/Saves/Trade backups/" + x["f"]) == before][0]
        await self.a.app.send({"t": "trade_restore", "v": "red", "f": old["f"]}); await self.a.app.until("trade_restored", 10)
        await asyncio.sleep(1.5); self.assertEqual(open_(self.save_a), before)                              # a deliberate roll-back stays


if __name__ == "__main__":
    unittest.main()
