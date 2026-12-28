"""Pokemon Bank end to end: a real msgd + the real server, on copies of save files. The interruption tests cut the power, the connection or the
server at every step; each must end with the Pokemon in exactly one place. Run: cd msgd && ./build-native.sh && python3 -m unittest tests.test_bank"""
import asyncio, glob, json, os, shutil, sys, tempfile, unittest

HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, HERE)
from test_xfer import Dev  # noqa: E402
from test_ipc import FakeApp, MSGD  # noqa: E402
from test_gen1 import make_save, mon, check_sums, open_, KADABRA, PIKA, EEVEE  # noqa: E402
from test_gen2 import mon as mon2, ABRA, SLOWPOKE, KINGS_ROCK  # noqa: E402
from test_trade_gen2 import crystal_save, g2list, sums_ok, CRYSTAL  # noqa: E402
from server import Server  # noqa: E402

RED = "Pokemon - Red Version (USA, Europe)"
POINTS = ("asked", "ok", "journal", "aside", "stored", "logged", "done", "told")          # bk_crash() in bank.h, in the order they are passed


class BankBase(unittest.IsolatedAsyncioTestCase):
    async def asyncSetUp(self):
        if not os.path.exists(MSGD): self.skipTest("build first")
        self.tmp = tempfile.TemporaryDirectory(); self.fakeproc = tempfile.mkdtemp(); self.addCleanup(shutil.rmtree, self.fakeproc, True)
        self.srv = Server(self.tmp.name + "/t.db", port=0, scrypt_n=2 ** 10, burst=50); await self.srv.start()
        self.a = await Dev(self, "alice", "", dict(MIYCHAT_PROC=self.fakeproc, MIYCHAT_GUARD_MS="300")).start()
        self.a.write("Roms/GB/%s.zip" % RED, b"rom"); self.a.write("Roms/GBC/%s.zip" % CRYSTAL, b"rom")
        self.red = self.a.write("Saves/CurrentProfile/saves/Gambatte/%s.srm" % RED, bytes(make_save([(mon(PIKA, 30), "ALICE", "SPARKY"), (mon(KADABRA, 38, (93, 0, 0, 0)), "ALICE", "KADABRA"), (mon(EEVEE, 10), "ALICE", "Fluffy")])))
        self.crystal = crystal_save(self.a.root + "/Saves/CurrentProfile/saves/Gambatte/%s.srm" % CRYSTAL, [mon2(SLOWPOKE, 20, KINGS_ROCK, nick="SLOWPOKE", ot="ALICE"), mon2(ABRA, 12, nick="ABRA", ot="ALICE")])

    async def asyncTearDown(self): await self.a.stop(); await self.srv.stop(); self.tmp.cleanup()

    # ---- helpers ----
    async def restart_msgd(self, **env):
        """start msgd again on the same card (the login is kept)"""
        if self.a.app: self.a.app.close()
        if self.a.proc.returncode is None: self.a.proc.kill()
        await self.a.proc.wait()
        if os.path.exists(self.a.sock): os.remove(self.a.sock)
        self.a.proc = await asyncio.create_subprocess_exec(MSGD, env=dict(self.a.env, **env), stderr=asyncio.subprocess.DEVNULL)
        self.a.app = await FakeApp.connect(self.a.sock); await self.wait(lambda: self.srv.conns.get("alice"), "msgd is online")

    async def wait(self, cond, what, secs=20):
        for _ in range(int(secs * 20)):
            if cond(): return
            await asyncio.sleep(0.05)
        self.fail("timed out: " + what)

    def journal(self): return glob.glob(self.a.dir + "/bank_move.*")
    def rows(self, *states): return [tuple(r) for r in self.srv.db.execute("SELECT id,state FROM bank WHERE state IN ('held','in','out') ORDER BY created,rowid")]
    def held(self): return [i for i, s in self.rows() if s == "held"]
    def red_mons(self): b = open_(self.red); check_sums(self, bytearray(b)); return list(b[0x2F2D:0x2F2D + b[0x2F2C]]) + list(b[0x30C1:0x30C1 + b[0x30C0]])
    def state(self, game=RED): return self.a.root + "/Saves/CurrentProfile/states/Gambatte/%s.state.auto" % game
    def put_state(self, game=RED): self.a.write("Saves/CurrentProfile/states/Gambatte/%s.state.auto" % game, b"old state"); self.a.write("Saves/CurrentProfile/states/Gambatte/%s.state.auto.png" % game, b"png")
    def run_game(self, on):
        d = self.fakeproc + "/77"
        if on: os.makedirs(d); open(d + "/comm", "w").write("retroarch\n")
        else: shutil.rmtree(d)

    async def ask(self, msg, t="bank_status", timeout=10): await self.a.app.send(msg); return await self.a.app.until(t, timeout)
    async def move(self, msg):
        await self.a.app.send(msg)
        while True:
            m = await self.a.app.until("bank_status", 15)
            if m["state"] != "asked": break
        await self.wait(lambda: not self.journal(), "the move is closed"); return m
    async def deposit(self, v="red", w="p", b=0, i=1): return await self.move({"t": "bank_deposit", "v": v, "w": w, "b": b, "i": i})
    async def withdraw(self, id_, v="red", dest="box"): return await self.move({"t": "bank_withdraw", "id": id_, "v": v, "dest": dest})


