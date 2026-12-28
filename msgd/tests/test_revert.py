"""Reverts by the owner, end to end: two real msgd + the real server. Everybody gets their own Pokemon back and nothing is doubled.
Run: cd msgd && ./build-native.sh && python3 -m unittest tests.test_revert"""
import asyncio, os, sys, unittest

HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, HERE)
import test_bank_trade as BT  # noqa: E402
from test_bank_trade import hexmon, ALAKAZAM, GOLEM  # noqa: E402
from test_gen1 import open_, check_sums, KADABRA, PIKA, EEVEE, GRAVELER  # noqa: E402
from test_trade_gen2 import crystal_save, g2list, CRYSTAL  # noqa: E402
from test_gen2 import mon as mon2, ABRA  # noqa: E402
import monlog  # noqa: E402


class TestRevert(BT.Base):
    start = BT.PowerCut.start
    def last(self):
        r = self.srv.db.execute("SELECT %s FROM mon_log ORDER BY id DESC LIMIT 1" % ",".join(monlog.LCOLS)).fetchone(); return monlog.row(r) if r else {"kind": "", "state": ""}
    def ask(self, id_): monlog.start(self.srv.db, id_); self.srv.run_admin_cmds()
    async def yes_to(self, *ds):
        for d in ds: q = await d.app.until("trade_revert", 10); await d.app.send({"t": "trade_revert_ok", "tid": q["tid"]})
    async def back(self, id_): await self.wait(lambda: monlog.get(self.srv.db, id_)["state"] == "reverted", "reverted: %r" % monlog.get(self.srv.db, id_)["ev"]); await asyncio.sleep(.2); self.assertEqual(self.locked(), 0)

    async def there_and_back(self, src_a, pa, src_b, pb, ds):
        before = (self.save(self.save_a), self.save(self.save_b), self.bank("alice"), self.bank("bob")); await self.trade(src_a, pa, src_b, pb, "party"); e = self.last(); self.assertEqual(e["state"], "done")
        self.ask(e["id"]); await self.yes_to(*[getattr(self, d) for d in ds]); await self.back(e["id"])
        self.assertEqual((self.save(self.save_a), self.save(self.save_b), self.bank("alice"), self.bank("bob")), before)          # Kadabra and Graveler again, not Alakazam and Golem

    async def test_game_and_game(self): await self.there_and_back(False, "", False, "", "ab")
    async def test_bank_and_bank(self): await self.there_and_back(True, "bank", True, "bank", "")
    async def test_game_to_bank_and_bank_to_game(self): await self.there_and_back(False, "bank", True, "blue", "ab")
    async def test_bank_side_and_game_side(self): await self.there_and_back(True, "bank", False, "", "b")

    async def test_from_a_gen_2_game(self):
        """bank to Crystal (the Pokemon became a Gen 2 one there) and back"""
        self.a.write("Roms/GBC/%s.zip" % CRYSTAL, b"rom"); p = crystal_save(self.a.root + "/Saves/CurrentProfile/saves/Gambatte/%s.srm" % CRYSTAL, [mon2(ABRA, 12, nick="ABRA", ot="ALICE")]); names = lambda: [x["name"].upper() for x in g2list(p)]
        there = names(); await self.trade(True, "crystal", True, "bank"); self.assertIn("GOLEM", names()); e = self.last(); self.ask(e["id"]); await self.yes_to(self.a); await self.back(e["id"]); self.assertEqual((names(), self.bank("alice"), self.bank("bob")), (there, [KADABRA], [GRAVELER]))

    async def test_it_levelled_up_since(self):
        await self.trade(False, "", False, "", "party"); e = self.last(); await asyncio.sleep(.8); b = bytearray(open_(self.save_a)); k = list(b[0x2F2D:0x2F33]).index(GOLEM); b[0x2F34 + k * 44 + 3] = 50; b[0x2F34 + k * 44 + 33] = 50; b[0x3523] = (~sum(b[0x2598:0x3523])) & 0xFF; open(self.save_a, "wb").write(b)
        self.ask(e["id"]); await self.yes_to(self.a, self.b); await self.back(e["id"]); self.assertEqual(self.save(self.save_a), sorted([PIKA, KADABRA, EEVEE]))

    async def test_it_is_not_there_any_more(self):
        old = open_(self.save_a); await self.trade(False, "", False, ""); e = self.last(); b = bytearray(open_(self.save_a)); b[0x30C0] = 0; b[0x30C1] = 0xFF; b[0x3523] = (~sum(b[0x2598:0x3523])) & 0xFF; open(self.save_a, "wb").write(b); s = (open_(self.save_a), open_(self.save_b)); self.assertNotEqual(old, s[0])          # set free
        self.ask(e["id"]); await self.yes_to(self.a, self.b); await self.wait(lambda: (self.last()["rv"] or {}).get("why") == "alice: changed", "the reason"); self.srv.ml_cmd("mon_stop", str(e["id"])); await asyncio.sleep(.3)
        self.assertEqual((self.last()["state"], self.last()["rv"], open_(self.save_a), open_(self.save_b)), ("done", None, *s))

    async def test_deposit_and_withdrawal(self):
        start = self.save(self.save_a); await self.a.app.send({"t": "bank_deposit", "v": "red", "w": "p", "b": 0, "i": 2}); await self.wait(lambda: self.last()["kind"] == "deposit" and self.last()["state"] == "done", "deposited"); d = self.last(); self.assertEqual(self.bank("alice"), sorted([KADABRA, EEVEE])); await asyncio.sleep(.3)
        self.ask(d["id"]); await self.yes_to(self.a); await self.back(d["id"]); self.assertEqual((self.save(self.save_a), self.bank("alice")), (start, [KADABRA])); await asyncio.sleep(.3)
        await self.a.app.send({"t": "bank_withdraw", "id": "a" * 16, "v": "red", "dest": "box"}); await self.wait(lambda: self.last()["kind"] == "withdraw" and self.last()["state"] == "done", "withdrawn"); w = self.last(); await asyncio.sleep(.3)
        self.ask(w["id"]); await self.yes_to(self.a); await self.back(w["id"]); self.assertEqual((self.save(self.save_a), self.bank("alice")), (start, [KADABRA]))

    async def test_offline_then_asked_after_the_login(self):
        await self.trade(False, "bank", True, "bank"); e = self.last(); self.a.app.close(); self.a.proc.kill(); await self.a.proc.wait(); self.ask(e["id"]); await self.start(); await self.yes_to(self.a); await self.back(e["id"]); self.assertEqual(self.save(self.save_a), sorted([PIKA, KADABRA, EEVEE]))


