"""The save guard: a game that goes back to a save from before a trade or a bank move (an older save state was loaded, and maybe played on).
Real msgd + real server. Run: cd msgd && ./build-native.sh && python3 -m unittest tests.test_oldsave"""
import asyncio, glob, os, sys, unittest

HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, HERE)
import test_bank as TB, test_trade as TT  # noqa: E402
from test_gen1 import make_save, mon, open_, fix, KADABRA, PIKA, EEVEE  # noqa: E402
from test_gen2 import mon as mon2, ABRA, SLOWPOKE, KINGS_ROCK  # noqa: E402
from test_trade_gen2 import crystal_save, g2list, CRYSTAL  # noqa: E402


def red(names, hours=0, pika=30, box=()):
    """a Red save; names: which of the three are in the party; hours: its play time"""
    m = {"P": (mon(PIKA, pika), "ALICE", "SPARKY"), "K": (mon(KADABRA, 38, (93, 0, 0, 0)), "ALICE", "KADABRA"), "E": (mon(EEVEE, 10), "ALICE", "Fluffy")}
    b = bytearray(make_save([m[c] for c in names])); b[0x2CED] = hours; fix(b); return bytes(b)


class TestBankOldSave(TB.BankBase):
    async def played(self, data):
        """a game session that ends with this save"""
        self.run_game(True); await asyncio.sleep(0.7); open(self.red, "wb").write(data); self.run_game(False)

    async def quiet(self, secs=1.2):
        with self.assertRaises(asyncio.TimeoutError): await self.a.app.until("trade_old", secs)

    async def test_deposit_undone_then_put_back(self):
        self.put_state(); await self.deposit(); good = open_(self.red); old = red("PKE", pika=31); self.put_state(); await self.played(old)
        q = await self.a.app.until("trade_old", 10); self.assertEqual((q["kind"], q["gone"], q["got"], q["moves"], q["keep"], q["v"]), ("in", "KADABRA", "", 1, True, "red"))
        self.assertEqual(open_(self.red), old)                                                                                          # nothing is changed before the player says so
        for m in ({"t": "bank_deposit", "v": "red", "w": "p", "b": 0, "i": 1}, {"t": "bank_withdraw", "id": self.held()[0], "v": "red", "dest": "box"}):
            self.assertEqual((await self.ask(m, "bank_error"))["reason"], "old_save"); self.assertEqual(self.journal(), [])
        await self.a.app.send({"t": "trade_old_put", "id": q["id"]}); d = await self.a.app.until("trade_old_done", 10); self.assertEqual((d["how"], d["reason"]), ("put", ""))
        self.assertEqual(open_(self.red), good); self.assertEqual(len(self.held()), 1); self.assertFalse(os.path.exists(self.state()))
        self.assertIn(old, [open_(p) for p in glob.glob(self.a.root + "/Saves/Trade backups/*.srm")])                                    # what was played is in the backups
        self.assertEqual((await self.withdraw(self.held()[0]))["state"], "written")

    async def test_deposit_undone_and_the_older_save_kept(self):
        await self.deposit(); old = red("PKE", pika=31); await self.played(old); q = await self.a.app.until("trade_old", 10)
        await self.a.app.send({"t": "trade_old_keep", "id": q["id"]}); d = await self.a.app.until("trade_old_done", 10); self.assertEqual((d["how"], d["reason"]), ("keep", ""))
        self.assertEqual((open_(self.red), self.rows()), (old, [])); await self.quiet()                                                  # one Kadabra, in the game
        self.assertEqual((await self.deposit())["state"], "written"); self.assertEqual(len(self.held()), 1)

    async def test_withdrawal_undone_and_the_older_save_kept(self):
        open(self.red, "wb").write(red("PKE", hours=9)); await self.deposit(); (id_,) = self.held(); open(self.red, "wb").write(red("PE", hours=10)); await asyncio.sleep(1)
        await self.withdraw(id_); self.assertEqual(self.rows(), []); old = red("PE", hours=9, pika=31); await self.played(old)
        q = await self.a.app.until("trade_old", 10); self.assertEqual((q["kind"], q["got"], q["keep"]), ("out", "KADABRA", True))
        await self.a.app.send({"t": "trade_old_keep", "id": q["id"]}); self.assertEqual((await self.a.app.until("trade_old_done", 10))["reason"], ""); self.assertEqual((self.held(), open_(self.red)), ([id_], old))

    async def test_released_after_a_withdrawal_is_not_an_older_save(self):
        open(self.red, "wb").write(red("PKE", hours=9)); await self.deposit(); await self.withdraw(self.held()[0]); await self.played(red("PE", hours=10)); await self.quiet()          # the play time went on: the player did that
        self.assertEqual(self.rows(), [])

    async def test_playing_on_is_followed(self):
        """honest sessions update the good save, and going back to before the move is still noticed days of play later"""
        await self.deposit(); await self.played(red("PE", hours=1, pika=35)); await self.quiet(); later = red("PE", hours=2, pika=40); await self.played(later); await self.quiet()
        await self.played(red("PKE", hours=3, pika=31)); q = await self.a.app.until("trade_old", 10)
        await self.a.app.send({"t": "trade_old_put", "id": q["id"]}); await self.a.app.until("trade_old_done", 10); self.assertEqual(open_(self.red), later)

    async def test_in_out_in_only_the_last_move_counts(self):
        await self.deposit(); await self.withdraw(self.held()[0]); now = open_(self.red); await self.played(red("PKE", hours=1)); await self.quiet(); self.assertNotEqual(open_(self.red), now); self.assertEqual(self.rows(), [])

    async def test_same_values_but_another_pokemon(self):
        """cheat-made Pokemon can all have the same values: catching one is not the old one coming back"""
        await self.deposit(); await self.played(bytes(make_save([(mon(PIKA, 30 + k), "ALICE", "P%d" % k) for k in range(5)]))); await self.quiet()

    async def test_evolved_after_the_old_state(self):
        await self.deposit(); await self.played(bytes(make_save([(mon(PIKA, 30), "ALICE", "SPARKY"), (mon(0x95, 39), "ALICE", "ALAKAZAM"), (mon(EEVEE, 10), "ALICE", "Fluffy")])))
        self.assertEqual((await self.a.app.until("trade_old", 10))["gone"], "KADABRA")

    async def test_the_question_survives_a_restart_and_needs_the_game_closed(self):
        await self.deposit(); good = open_(self.red); await self.played(red("PKE", pika=31)); await self.a.app.until("trade_old", 10); await self.restart_msgd()
        q = await self.a.app.until("trade_old", 10); self.run_game(True); await self.a.app.send({"t": "trade_old_put", "id": q["id"]}); self.assertEqual((await self.a.app.until("trade_old_done", 10))["reason"], "game_running")
        await self.a.app.send({"t": "trade_old_keep", "id": q["id"]}); self.assertEqual((await self.a.app.until("trade_old_done", 10))["reason"], "game_running"); self.run_game(False)
        await self.a.app.send({"t": "trade_old_put", "id": q["id"]}); self.assertEqual((await self.a.app.until("trade_old_done", 10))["reason"], ""); self.assertEqual(open_(self.red), good)

    async def test_the_correction_is_asked_again_when_the_answer_is_lost(self):
        await self.deposit(); await self.played(red("PKE", pika=31)); q = await self.a.app.until("trade_old", 10); real, n = self.srv.h_bank_fix, []
        def lose(conn, msg):
            n.append(1)
            if len(n) > 1: return real(conn, msg)
            send, conn.send = conn.send, lambda *a: None; real(conn, msg); conn.send = send
        self.srv.h_bank_fix = lose; await self.a.app.send({"t": "trade_old_keep", "id": q["id"]}); self.assertEqual((await self.a.app.until("trade_old_done", 15))["reason"], ""); self.assertGreater(len(n), 1); self.assertEqual(self.rows(), [])

    async def test_moved_into_another_game_since(self):
        """the deposited Kadabra is in Crystal by now: the older Red save cannot be kept as it is, only put right"""
        await self.deposit(); await self.withdraw(self.held()[0], "crystal"); good = open_(self.red); await self.played(red("PKE", pika=31)); q = await self.a.app.until("trade_old", 10)
        await self.a.app.send({"t": "trade_old_keep", "id": q["id"]}); self.assertEqual((await self.a.app.until("trade_old_done", 10))["reason"], "moved_on")
        await self.a.app.send({"t": "trade_old_put", "id": q["id"]}); self.assertEqual((await self.a.app.until("trade_old_done", 10))["reason"], ""); self.assertEqual(open_(self.red), good)

    async def test_crystal(self):
        await self.deposit("crystal", "b", 0, 1); good = open_(self.crystal); self.run_game(True); await asyncio.sleep(0.7)
        crystal_save(self.crystal, [mon2(SLOWPOKE, 25, KINGS_ROCK, nick="SLOWPOKE", ot="ALICE"), mon2(ABRA, 12, nick="ABRA", ot="ALICE")]); self.run_game(False)
        q = await self.a.app.until("trade_old", 10); self.assertEqual((q["v"], q["gone"]), ("crystal", "ABRA")); await self.a.app.send({"t": "trade_old_put", "id": q["id"]}); await self.a.app.until("trade_old_done", 10); self.assertEqual(open_(self.crystal), good)

    async def test_two_moves_then_reverted_to_before_the_first(self):
        first = open_(self.red); await self.deposit(); await self.deposit(i=1); good = open_(self.red); await self.played(first); r = await self.a.app.until("trade_reverted", 10); self.assertEqual(r["kind"], "bank"); self.assertEqual(open_(self.red), good)