class TestMoves(BankBase):
    async def test_deposit_then_withdraw(self):
        before = open_(self.red); self.put_state()
        r = await self.deposit(); self.assertEqual((r["state"], r["kind"], r["auto_state"]), ("written", "in", 1))
        self.assertEqual(self.red_mons(), [PIKA, EEVEE]); (id_,) = self.held()
        self.assertFalse(os.path.exists(self.state())); self.assertEqual(open(self.state() + ".before-trade", "rb").read(), b"old state"); self.assertTrue(os.path.exists(self.state() + ".before-trade.png"))
        self.assertIn(before, [open_(p) for p in glob.glob(self.a.root + "/Saves/Trade backups/*.srm")])
        r = await self.withdraw(id_); self.assertEqual((r["state"], r["dest"], r["full"]), ("written", "box", 0))
        self.assertEqual(self.red_mons(), [PIKA, EEVEE, KADABRA]); self.assertEqual(self.rows(), [])                       # still a Kadabra: this is not a trade, so nothing evolves

    async def test_withdraw_to_the_party_and_a_full_party(self):
        await self.deposit(); (id_,) = self.held(); r = await self.withdraw(id_, dest="party"); self.assertEqual((r["dest"], open_(self.red)[0x2F2C]), ("party", 3))
        await self.deposit(i=2); (id_,) = self.held()
        full = make_save([(mon(PIKA, 30 + k), "ALICE", "P%d" % k) for k in range(6)]); open(self.red, "wb").write(bytes(full))
        r = await self.withdraw(id_, dest="party"); self.assertEqual((r["state"], r["dest"], r["full"]), ("written", "box", 1)); self.assertEqual(len(self.red_mons()), 7)

    async def test_between_the_generations(self):
        await self.deposit(); (id_,) = self.held(); await self.withdraw(id_, "crystal"); sums_ok(self, open_(self.crystal))
        self.assertIn(("KADABRA", 38, "box"), [(e["name"], e["level"], e["where"]) for e in g2list(self.crystal)])
        lst = g2list(self.crystal); pos = next(e for e in lst if e["name"] == "KADABRA"); await self.deposit("crystal", "b", pos["box"], pos["idx"]); (id_,) = self.held()
        self.assertEqual((await self.withdraw(id_, "red"))["state"], "written"); self.assertEqual(self.red_mons(), [PIKA, EEVEE, KADABRA])

    async def test_a_gen2_pokemon_that_does_not_fit_stays_in_the_bank(self):
        r = await self.deposit("crystal", "b", 0, 0); self.assertEqual(r["state"], "written"); (id_,) = self.held(); before = open_(self.red)          # Slowpoke with King's Rock
        r = await self.withdraw(id_, "red"); self.assertEqual((r["state"], r["reason"]), ("failed", "gen_mismatch")); self.assertEqual((self.held(), open_(self.red)), ([id_], before))
        await self.withdraw(id_, "crystal"); self.assertIn(("SLOWPOKE", KINGS_ROCK), [(e["name"], e["item"]) for e in g2list(self.crystal)])

    async def test_refusals_change_nothing(self):
        before = open_(self.red)
        self.run_game(True); self.assertEqual((await self.ask({"t": "bank_deposit", "v": "red", "w": "p", "b": 0, "i": 1}, "bank_error"))["reason"], "game_running"); self.run_game(False)
        for m, why in (({"v": "red", "w": "p", "b": 0, "i": 9}, "cannot_offer"), ({"v": "blue", "w": "p", "b": 0, "i": 0}, "no_save"), ({"v": "tetris", "w": "p"}, "no_save")):
            self.assertEqual((await self.ask(dict(m, t="bank_deposit"), "bank_error"))["reason"], why)
        self.assertEqual((await self.withdraw("0123456789abcdef"))["reason"], "not_there")
        one = make_save([(mon(PIKA, 30), "ALICE", "SPARKY")]); open(self.red, "wb").write(bytes(one))
        self.assertEqual((await self.ask({"t": "bank_deposit", "v": "red", "w": "p", "b": 0, "i": 0}, "bank_error"))["reason"], "cannot_offer")                 # the last one in the party stays
        self.assertEqual((open_(self.red), self.rows(), self.journal()), (bytes(one), [], []))
        open(self.red, "wb").write(before)

    async def test_full_bank(self):
        for n in range(100): self.srv.bank_add("alice", "%016x" % n, {"mon": "26001826" + "00" * 29 + "8c" + "50" * 10 + "80" + "50" * 10, "game": "red", "lang": "en"}, "held")
        before = open_(self.red); r = await self.deposit(); self.assertEqual((r["state"], r["reason"]), ("failed", "full")); self.assertEqual((open_(self.red), len(self.held())), (before, 100))

    async def test_other_language_and_full_boxes(self):
        await self.deposit(); (id_,) = self.held(); self.srv.db.execute("UPDATE bank SET lang='de'")
        self.assertEqual((await self.withdraw(id_))["reason"], "language"); self.srv.db.execute("UPDATE bank SET lang='en'"); self.assertEqual(self.held(), [id_])

    async def test_game_opened_or_save_changed_between_ask_and_write(self):
        real = self.srv.h_bank_put; before = open_(self.red)
        self.srv.h_bank_put = lambda c, m: (self.run_game(True), real(c, m)); r = await self.deposit(); self.assertEqual((r["state"], r["reason"]), ("failed", "game_running")); self.run_game(False)
        self.assertEqual((open_(self.red), self.rows()), (before, []))
        other = bytes(make_save([(mon(PIKA, 30), "ALICE", "SPARKY"), (mon(EEVEE, 10), "ALICE", "Fluffy")]))
        self.srv.h_bank_put = lambda c, m: (open(self.red, "wb").write(other), real(c, m)); r = await self.deposit(); self.assertEqual(r["reason"], "changed"); self.assertEqual((open_(self.red), self.rows()), (other, []))

    async def test_the_game_puts_the_old_save_back(self):
        """RetroArch writes its old memory over the save on exit: the guard puts the new save back, so there are not two of them"""
        before = open_(self.red); await self.deposit(); after = open_(self.red); open(self.red, "wb").write(before)
        await self.a.app.until("trade_reverted", 10); self.assertEqual(open_(self.red), after)

    async def test_backups_say_what_the_bank_moved_since(self):
        await self.deposit(); (id_,) = self.held(); await asyncio.sleep(1.1); await self.withdraw(id_)
        r = await self.ask({"t": "trade_backups", "v": "red"}, "trade_backups"); now = open_(self.red); got = {(x["party"], x["boxes"], x["bank"]) for x in r["items"]}
        self.assertEqual([x["bank"] for x in r["items"] if open_(self.a.root + "/Saves/Trade backups/" + x["f"]) == now], [""])                          # the newest save: nothing happened since
        self.assertEqual(got, {(2, 1, ""), (2, 0, "KADABRA came out of your bank"), (3, 0, "KADABRA went into your bank, KADABRA came out of your bank")})
        r = await self.ask({"t": "trade_backups", "v": "crystal"}, "trade_backups"); self.assertEqual(r["items"], [])

    async def test_sounds_and_list(self):
        r = await self.ask({"t": "bank_list", "from": 0}, "bank_list"); self.assertEqual((r["total"], r["max"], r["items"]), (0, 100, []))

    async def test_an_old_server_does_not_hang_the_app(self):
        await self.a.app.send({"t": "bank_nonsense"}); self.assertEqual((await self.a.app.until("bank_error", 5))["reason"], "unknown")