class TestRevertPowerCut(BT.PowerCut):
    """the power goes out on alice's side while the reverse trade is written"""
    last, ask, yes_to = TestRevert.last, TestRevert.ask, TestRevert.yes_to
    async def cut_revert(self, at):
        before = (self.save(self.save_a), self.save(self.save_b)); await self.trade(False, "", False, ""); done = (self.save(self.save_a), self.save(self.save_b)); e = self.last()
        self.a.app.close(); self.a.proc.kill(); await self.a.proc.wait(); await self.start(MIYCHAT_TRADE_CRASH=at); self.ask(e["id"]); await self.yes_to(self.a, self.b); await asyncio.wait_for(self.a.proc.wait(), 20); self.a.app.close(); await asyncio.sleep(.3); await self.start()
        await self.wait(lambda: self.last()["rv"] is None, "settled"); await asyncio.sleep(.5); self.assertEqual((self.save(self.save_a), self.save(self.save_b)), before if self.last()["state"] == "reverted" else done); return self.last()["state"]
    async def test_before_the_write(self): self.assertEqual(await self.cut_revert("aside"), "done")
    async def test_after_the_write(self): self.assertEqual(await self.cut_revert("stored"), "reverted")
    async def test_after_the_report(self): self.assertEqual(await self.cut_revert("done"), "reverted")


for _c in (TestRevertPowerCut,):
    for _n in dir(BT.PowerCut):
        if _n.startswith("test_") and _n not in _c.__dict__: setattr(_c, _n, None)
del BT
if __name__ == "__main__":
    unittest.main()