class TestTradeOldSave(TT.TradeBase):
    async def test_trade_undone(self):
        await self.start_trade()
        for d in (self.a, self.b): await d.app.until("trade_complete", 20)
        good = open_(self.save_a); await asyncio.sleep(0.8); old = red("PKE", pika=31); open(self.save_a, "wb").write(old)
        q = await self.a.app.until("trade_old", 10); self.assertEqual((q["kind"], q["gone"], q["who"], q["keep"]), ("trade", "KADABRA", "bob", False)); self.assertIn(q["got"], ("GRAVELER", "GOLEM"))
        await self.a.app.send({"t": "trade_old_keep", "id": q["id"]}); self.assertEqual((await self.a.app.until("trade_old_done", 10))["reason"], "trade"); self.assertEqual(open_(self.save_a), old)
        await self.a.app.send({"t": "trade_offer", "to": "bob", "v": "red", "w": "p", "b": 0, "i": 0}); self.assertEqual((await self.a.app.until("trade_error", 10))["reason"], "old_save")
        await self.a.app.send({"t": "trade_old_put", "id": q["id"]}); self.assertEqual((await self.a.app.until("trade_old_done", 10))["reason"], ""); self.assertEqual(open_(self.save_a), good)


if __name__ == "__main__":
    unittest.main()