class Interrupted(BankBase):
    """kind = in: Kadabra goes from Red into the bank; out: it comes back"""
    async def prepare(self, kind):
        if kind == "out": await self.deposit(); (self.id,) = self.held(); os.path.exists(self.state() + ".before-trade") and os.remove(self.state() + ".before-trade")
        self.put_state()

    def msg(self, kind): return {"t": "bank_deposit", "v": "red", "w": "p", "b": 0, "i": 1} if kind == "in" else {"t": "bank_withdraw", "id": self.id, "v": "red", "dest": "party"}

    async def settled(self, kind, moved=None):
        await self.wait(lambda: not self.journal(), "the move is closed"); m, h = self.red_mons(), self.held()
        self.assertEqual(sorted(x for x in m if x != KADABRA), sorted([PIKA, EEVEE]))
        self.assertEqual(m.count(KADABRA) + len(self.rows()), 1, "in exactly one place"); self.assertEqual(len(self.rows()), len(h), "and usable")
        if moved is not None: self.assertEqual(len(h) == (1 if kind == "in" else 0), moved)
        did = len(h) == (1 if kind == "in" else 0); self.assertEqual(os.path.exists(self.state()), not did)              # the automatic state is set aside exactly when the save changed

    async def power_cut(self, kind, at):
        await self.prepare(kind); await self.restart_msgd(MIYCHAT_BANK_CRASH=at); await self.a.app.send(self.msg(kind))
        self.assertEqual(await asyncio.wait_for(self.a.proc.wait(), 15), 9, "msgd stopped at " + at)
        await self.restart_msgd(); await self.settled(kind, POINTS.index(at) >= POINTS.index("stored"))
        if len(self.held()): self.assertEqual((await self.withdraw(self.held()[0]))["state"], "written"); self.assertEqual(self.red_mons().count(KADABRA), 1)          # and it can be used


