"""Trades to and from the bank through the real app (headless, scripted buttons) + real msgd on both ends + real server.
Run: see test_app.py (needs build/miychat-native and ../msgd/msgd-native)."""
import asyncio, os, sys, time, unittest

HERE = os.path.dirname(os.path.abspath(__file__)); ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE); sys.path.insert(0, os.path.join(ROOT, "..", "msgd", "tests"))
from test_app import LOGIN  # noqa: E402
import test_trade_app as TA  # noqa: E402
import monlog  # noqa: E402
from test_gen1 import make_save, mon, enc, open_, KADABRA, PIKA, EEVEE  # noqa: E402

hexmon = lambda sp, lv, nick, ot="CRUMBO": bytes(mon(sp, lv) if sp != KADABRA else mon(sp, lv, (93, 0, 0, 0))).hex() + enc(ot).hex() + enc(nick).hex()
SLOW = "4f52" + "21000000" + "1234" + "000100" + "00" * 10 + "1818" + "14000000" + "46" + "0000" + "00" + "14"          # Slowpoke holding a King's Rock
SLOW = SLOW.ljust(64, "0")[:64] + enc("CRUMBO").hex() + enc("SLOWPOKE").hex()
GAMES = LOGIN + "expect nf 1\nkey x\nexpect screen fmenu\nkey down\nkey down\nkey down\nkey down\nkey a\nexpect screen trade_games\nwait 700\n"
OFFER = GAMES + "shot bt_games\nkey a\nexpect screen bank_pick\nwait 500\nshot bt_pick\nkey a\nexpect screen trade_review\nshot bt_offer\nkey a\n"


