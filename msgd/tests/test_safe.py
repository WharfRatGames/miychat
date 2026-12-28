"""Rather two than none, end to end: missing Pokemon, copies, cut-off moves and restored backups. Real msgd + the real server.
Run: cd msgd && ./build-native.sh && python3 -m unittest tests.test_safe"""
import asyncio, glob, os, sys, unittest

HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, HERE)
import test_bank as TB, test_bank_trade as BT  # noqa: E402,E401
from test_gen1 import make_save, mon, open_, fix, enc, KADABRA, PIKA, EEVEE, GRAVELER  # noqa: E402
from test_oldsave import red  # noqa: E402
from test_trade_gen2 import g2list  # noqa: E402
import monlog  # noqa: E402

GOLEM = 0x31


class Bank(TB.BankBase):
    async def asyncSetUp(self): await super().asyncSetUp()
    async def played(self, data, path=None): self.run_game(True); await asyncio.sleep(0.7); open(path or self.red, "wb").write(data); self.run_game(False)
    def log(self): return monlog.row(self.srv.db.execute("SELECT %s FROM mon_log ORDER BY id DESC LIMIT 1" % ",".join(monlog.LCOLS)).fetchone())
    async def quiet(self, t="trade_note", secs=1.5):
        with self.assertRaises(asyncio.TimeoutError): await self.a.app.until(t, secs)
    async def out(self):
        """the Kadabra went into the bank and came out again: the log says it is in Red"""
        await self.deposit(); await self.withdraw(self.held()[0]); await asyncio.sleep(.5); self.assertEqual(self.held(), [])
    async def answer(self, n, yes): await self.a.app.send({"t": "trade_note_ok", "tid": n["tid"], "yes": yes}); await self.a.app.until("trade_note_end", 10)
    def backup(self, data): return next(os.path.basename(p) for p in glob.glob(self.a.root + "/Saves/Trade backups/*.srm") if open_(p) == data)
    async def restore(self, f, t="trade_restore"): await self.a.app.send({"t": t, "v": "red", "f": f}); return await self.a.app.until("trade_restored" if t == "trade_restore" else "trade_restore_plan", 15)


class TestMissing(Bank):
    async def test_missing_then_get_it_back(self):
        await self.out(); await self.quiet(secs=1); old = red("PE", hours=9, pika=40); await self.played(old)          # the play time went on: the guard sees nothing odd
        n = await self.a.app.until("trade_note", 10); self.assertEqual((n["kind"], n["game"], int(n["mon"][:2], 16)), ("lost", "red", KADABRA)); self.assertEqual(open_(self.red), old)
        await self.answer(n, True); self.assertEqual(len(self.held()), 1); self.assertEqual(open_(self.red), old); self.assertEqual((await self.withdraw(self.held()[0]))["state"], "written"); self.assertIn(KADABRA, self.red_mons())

    async def test_released_is_asked_once(self):
        await self.out(); await self.played(red("PE", hours=9)); n = await self.a.app.until("trade_note", 10); await self.answer(n, False); await self.played(red("PE", hours=10)); await self.quiet(); self.assertEqual(self.held(), [])

    async def test_it_turns_up_again(self):
        await self.out(); b = open_(self.red); await self.played(red("PE", hours=9)); n = await self.a.app.until("trade_note", 10); await self.played(b); self.assertEqual((await self.a.app.until("trade_note_end", 10))["tid"], n["tid"])

    async def test_the_question_waits_for_the_next_start(self):
        await self.out(); await self.played(red("PE", hours=9)); n = await self.a.app.until("trade_note", 10); await self.restart_msgd(); self.assertEqual((await self.a.app.until("trade_note", 10))["tid"], n["tid"])

    async def test_evolved_grown_or_at_the_day_care_is_not_missing(self):
        await self.out(); b = bytearray(red("PKE", hours=9)); i = list(b[0x2F2D:0x2F30]).index(KADABRA); b[0x2F2D + i] = 0x95; b[0x2F34 + i * 44] = 0x95; b[0x2F34 + i * 44 + 33] = 60; fix(b); await self.played(bytes(b)); await self.quiet()
        b = bytearray(red("PE", hours=10)); b[0x2CF4] = 1; b[0x2D0B:0x2D0B + 33] = mon(KADABRA, 38, (93, 0, 0, 0)); fix(b); await self.played(bytes(b)); await self.quiet()

    async def test_moved_to_an_own_gen_2_game(self):
        await self.deposit(); await self.withdraw(self.held()[0], "crystal"); k = next(e for e in g2list(self.crystal) if e["name"] == "KADABRA"); self.assertTrue(k); c = open_(self.crystal); self.assertNotIn(KADABRA, self.red_mons())
        await self.played(c, self.crystal); await self.quiet()