def _cut(kind, at):
    async def t(self): await self.power_cut(kind, at)
    return t


class TestPowerCutDeposit(Interrupted): pass
class TestPowerCutWithdraw(Interrupted): pass


for _at in POINTS:
    setattr(TestPowerCutDeposit, "test_power_cut_" + _at, _cut("in", _at)); setattr(TestPowerCutWithdraw, "test_power_cut_" + _at, _cut("out", _at))


class TestPlayedMeanwhile(Interrupted):
    """the power went, and the game was played before Miychat could look at the save again"""
    async def cut_and_play(self, kind, at, mons):
        await self.prepare(kind); await self.restart_msgd(MIYCHAT_BANK_CRASH=at); await self.a.app.send(self.msg(kind)); await asyncio.wait_for(self.a.proc.wait(), 15)
        open(self.red, "wb").write(bytes(make_save([(mon(sp, lv, *mv), "ALICE", nk) for sp, lv, mv, nk in mons]))); await self.restart_msgd(); await self.wait(lambda: not self.journal(), "closed")

    P, K, E = (PIKA, 31, (), "SPARKY"), (KADABRA, 39, ((93, 0, 0, 0),), "KADABRA"), (EEVEE, 10, (), "Fluffy")

    async def test_deposit_not_written(self): await self.cut_and_play("in", "journal", [self.P, self.K, self.E]); self.assertEqual(self.rows(), [])
    async def test_withdraw_unclear_is_usable_in_the_bank(self):
        await self.cut_and_play("out", "journal", [self.P]); await self.wait(lambda: self.held() == [self.id], "back in the bank at once")          # rather two than none
        self.assertEqual((await self.a.app.until("trade_note", 10))["kind"], "cut"); r = await self.withdraw(self.id); self.assertEqual(r["state"], "written"); self.assertEqual(self.held(), [])


