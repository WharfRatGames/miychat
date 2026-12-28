"""Trades to and from the bank, end to end: two real msgd + the real server. Whatever happens, both Pokemon end up in exactly one place.
Run: cd msgd && ./build-native.sh && python3 -m unittest tests.test_bank_trade"""
import asyncio, glob, os, sys, unittest

HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, HERE)
import test_trade as TT  # noqa: E402
from test_ipc import FakeApp, MSGD  # noqa: E402
from test_gen1 import make_save, mon, open_, check_sums, enc, KADABRA, PIKA, EEVEE, GRAVELER  # noqa: E402
from test_trade_gen2 import crystal_save, g2list, CRYSTAL  # noqa: E402
from test_gen2 import mon as mon2, ABRA  # noqa: E402

ALAKAZAM, GOLEM = 0x95, 0x31
hexmon = lambda sp, lv, ot, nick: bytes(mon(sp, lv) if sp != KADABRA else mon(sp, lv, (93, 0, 0, 0))).hex() + enc(ot).hex() + enc(nick).hex()


class Base(TT.TradeBase):
    async def asyncSetUp(self):
        await super().asyncSetUp()
        self.srv.bank_add("alice", "a" * 16, {"mon": hexmon(KADABRA, 38, "ALICE", "KADABRA"), "game": "red", "lang": "en"}, "held")
        self.srv.bank_add("bob", "b" * 16, {"mon": hexmon(GRAVELER, 33, "BOB", "Rocky"), "game": "blue", "lang": "en"}, "held")

    def bank(self, u): return sorted(int(m[:2], 16) for m, in self.srv.db.execute("SELECT mon FROM bank WHERE user=? AND state='held'", (u,)))
    def locked(self): return self.srv.db.execute("SELECT COUNT(*) FROM bank WHERE state IN ('in','out')").fetchone()[0]
    def save(self, p): b = bytearray(open_(p)); check_sums(self, b); return sorted(list(b[0x2F2D:0x2F2D + b[0x2F2C]]) + list(b[0x30C1:0x30C1 + b[0x30C0]]))
    async def wait(self, cond, what, secs=20):
        for _ in range(int(secs * 20)):
            if cond(): return
            await asyncio.sleep(0.05)
        self.fail("timed out: " + what)

    async def offer(self, src_a, src_b):
        give = lambda bank, v, id_: {"bank": id_} if bank else {"v": v, "w": "p", "b": 0, "i": 1}
        await self.a.app.send(dict(give(src_a, "red", "a" * 16), t="trade_offer", to="bob")); tid = (await self.b.app.until("trade_offer", 15))["tid"]
        await self.b.app.send(dict(give(src_b, "blue", "b" * 16), t="trade_pick", tid=tid)); await self.a.app.until("trade_counter", 15); await self.b.app.until("trade_review", 15); return tid

    async def yes(self, d, tid, put="", dest="box"): await d.app.send({"t": "trade_confirm", "tid": tid, "put": put, "dest": dest})
    async def trade(self, src_a, pa, src_b, pb, dest="box"):
        tid = await self.offer(src_a, src_b); await self.yes(self.a, tid, pa, dest); await self.yes(self.b, tid, pb, dest)
        for d in (self.a, self.b): await d.app.until("trade_complete", 20)
        self.assertEqual(self.locked(), 0); return tid

    def everything(self): return sorted(self.save(self.save_a) + self.save(self.save_b) + self.bank("alice") + self.bank("bob"))