class BankTradeApp(TA.TradeApp):
    async def asyncSetUp(self):
        await super().asyncSetUp()
        self.srv.bank_add("crumbo", "a" * 16, {"mon": hexmon(KADABRA, 38, "KADABRA"), "game": "red", "lang": "en"}, "held")
        self.srv.bank_add("crumbo", "c" * 16, {"mon": hexmon(EEVEE, 12, "Socks"), "game": "red", "lang": "en"}, "held")

    def bank(self, u): return sorted(int(m[:2], 16) for m, in self.srv.db.execute("SELECT mon FROM bank WHERE user=? AND state='held'", (u,)))
    async def go(self, script, steps=(), timeout=80):
        rc, out, err = await self.run_app(script, list(steps), timeout=timeout)
        if rc and os.path.exists(self.dir + "/msgd.log"): print(open(self.dir + "/msgd.log").read()[-1500:], file=sys.stderr)
        self.assertEqual(rc, 0, err + out)

    def answers(self, confirm=True, **pick):
        async def run():
            await self.crumbo_online(); off = await self.bob.until("trade_offer", 30); self.off = off
            await self.bob.send(dict({"t": "trade_pick", "tid": off["tid"], "v": "blue", "w": "p", "b": 0, "i": 1}, **pick)); await self.bob.until("trade_review", 15)
            if confirm: await self.bob.send({"t": "trade_confirm", "tid": off["tid"]})
        return run
    async def done(self): await self.bob.until("trade_complete", 40)

    async def test_bank_to_bank_with_the_scene(self):
        before = open_(self.save_c)
        await self.go(OFFER + "sync ans\nexpect screen trade_agree\nwait 400\nshot bt_agree_bank\nkey a\nwait 300\nexpect screen trade_anim\nshot bt_scene_out\nwait 1700\nshot bt_scene_mid\nwait 6800\nshot bt_scene_in\nwait 5500\nshot bt_x\nexpect screen trade_status\nshot bt_done_bank\nkey a\n",
                      [("ans", self.answers())])
        self.assertEqual((self.bank("crumbo"), open_(self.save_c)), (sorted([EEVEE, 0x31]), before)); self.assertEqual((self.off["src"], self.off["mon"][:2]), ("bank", "26"))

    async def test_from_the_bank_into_a_game_with_the_place_list(self):
        await self.go(OFFER + "sync ans\nexpect screen trade_agree\nwait 500\nkey y\nexpect screen trade_where\nwait 300\nshot bt_where\nkey down\nshot bt_where_game\nkey right\nkey a\nexpect screen trade_agree\nshot bt_agree_game\nkey a\nexpect screen trade_save\nshot bt_notice\nkey down\nkey a\n"
                      "wait 1200\nexpect screen trade_anim\nwait 13000\nshot bt_x\nexpect screen trade_status\nshot bt_done_game\nkey a\n", [("ans", self.answers())])
        b = open_(self.save_c); self.assertEqual((b[0x2F2C], b[0x30C0], b[0x30C1]), (3, 1, 0x31)); self.assertEqual(self.bank("crumbo"), [EEVEE])

    async def test_from_a_game_into_the_bank(self):
        await self.go(GAMES + "key down\nkey a\nexpect screen trade_notice\nkey down\nkey a\nexpect screen trade_mons\nwait 700\nkey down\nkey a\nexpect screen trade_review\nkey a\nsync ans\nexpect screen trade_agree\nwait 500\nshot bt_agree_plain\nkey y\nexpect screen trade_where\nwait 300\nshot bt_where_from_game\n"
                      "key up\nkey a\nexpect screen trade_agree\nkey a\nwait 1200\nexpect screen trade_anim\nwait 13000\nshot bt_x\nexpect screen trade_status\nshot bt_done_save_bank\n", [("ans", self.answers())])
        b = open_(self.save_c); self.assertEqual((b[0x2F2C], b[0x30C0]), (2, 0)); self.assertEqual(self.bank("crumbo"), sorted([KADABRA, EEVEE, 0x31]))

    async def test_a_full_party_goes_to_the_box_and_a_full_bank_says_so(self):
        for k in range(98): self.srv.bank_add("crumbo", "%016x" % k, {"mon": hexmon(PIKA, 5, "PIKACHU"), "game": "red", "lang": "en"}, "held")
        self.write(self.save_c, bytes(make_save([(mon(KADABRA, 38, (93, 0, 0, 0)), "CRUMBO", "KADABRA")] + [(mon(PIKA, 10 + k), "CRUMBO", "P%d" % k) for k in range(5)])))
        await self.go(GAMES + "key down\nkey a\nexpect screen trade_notice\nkey down\nkey a\nexpect screen trade_mons\nwait 700\nkey a\nexpect screen trade_review\nkey a\nsync ans\nexpect screen trade_agree\nwait 500\nkey y\nexpect screen trade_where\nkey up\nkey a\nexpect screen trade_where\nwait 300\nshot bt_where_full\nkey b\nexpect screen trade_agree\n", [("ans", self.answers(False))])
        await self.bob.send({"t": "trade_cancel", "tid": self.off["tid"]})

    async def test_an_offered_one_is_locked_and_can_be_taken_back(self):
        await self.go(OFFER + "wait 600\nexpect screen trade_status\nkey a\nexpect screen friends\nkey down\nkey down\nkey down\nkey right\nkey right\nkey a\nexpect screen profile\nkey left\nkey a\nexpect screen bank\nwait 500\nshot bt_bank_locked\nkey a\nexpect screen bank_trade\nshot bt_locked\nkey a\nexpect screen bank\nkey a\nkey down\nkey a\nexpect screen bank\nwait 500\nshot bt_free\nkey a\nexpect screen bank_games\n")
        self.assertEqual(self.bank("crumbo"), sorted([KADABRA, EEVEE]))

    async def test_answering_an_offer_from_the_bank(self):
        async def offer(): await self.crumbo_online(); await self.bob.send({"t": "trade_offer", "to": "crumbo", "v": "blue", "w": "p", "b": 0, "i": 1}); self.tid = (await self.bob.until("trade_offered", 30))["tid"]
        async def yes(): await self.bob.until("trade_counter", 30); await self.bob.send({"t": "trade_confirm", "tid": self.tid})
        self.srv.db.execute("DELETE FROM bank"); self.srv.bank_add("crumbo", "b" * 16, {"mon": SLOW, "game": "crystal", "lang": "en"}, "held"); self.srv.bank_add("crumbo", "c" * 16, {"mon": hexmon(EEVEE, 12, "Socks"), "game": "red", "lang": "en"}, "held")
        await self.go(LOGIN + "expect nf 1\nsync offered\nexpect screen trade_in\nkey a\nexpect screen trade_games\nwait 700\nkey a\nexpect screen bank_pick\nwait 400\nkey a\nexpect screen trade_msg\nshot bt_nofit\nkey a\nexpect screen bank_pick\nkey right\nkey a\nexpect screen trade_review\nshot bt_give_back\nkey a\nsync yes\nexpect screen trade_agree\nwait 300\nkey a\nwait 500\nexpect screen trade_anim\n",
                      [("offered", offer), ("yes", yes)])
        await self.bob.until("trade_complete", 20); self.assertIn(0x31, self.bank("crumbo")); b = open_(self.save_b); self.assertIn(EEVEE, list(b[0x2F2D:0x2F2D + b[0x2F2C]]))

    async def test_a_friend_with_an_older_miychat(self):
        self.srv.trade_capable = lambda user, need=1: need < 4
        await self.go(OFFER + "wait 500\nexpect screen trade_msg\nshot bt_old_friend\n"); self.assertEqual(self.bank("crumbo"), sorted([KADABRA, EEVEE]))