class TestCopies(Bank):
    async def test_a_copy_can_be_moved_and_is_marked_in_the_log(self):
        await self.deposit(); (id_,) = self.held(); await self.withdraw(id_, "crystal"); os.unlink(self.a.dir + "/trade_guard"); self.a.app.close(); await self.restart_msgd(); await self.played(red("PKE", hours=9))          # a new card: the Miyoo itself knows nothing any more
        self.assertEqual((await self.deposit())["state"], "written"); self.assertEqual(len(self.held()), 1); self.assertIn("Possible copy: It looks like the one that went into Pokemon Crystal", str(self.log()["ev"])); await self.quiet()

    async def test_cut_off_and_unreadable(self):
        await self.deposit(); (id_,) = self.held(); await self.restart_msgd(MIYCHAT_BANK_CRASH="aside"); await self.a.app.send({"t": "bank_withdraw", "id": id_, "v": "red", "dest": "box"}); await asyncio.wait_for(self.a.proc.wait(), 10); open(self.red, "wb").write(b"broken"); await self.restart_msgd()
        await self.wait(lambda: self.held() == [id_], "usable at once"); await self.wait(lambda: not self.journal(), "closed"); self.assertEqual((await self.a.app.until("trade_note", 10))["kind"], "cut")


class TestRestore(Bank):
    async def test_a_deposit_is_done_again(self):
        old = open_(self.red); await self.deposit(); f = self.backup(old); p = await self.restore(f, "trade_restore_look"); self.assertEqual([(x["act"], x["at"]) for x in p["items"]], [("take", "bank")]); self.assertNotIn(KADABRA, self.red_mons())
        r = await self.restore(f); self.assertEqual((r["checked"], [x["act"] for x in r["items"]]), (True, ["take"])); self.assertEqual(self.red_mons(), [PIKA, EEVEE]); self.assertEqual(len(self.held()), 1); await self.quiet("trade_old"); self.assertEqual(self.red_mons(), [PIKA, EEVEE])

    async def test_a_withdrawal_is_done_again_with_its_levels(self):
        await self.deposit(); without = open_(self.red); await self.withdraw(self.held()[0], dest="party"); b = bytearray(open_(self.red)); i = b[0x2F2C] - 1; self.assertEqual(b[0x2F2D + i], KADABRA); b[0x2F34 + i * 44 + 33] = 44; fix(b); await self.played(bytes(b)); await asyncio.sleep(1)
        r = await self.restore(self.backup(without)); self.assertEqual([x["act"] for x in r["items"]], ["put"]); s = open_(self.red); self.assertEqual((s[0x30C0], s[0x30C1], s[0x30D6 + 3]), (1, KADABRA, 44)); self.assertEqual(self.held(), []); await self.quiet()

    async def test_no_room_goes_into_the_bank(self):
        await self.deposit(); full = bytes(make_save([(mon(PIKA, 5), "ALICE", "P")] * 6, 0, {n: [(mon(EEVEE, 5), "ALICE", "E")] * 20 for n in range(12)})); await self.withdraw(self.held()[0]); f = self.backup(open_(self.red)); open(self.a.root + "/Saves/Trade backups/" + f, "wb").write(full)
        r = await self.restore(f); self.assertEqual([x["act"] for x in r["items"]], ["bank"]); await self.wait(lambda: len(self.held()) == 1, "it is in the bank"); self.assertEqual(open_(self.red), full); await self.quiet()

    async def test_not_confirmed_stays(self):
        old = open_(self.red); await self.deposit(); self.srv.db.execute("UPDATE bank SET state='gone'"); r = await self.restore(self.backup(old)); self.assertEqual([x["act"] for x in r["items"]], ["left"]); self.assertEqual(open_(self.red), old)
        await asyncio.sleep(1); self.assertEqual(open_(self.red), old)                              # and the guard leaves it alone

    async def test_gone_from_the_other_game_too_stays(self):
        old, c = open_(self.red), open_(self.crystal); await self.deposit(); await self.withdraw(self.held()[0], "crystal"); f = self.backup(old); self.assertEqual([x["act"] for x in (await self.restore(f, "trade_restore_look"))["items"]], ["take"]); os.unlink(self.a.dir + "/trade_guard"); open(self.crystal, "wb").write(c)
        self.assertEqual([x["act"] for x in (await self.restore(f))["items"]], ["left"]); self.assertIn(KADABRA, self.red_mons())

    async def test_not_online(self):
        old = open_(self.red); await self.deposit(); await self.srv.stop(); await asyncio.sleep(.5); r = await self.restore(self.backup(old)); self.assertEqual((r["checked"], r["items"]), (False, [])); self.assertEqual(open_(self.red), old); await self.srv.start()


if __name__ == "__main__":
    unittest.main()