class TestMixes(Base):
    async def test_bank_to_bank(self):
        a, b = open_(self.save_a), open_(self.save_b); await self.trade(True, "bank", True, "bank")
        self.assertEqual((open_(self.save_a), open_(self.save_b), self.bank("alice"), self.bank("bob")), (a, b, [GOLEM], [ALAKAZAM])); self.assertEqual(self.srm_list(self.a), [])          # no save is even looked at

    async def test_bank_to_games(self):
        await self.trade(True, "red", True, "blue"); self.assertEqual((self.bank("alice"), self.bank("bob")), ([], [])); self.assertEqual(self.save(self.save_a), sorted([PIKA, KADABRA, EEVEE, GOLEM])); self.assertEqual(self.save(self.save_b), sorted([PIKA, GRAVELER, ALAKAZAM]))

    async def test_games_to_banks(self):
        await self.trade(False, "bank", False, "bank"); self.assertEqual((self.bank("alice"), self.bank("bob")), (sorted([KADABRA, GOLEM]), sorted([GRAVELER, ALAKAZAM]))); self.assertEqual((self.save(self.save_a), self.save(self.save_b)), (sorted([PIKA, EEVEE]), [PIKA]))

    async def test_bank_and_game_against_plain_game(self):
        await self.trade(True, "red", False, "", "party"); self.assertEqual(self.save(self.save_a), sorted([PIKA, KADABRA, EEVEE, GOLEM])); self.assertEqual(open_(self.save_a)[0x2F2C], 4); self.assertEqual((self.bank("alice"), self.save(self.save_b)), ([], sorted([PIKA, ALAKAZAM])))

    async def test_bank_side_against_plain_game(self):
        self.put_state(self.b, TT.BLUE); await self.trade(True, "", False, ""); self.assertEqual((self.bank("alice"), self.save(self.save_b)), ([GOLEM], sorted([PIKA, ALAKAZAM]))); self.assertEqual(glob.glob(self.b.root + "/Saves/CurrentProfile/states/Gambatte/*.state.auto"), [])

    async def test_into_another_game_than_it_came_from(self):
        self.a.write("Roms/GBC/%s.zip" % CRYSTAL, b"rom"); p = crystal_save(self.a.root + "/Saves/CurrentProfile/saves/Gambatte/%s.srm" % CRYSTAL, [mon2(ABRA, 12, nick="ABRA", ot="ALICE")]); red = open_(self.save_a)
        await self.trade(True, "crystal", True, "bank"); self.assertIn("GOLEM", [e["name"].upper() for e in g2list(p)]); self.assertEqual((open_(self.save_a), self.bank("alice"), self.bank("bob")), (red, [], [ALAKAZAM]))

    async def test_backups_and_checks_name_it(self):
        await self.trade(False, "bank", True, "blue"); await self.a.app.send({"t": "trade_backups", "v": "red"}); r = await self.a.app.until("trade_backups", 10); self.assertIn("KADABRA was traded away", [x["bank"] for x in r["items"]])
        for d in (self.a, self.b): self.assertIn("RESULT", "".join(open(f).read() for f in glob.glob(d.root + "/Saves/Trade backups/Checks/*.txt")))

    async def test_an_older_state_is_noticed_for_bank_sides_too(self):
        """gave from Red, received into the bank; then Red goes back: Kadabra is there again, and nothing else is claimed to be missing"""
        old = open_(self.save_a); await self.trade(False, "bank", False, ""); good = open_(self.save_a); await asyncio.sleep(0.8); b = bytearray(make_save([(mon(PIKA, 31), "ALICE", "SPARKY"), (mon(KADABRA, 38, (93, 0, 0, 0)), "ALICE", "KADABRA"), (mon(EEVEE, 10), "ALICE", "Fluffy")])); self.assertNotEqual(bytes(b), old)
        open(self.save_a, "wb").write(b); q = await self.a.app.until("trade_old", 10); self.assertEqual((q["gone"], q["got"], q["keep"]), ("KADABRA", "", False))
        await self.a.app.send({"t": "trade_old_put", "id": q["id"]}); await self.a.app.until("trade_old_done", 10); self.assertEqual(open_(self.save_a), good)