class RevertApp(BankTradeApp):
    """The owner reverts a move from the dashboard: the player's screens"""
    def start(self, kind):
        async def run():
            await self.crumbo_online(); await asyncio.sleep(.5); id_ = self.srv.db.execute("SELECT id FROM mon_log WHERE kind=? AND state='done' ORDER BY id DESC", (kind,)).fetchone()[0]; monlog.start(self.srv.db, id_); self.srv.run_admin_cmds()
        return run
    def state(self, kind): return self.srv.db.execute("SELECT state FROM mon_log WHERE kind=? ORDER BY id LIMIT 1", (kind,)).fetchone()[0]
    YES = "expect screen trade_undo\nwait 300\nshot rv_%s\nkey a\nwait 200\nshot rv_notice\nkey down\nkey a\n"
    def logged(self, kind, bid, mon_, **kw):
        self.srv.ml_bank(kind, "crumbo", bid, {"mon": mon_, "game": "red", "lang": "en"}, "red", "made by the test", "done")

    async def test_a_deposit_is_undone(self):
        self.logged("deposit", "a" * 16, hexmon(KADABRA, 38, "KADABRA"))
        await self.go(LOGIN + "expect nf 1\nsync ask\n" + self.YES % "deposit" + "wait 2500\nshot rv_done\nkey a\nexpect screen friends\n", [("ask", self.start("deposit"))])
        self.assertEqual((self.state("deposit"), self.bank("crumbo")), ("reverted", [EEVEE])); self.assertEqual(open_(self.save_c)[0x2F2C], 4)

    async def test_a_withdrawal_is_undone_later(self):
        self.logged("withdraw", "e" * 16, hexmon(KADABRA, 30, "KADABRA"))          # it is in the save, grown to 38
        await self.go(LOGIN + "expect nf 1\nsync ask\nexpect screen trade_undo\nwait 300\nshot rv_withdraw\nkey b\nexpect screen friends\n", [("ask", self.start("withdraw"))]); self.assertEqual(self.state("withdraw"), "done")
        await self.go("wait 1500\n" + self.YES % "again" + "wait 2500\nshot rv_done2\nkey a\n"); self.assertEqual((self.state("withdraw"), self.bank("crumbo")), ("reverted", sorted([KADABRA, KADABRA, EEVEE])))

    async def test_a_game_that_is_open_says_why(self):
        self.logged("withdraw", "e" * 16, hexmon(PIKA, 30, "SPARKY").replace(hexmon(PIKA, 30, "SPARKY")[24:28], "beef", 1))          # not in the save: the app asks about that first
        await self.go(LOGIN + "expect nf 1\nwait 1500\nexpect screen trade_note\nkey b\nsync ask\n" + self.YES % "x" + "wait 800\nshot rv_not\nkey a\nexpect screen friends\n", [("ask", self.start("withdraw"))]); self.assertEqual(self.state("withdraw"), "done")

    async def test_a_trade_is_undone_with_the_scene(self):
        before = open_(self.save_c)
        async def swap():
            await self.crumbo_online(); await self.bob.send({"t": "trade_offer", "to": "crumbo", "v": "blue", "w": "p", "b": 0, "i": 1}); self.tid = (await self.bob.until("trade_offered", 30))["tid"]
        async def yes(): await self.bob.until("trade_counter", 30); await self.bob.send({"t": "trade_confirm", "tid": self.tid}); await self.bob.until("trade_complete", 30)
        async def ask():
            await self.start("trade")(); q = await self.bob.until("trade_revert", 20); await self.bob.send({"t": "trade_revert_ok", "tid": q["tid"]})
        await self.go(LOGIN + "expect nf 1\nsync offered\nexpect screen trade_in\nkey a\nexpect screen trade_games\nwait 700\nkey down\nkey a\nexpect screen trade_notice\nkey down\nkey a\nexpect screen trade_mons\nwait 700\nkey down\nkey a\nexpect screen trade_review\nkey a\nwait 400\nexpect screen trade_agree\nkey a\nsync yes\n"
                      "wait 14500\nshot rv_0\nexpect screen trade_status\nkey a\nsync ask\n" + self.YES % "trade" + "wait 1500\nshot rv_scene\nexpect screen trade_anim\nwait 8500\nshot rv_scene2\nwait 700\nexpect screen trade_status\nshot rv_trade_done\nkey a\n", [("offered", swap), ("yes", yes), ("ask", ask)])
        self.assertEqual(self.state("trade"), "reverted"); b = open_(self.save_c); self.assertEqual((sorted(b[0x2F2D:0x2F30]), b[0x30C0]), (sorted(before[0x2F2D:0x2F30]), 0)); self.assertIn(0x27, list(open_(self.save_b)[0x2F2D:0x2F2F]))


for _n in dir(BankTradeApp):
    if _n.startswith("test_") and _n not in RevertApp.__dict__: setattr(RevertApp, _n, None)
for _n in dir(TA.TradeApp):
    if _n.startswith("test_") and _n not in BankTradeApp.__dict__: setattr(BankTradeApp, _n, None)

if __name__ == "__main__":
    unittest.main()