class TestConnection(Interrupted):
    def drop(self):
        for c in list(self.srv.conns.get("alice", [])): c.close()

    async def cut(self, kind, name, before):
        """the connection drops at this message, before or after the server handled it"""
        await self.prepare(kind); real, seen = getattr(self.srv, name), []
        def h(conn, msg):
            if seen: return real(conn, msg)
            seen.append(1)
            if before: self.drop(); return
            real(type("Gone", (), {"user": conn.user, "send": lambda s, o: None})(), msg); self.drop()          # handled, but the answer never arrives
        setattr(self.srv, name, h); await self.a.app.send(self.msg(kind)); await self.wait(lambda: seen, name); await self.wait(lambda: self.srv.conns.get("alice"), "back online")
        await self.settled(kind, name == "h_bank_done")

    async def test_deposit_question_lost(self): await self.cut("in", "h_bank_put", True)
    async def test_deposit_answer_lost(self): await self.cut("in", "h_bank_put", False)
    async def test_deposit_report_lost(self): await self.cut("in", "h_bank_done", True)
    async def test_deposit_ack_lost(self): await self.cut("in", "h_bank_done", False)
    async def test_withdraw_question_lost(self): await self.cut("out", "h_bank_take", True)
    async def test_withdraw_answer_lost(self): await self.cut("out", "h_bank_take", False)
    async def test_withdraw_report_lost(self): await self.cut("out", "h_bank_done", True)
    async def test_withdraw_ack_lost(self): await self.cut("out", "h_bank_done", False)

    async def server_restart(self, kind, name):
        await self.prepare(kind); port, real, seen = self.srv.port, getattr(self.srv, name), []
        def h(conn, msg): real(type("Gone", (), {"user": conn.user, "send": lambda s, o: None})(), msg) if name != "h_bank_done" else None; seen.append(1)
        setattr(self.srv, name, h); await self.a.app.send(self.msg(kind)); await self.wait(lambda: seen, name); await self.srv.stop(); await asyncio.sleep(0.3)
        self.srv = Server(self.tmp.name + "/t.db", port=port, scrypt_n=2 ** 10, burst=50); await self.srv.start(); await self.wait(lambda: self.srv.conns.get("alice"), "back online")
        await self.settled(kind, name == "h_bank_done")

    async def test_server_restarts_in_a_deposit(self): await self.server_restart("in", "h_bank_put")
    async def test_server_restarts_before_the_deposit_report(self): await self.server_restart("in", "h_bank_done")
    async def test_server_restarts_in_a_withdrawal(self): await self.server_restart("out", "h_bank_take")
    async def test_server_restarts_before_the_withdrawal_report(self): await self.server_restart("out", "h_bank_done")

    async def test_another_account_on_this_miyoo_waits_its_turn(self):
        await self.prepare("in"); self.srv.h_bank_done = lambda c, m: None; await self.a.app.send(self.msg("in"))
        await self.wait(lambda: self.red_mons() == [PIKA, EEVEE], "written"); self.assertTrue(self.journal()[0].endswith("bank_move.alice"))
        self.assertEqual((await self.ask({"t": "bank_deposit", "v": "red", "w": "p", "b": 0, "i": 0}, "bank_error"))["reason"], "busy")          # one move at a time
        del self.srv.h_bank_done; await self.wait(lambda: self.held(), "reported again", 15); await self.settled("in", True)


if __name__ == "__main__":
    unittest.main()