class TestTrouble(Base):
    async def test_refusals(self):
        await self.a.app.send({"t": "trade_offer", "to": "bob", "bank": "zz"}); self.assertEqual((await self.a.app.until("trade_error", 5))["reason"], "not_there")
        await self.a.app.send({"t": "trade_offer", "to": "bob", "bank": "c" * 16}); self.assertEqual((await self.a.app.until("trade_error", 5))["reason"], "not_there"); self.assertEqual(self.locked(), 0)

    async def test_a_game_that_is_open_blocks_and_then_goes_on(self):
        tid = await self.offer(True, True); os.makedirs(self.fakeproc + "/9"); open(self.fakeproc + "/9/comm", "w").write("retroarch\n")
        await self.yes(self.a, tid, "red"); await self.yes(self.b, tid, "bank"); s = await self.a.app.until("trade_status", 15); self.assertEqual((s["state"], s["reason"]), ("blocked", "game_running")); self.assertEqual(self.locked(), 2)
        os.remove(self.fakeproc + "/9/comm"); await self.a.app.send({"t": "trade_retry", "tid": tid}); await self.a.app.until("trade_complete", 15); self.assertEqual((self.bank("alice"), self.bank("bob")), ([], [ALAKAZAM])); self.assertIn(GOLEM, self.save(self.save_a))

    async def test_cancelled_after_the_confirm(self):
        before = self.everything(); tid = await self.offer(True, False); await self.yes(self.a, tid, "red"); await self.a.app.until("trade_await", 10); await self.b.app.send({"t": "trade_cancel", "tid": tid}); await self.a.app.until("trade_cancelled", 10); self.assertEqual((self.everything(), self.locked()), (before, 0))

    async def test_a_save_that_cannot_be_written(self):
        before = self.everything(); real = self.srv.h_trade_ready
        def ready(conn, msg):                                                               # bob's save changes in the last moment
            if conn.user == "bob": b = bytearray(open_(self.save_b)); b[0x3000] ^= 0; b[0x7FFF] ^= 1; open(self.save_b, "wb").write(b)
            return real(conn, msg)
        self.srv.h_trade_ready = ready; tid = await self.offer(False, False); await self.yes(self.a, tid, "bank"); await self.yes(self.b, tid)
        while (await self.a.app.until("trade_status", 15))["state"] != "undone": pass
        self.assertEqual((self.everything(), self.locked()), (before, 0))


class PowerCut(Base):
    async def cut(self, at, src_a, pa, src_b=False, pb="", played=False):
        """alice's power goes out at this point of the write; then she starts again"""
        before = self.everything(); self.a.app.close(); self.a.proc.kill(); await self.a.proc.wait(); await self.start(MIYCHAT_TRADE_CRASH=at); self.put_state(self.a, TT.RED)
        tid = await self.offer(src_a, src_b); await self.yes(self.a, tid, pa, "box"); await self.yes(self.b, tid, pb, "box"); await asyncio.wait_for(self.a.proc.wait(), 20); self.a.app.close()
        if played: b = bytearray(open_(self.save_a)); b[0x2598 + 0x55] ^= 1; b[0x3523] = (~sum(b[0x2598:0x3523])) & 0xFF; open(self.save_a, "wb").write(b)
        await asyncio.sleep(0.3); await self.start(); await self.wait(lambda: self.srv.tr_get(tid)["state"] in ("done", "failed"), "the trade is closed"); await asyncio.sleep(0.4)
        self.assertFalse(os.path.exists(self.a.dir + "/trade_move")); self.assertEqual(self.locked(), 0); state = self.srv.tr_get(tid)["state"]
        evo = {KADABRA: ALAKAZAM, GRAVELER: GOLEM}; after = self.everything()
        if state == "failed": self.assertEqual(after, before)
        else: self.assertEqual(sorted(evo.get(x, x) for x in after), sorted(evo.get(x, x) for x in before)); self.assertEqual(after.count(ALAKAZAM) + after.count(GOLEM), 2)
        return state

    async def start(self, **env):
        if os.path.exists(self.a.sock): os.remove(self.a.sock)
        self.a.proc = await asyncio.create_subprocess_exec(MSGD, env=dict(self.a.env, **env), stderr=asyncio.subprocess.DEVNULL); self.a.app = await FakeApp.connect(self.a.sock)
        await self.wait(lambda: self.srv.conns.get("alice") and any(getattr(c, "trade", 0) for c in self.srv.conns["alice"]), "alice is online")


class TestPowerCut(PowerCut): pass


for _at in ("journal", "aside", "stored", "done", "told"):
    for _n, _mix in (("into_a_game", (True, "red")), ("into_the_bank", (False, "bank")), ("plain_trade", (False, ""))):
        def _t(self, at=_at, mix=_mix):
            async def run(): self.assertEqual(await self.cut(at, *mix), "failed" if at in ("journal", "aside") else "done")
            return run()
        setattr(TestPowerCut, "test_%s_%s" % (_n, _at), _t)


class TestPowerCutPlayed(PowerCut):
    async def test_written_then_played(self): self.assertEqual(await self.cut("stored", True, "red", True, "bank", played=True), "done")
    async def test_not_written_then_played(self): self.assertEqual(await self.cut("aside", False, "bank", True, "bank", played=True), "failed")


if __name__ == "__main__":
    unittest.main()
