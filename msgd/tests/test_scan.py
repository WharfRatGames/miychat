"""The Pokemon check: every trade and bank move writes a list of all Pokemon before and after, and a save in which anything else would change is never written.
Run: cd msgd && ./build-native.sh && python3 -m unittest tests.test_scan"""
import asyncio, glob, os, shutil, sys, unittest

HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, HERE)
import test_bank as TB, test_trade as TT  # noqa: E402
from test_bank import RED, CRYSTAL  # noqa: E402
from test_gen1 import open_  # noqa: E402

GOLD = "Pokemon - Gold Version (USA, Europe) (SGB Enhanced) (GB Compatible)"


def lists(dev, game=""): return sorted(glob.glob(glob.escape(dev.root + "/Saves/Trade backups/Checks/" + game) + "*.txt"), key=os.path.getmtime)
def text(p): return open(p).read()


class TestBankCheck(TB.BankBase):
    async def test_a_deposit_is_listed_before_and_after(self):
        m = await self.deposit(); self.assertEqual((m["state"], m["checked"]), ("written", 2))
        (p,) = lists(self.a, RED); t = text(p); self.assertTrue(os.path.exists(p.replace("/Checks/", "/")[:-4] + ".srm"))          # same name as the backup from before
        if os.environ.get("SHOW"): print(t)
        for s in ("KADABRA goes into the bank", "BEFORE - " + RED, "3 Pokemon: 3 in the party, 0 in boxes", '"SPARKY"  OT ALICE/', "Moves: CONFUSION", "OTHER GAME, NOT TOUCHED - " + CRYSTAL, "SLOWPOKE", "holds KING'S ROCK", "IN THE BANK, as of",
                  "3 Pokemon before, 2 now, 2 unchanged", "LEFT:\nParty 2   KADABRA     L38", "RESULT: OK."): self.assertIn(s, t)
        self.assertNotIn("ARRIVED", t)

    async def test_a_withdrawal_lists_the_bank_too(self):
        await self.deposit(); (id_,) = self.held(); await asyncio.sleep(1.1); m = await self.withdraw(id_, "crystal"); self.assertEqual((m["state"], m["checked"]), ("written", 4))
        t = text(lists(self.a, CRYSTAL)[-1]); bank = t[t.index("IN THE BANK"):t.index("If nothing follows")]
        self.assertIn("1 Pokemon", bank); self.assertIn("KADABRA", bank); self.assertIn("ARRIVED:\nBox 1-3   KADABRA", t); self.assertIn("3 Pokemon before, 4 now, 3 unchanged", t); self.assertIn("RESULT: OK.", t)

    async def test_a_save_where_something_else_changes_is_never_written(self):
        before = open_(self.red); await self.restart_msgd(MIYCHAT_SCAN_BREAK="1")
        m = await self.deposit(); self.assertEqual((m["state"], m["reason"]), ("failed", "check_failed")); self.assertEqual(open_(self.red), before); self.assertEqual(self.rows(), [])          # not in the bank either
        await self.restart_msgd(); await self.deposit(); (id_,) = self.held(); before = open_(self.red); await self.restart_msgd(MIYCHAT_SCAN_BREAK="1")
        m = await self.withdraw(id_); self.assertEqual(m["reason"], "check_failed"); self.assertEqual(open_(self.red), before); self.assertEqual(self.held(), [id_])

    async def test_gold_on_the_same_card_does_not_disturb_crystal(self):
        """both are Gen 2 with their data in different places: listing Gold in the middle of a Crystal move must not mix them up"""
        self.a.write("Roms/GBC/%s.zip" % GOLD, b"rom"); g = self.a.root + "/Saves/CurrentProfile/saves/Gambatte/%s.srm" % GOLD; shutil.copy(HERE + "/fixtures/gold_new.srm", g); gb = open(g, "rb").read()
        m = await self.deposit("crystal", "b", 0, 0); self.assertEqual((m["state"], m["checked"]), ("written", 2)); TB.sums_ok(self, open_(self.crystal)); names = str(TB.g2list(self.crystal)); self.assertIn("ABRA", names); self.assertIn("TOTODILE", names); self.assertNotIn("SLOWPOKE", names)
        self.assertIn("OTHER GAME, NOT TOUCHED - " + GOLD, text(lists(self.a, CRYSTAL)[-1])); self.assertEqual(open(g, "rb").read(), gb)

    async def test_no_list_no_move(self):
        self.a.write("Saves/Trade backups/Checks", b"a file is in the way"); before = open_(self.red); m = await self.deposit(); self.assertEqual((m["state"], m["reason"]), ("failed", "backup_failed")); self.assertEqual(open_(self.red), before)

    async def test_a_power_cut_after_the_write_still_gets_its_result(self):
        await self.restart_msgd(MIYCHAT_BANK_CRASH="stored"); await self.a.app.send({"t": "bank_deposit", "v": "red", "w": "p", "b": 0, "i": 1}); await asyncio.wait_for(self.a.proc.wait(), 15)
        self.assertNotIn("RESULT", text(lists(self.a, RED)[-1])); await self.restart_msgd(); await self.wait(lambda: not self.journal(), "the move is closed"); self.assertIn("RESULT: OK.", text(lists(self.a, RED)[-1]))

    async def test_old_lists_are_cleaned_up(self):
        for k in range(70): self.a.write("Saves/Trade backups/Checks/%s - 20250101-0000%02d.txt" % (RED, k % 60) if k < 60 else "Saves/Trade backups/Checks/%s - 20250102-0000%02d.txt" % (RED, k), b"old")
        self.a.write("Saves/Trade backups/Checks/%s - 20250101-000000.txt" % CRYSTAL, b"other game"); await self.deposit()
        self.assertEqual(len(lists(self.a, RED)), 60); self.assertIn("RESULT: OK.", text(sorted(lists(self.a, RED))[-1])); self.assertEqual(len(lists(self.a, CRYSTAL)), 1)


class TestTradeCheck(TT.TradeBase):
    async def test_a_trade_is_checked_on_both_sides(self):
        await self.start_trade()
        for d, n in ((self.a, 3), (self.b, 2)):
            while True:
                m = await d.app.until("trade_status", 20)
                if m["state"] == "written": break
            self.assertEqual(m["checked"], n); t = text(lists(d)[-1]); self.assertIn("RESULT: OK.", t); self.assertIn("LEFT:", t); self.assertIn("ARRIVED:", t)
        self.assertIn("Trade, KADABRA was traded for GRAVELER", text(lists(self.a)[-1])); self.assertIn("GOLEM", text(lists(self.a)[-1]).split("ARRIVED:")[1])


class TestTradeCheckFails(TT.TradeBase):
    env_a = {"MIYCHAT_SCAN_BREAK": "1"}
    async def test_nothing_is_written_on_either_side(self):
        a, b = open_(self.save_a), open_(self.save_b); await self.start_trade()
        while True:
            m = await self.a.app.until("trade_status", 20)
            if m["state"] == "blocked": break
        self.assertEqual(m["reason"], "check_failed"); await asyncio.sleep(1); self.assertEqual((open_(self.save_a), open_(self.save_b)), (a, b))


for c in (TB, TT):          # only the tests of this file
    for n in dir(c):
        if n.startswith("Test"): delattr(c, n)

if __name__ == "__main__": unittest.main()
