"""Pokemon trade through the real app (headless, scripted buttons) + real msgd on both ends + real server, synthetic Gen 1 saves.
Run: see test_app.py (needs build/miychat-native and ../msgd/msgd-native)."""
import asyncio, os, sys, unittest

HERE = os.path.dirname(os.path.abspath(__file__)); ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE); sys.path.insert(0, os.path.join(ROOT, "..", "msgd", "tests"))
from test_app import LOGIN  # noqa: E402
import test_files_app as TF  # noqa: E402
from test_gen1 import make_save, mon, enc, check_sums, open_, KADABRA, PIKA, EEVEE  # noqa: E402

RED, BLUE = "Pokemon - Red Version (USA, Europe)", "Pokemon - Blue Version (USA, Europe)"
GRAVELER = 0x27


class TradeApp(TF.TestFilesApp):                       # crumbo (the app) is friends with bob (a real msgd + FakeApp)
    async def asyncSetUp(self):
        await super().asyncSetUp()
        self.save_c = self.put(self.root, RED, make_save([(mon(PIKA, 30), "CRUMBO", "SPARKY"), (mon(KADABRA, 38, (93, 0, 0, 0)), "CRUMBO", "KADABRA"), (mon(EEVEE, 10), "CRUMBO", "Fluffy")]))
        self.save_b = self.put(self.broot, BLUE, make_save([(mon(PIKA, 31), "BOB", "PIKA"), (mon(GRAVELER, 33), "BOB", "Rocky")], curbox=2))

    def put(self, root, game, data):
        self.write(root + "/Roms/GB/%s.zip" % game, b"rom"); p = root + "/Saves/CurrentProfile/saves/Gambatte/%s.srm" % game; self.write(p, bytes(data)); return p

    async def crumbo_online(self):
        for _ in range(300):
            if len(self.srv.conns.get("crumbo", [])) >= 2: return
            await asyncio.sleep(0.1)
        self.fail("the app never logged in")

    OPEN_TRADE = LOGIN + """
expect nf 1
key x
expect screen fmenu
key down
key down
key down
key down
shot profile_trade
key a
expect screen trade_games
wait 600
shot trade_games
key down
key a
expect screen trade_notice
shot trade_notice
key a
expect screen trade_games
key a
expect screen trade_notice
key down
key a
expect screen trade_mons
wait 800
shot trade_mons
"""

    async def test_offering_a_pokemon_and_finishing_the_trade(self):
        before_c, before_b = open_(self.save_c), open_(self.save_b)
        async def bob_answers():
          try:
            await self.crumbo_online()
            off = await self.bob.until("trade_offer", 30); self.assertEqual((off["from"], off["game"], off["mon"][:2]), ("crumbo", "red", "26"))      # Kadabra
            await self.bob.send({"t": "trade_pick", "tid": off["tid"], "v": "blue", "w": "p", "b": 0, "i": 1})
            await self.bob.until("trade_review", 15); await self.bob.send({"t": "trade_confirm", "tid": off["tid"]})           # bob's own final confirm
          except BaseException as e:
            print("DRIVER FAILED", repr(e), file=sys.stderr); raise
        async def bob_done():
            await self.bob.until("trade_complete", 40)
        script = self.OPEN_TRADE + """
key down
key a
expect screen trade_review
shot trade_review
key a
sync answered
expect screen trade_agree
wait 300
shot trade_agree
key right
shot trade_agree_box
key a
expect screen trade_status
sync done
expect screen trade_anim
shot anim_start
wait 500
shot anim_charge
wait 1900
shot anim_beam
wait 1500
shot anim_cross
wait 3000
shot anim_reveal
wait 2000
shot anim_evolve
wait 2400
shot anim_box
wait 6100
shot anim_end
expect screen trade_status
shot trade_done
key a
expect screen friends
"""
        rc, out, err = await self.run_app(script, [("answered", bob_answers), ("done", bob_done)], timeout=90)
        if rc: print("MSGD LOG", open(self.dir + "/msgd.log").read()[-1500:] if os.path.exists(self.dir + "/msgd.log") else "none", file=sys.stderr)
        self.assertEqual(rc, 0, err + out)
        a, b = bytearray(open_(self.save_c)), bytearray(open_(self.save_b)); check_sums(self, a); check_sums(self, b)
        self.assertEqual(a[0x2F2C], 2); self.assertEqual((a[0x30C0], a[0x30C1]), (1, 0x31))                    # crumbo: Graveler arrived, now a Golem, in a box; Kadabra gone
        self.assertEqual((b[0x2F2C], b[0x2F2D + 1]), (2, 0x95))                                        # bob (no choice sent): Alakazam in the party
        bk = os.listdir(self.root + "/Saves/Trade backups"); self.assertTrue(any(open_(self.root + "/Saves/Trade backups/" + f) == before_c for f in bk))

    async def test_an_offer_from_a_friend_is_answered_from_the_incoming_screen(self):
        async def bob_offers():
            await self.crumbo_online()
            await self.bob.send({"t": "trade_offer", "to": "crumbo", "v": "blue", "w": "p", "b": 0, "i": 1})            # bob offers his Graveler
            self.tid = (await self.bob.until("trade_offered", 30))["tid"]
        async def bob_confirms():
            await self.bob.until("trade_counter", 30); await self.bob.send({"t": "trade_confirm", "tid": self.tid})            # bob confirms first; crumbo's own confirm screen follows
        script = LOGIN + """
expect nf 1
sync offered
expect screen trade_in
wait 300
shot trade_in
key a
expect screen trade_games
wait 600
key down
key a
expect screen trade_notice
key down
key a
expect screen trade_mons
wait 800
key down
key a
expect screen trade_review
shot trade_give_back
key a
expect screen trade_status
shot trade_waiting
sync confirmed
expect screen trade_agree
wait 300
shot trade_agree_answerer
key a
wait 1500
expect screen trade_anim
shot trade_after
"""
        rc, out, err = await self.run_app(script, [("offered", bob_offers), ("confirmed", bob_confirms)], timeout=90)
        self.assertEqual(rc, 0, err + out)
        a, b = bytearray(open_(self.save_c)), bytearray(open_(self.save_b)); check_sums(self, a); check_sums(self, b)
        self.assertEqual((a[0x2F2C], a[0x2F2D + 2]), (3, 0x31))                                                   # crumbo got bob's Graveler (as Golem) in the party: the default
        self.assertEqual((b[0x2F2C], b[0x2F2D + 1]), (2, 0x95))                                                   # bob (no choice sent) got crumbo's Kadabra (as Alakazam) in the party too

    async def test_a_reverted_trade_that_was_put_back_tells_the_player(self):
        script = LOGIN + """
expect nf 1
event {"t":"trade_reverted","auto_state":1}
expect screen trade_msg
shot trade_reverted
key a
expect screen friends
"""
        rc, out, err = await self.run_app(script, [], timeout=60)
        self.assertEqual(rc, 0, err + out)

    async def test_ok_on_offer_sent_keeps_the_offer_open(self):
        async def bob_waits():
            await self.crumbo_online(); await self.bob.until("trade_offer", 30)
        script = self.OPEN_TRADE + "key a\nexpect screen trade_review\nkey a\nexpect screen trade_status\nsync offered\nkey a\nexpect screen friends\nwait 1500\n"
        rc, out, err = await self.run_app(script, [("offered", bob_waits)], timeout=60)
        self.assertEqual(rc, 0, err + out)
        self.assertEqual(self.srv.db.execute("SELECT state FROM trades").fetchone()[0], "offered")          # pressing OK did not cancel it

    async def test_confirming_an_old_offer_and_restoring_after_it_both_warn(self):
        """the offer went out in an earlier session: "save in the game first" comes back before the final confirm; and a backup from before the trade says what restoring it can do"""
        rc, out, err = await self.run_app(self.OPEN_TRADE + "key down\nkey a\nexpect screen trade_review\nkey a\nexpect screen trade_status\nkey a\nexpect screen friends\n", timeout=60); self.assertEqual(rc, 0, err + out)
        off = await self.bob.until("trade_offer", 30); await self.bob.send({"t": "trade_pick", "tid": off["tid"], "v": "blue", "w": "p", "b": 0, "i": 1})
        await self.bob.until("trade_review", 15); await self.bob.send({"t": "trade_confirm", "tid": off["tid"]}); before = open_(self.save_c)
        async def unchanged(): self.assertEqual(open_(self.save_c), before)
        async def bob_done(): await self.bob.until("trade_complete", 40)
        self.write(self.root + "/Saves/Trade backups/%s - 20261216-054000.srm" % RED, before)
        rc, out, err = await self.run_app("""
expect screen trade_agree
key a
expect screen trade_save
shot trade_save
key a
expect screen trade_agree
key a
expect screen trade_save
sync unchanged
key down
key a
sync done
wait 300
shot old_anim
wait 16500
shot old_x
expect screen trade_status
key a
expect screen friends
key x
expect screen fmenu
key down
key down
key down
key down
key a
expect screen trade_games
wait 600
key down
key x
expect screen trade_backups
wait 800
key up
key a
expect screen trade_restore
shot trade_restore_warn
key a
expect screen trade_backups
""", [("unchanged", unchanged), ("done", bob_done)], timeout=60)
        self.assertEqual(rc, 0, err + out); self.assertNotEqual(open_(self.save_c), before)

    async def test_restore_a_backup_from_the_games_screen(self):
        old = make_save([(mon(PIKA, 30), "CRUMBO", "SPARKY")]); self.write(self.root + "/Saves/Trade backups/%s - 20261216-054000.srm" % RED, bytes(old))
        self.write(self.root + "/Saves/Trade backups/%s - 20261216-054100.srm" % RED, b"\xff" * 100)                 # a damaged one is listed but cannot be picked
        script = LOGIN + """
expect nf 1
key x
expect screen fmenu
key down
key down
key down
key down
key a
expect screen trade_games
wait 600
key down
key x
expect screen trade_backups
wait 800
shot backups
key a
expect screen trade_backups
key down
key a
expect screen trade_restore
shot restore_confirm
key a
wait 1000
expect screen trade_msg
shot restore_done
"""
        rc, out, err = await self.run_app(script, timeout=60)
        self.assertEqual(rc, 0, err + out)
        self.assertEqual(open_(self.save_c), bytes(old))
        self.assertTrue(any(open_(self.root + "/Saves/Trade backups/" + f) == bytes(make_save([(mon(PIKA, 30), "CRUMBO", "SPARKY"), (mon(KADABRA, 38, (93, 0, 0, 0)), "CRUMBO", "KADABRA"), (mon(EEVEE, 10), "CRUMBO", "Fluffy")])) for f in os.listdir(self.root + "/Saves/Trade backups")))   # the replaced save was kept

    async def test_a_decline_tells_the_friend(self):
        async def bob_offers():
            await self.crumbo_online()
            await self.bob.send({"t": "trade_offer", "to": "crumbo", "v": "blue", "w": "p", "b": 0, "i": 1}); self.tid = (await self.bob.until("trade_offered", 30))["tid"]
        async def bob_sees():
            m = await self.bob.until("trade_cancelled", 30); self.assertEqual(m["by"], "crumbo")
        script = LOGIN + "expect nf 1\nsync offered\nexpect screen trade_in\nkey b\nsync cancelled\nexpect screen friends\n"
        rc, out, err = await self.run_app(script, [("offered", bob_offers), ("cancelled", bob_sees)], timeout=60)
        self.assertEqual(rc, 0, err + out)
        self.assertEqual(open_(self.save_c), open_(self.save_c)); self.assertFalse(os.path.exists(self.root + "/Saves/Trade backups"))      # nothing was touched, nothing backed up

    async def test_game_names_in_the_app_match_msgd(self):
        import re
        g = open(os.path.join(ROOT, "..", "msgd", "src", "gen1.h")).read(); n = open(os.path.join(ROOT, "src", "g1names.h")).read()
        pick = lambda s, key: re.search(key + r"\[0xBF\] = \{(.*?)\};", s, re.S).group(1)
        self.assertEqual(re.findall(r'"([^"]*)"', pick(g, "g1_names")), re.findall(r'"([^"]*)"', pick(n, "g1n_names")))


for _n in dir(TF.TestFilesApp):                       # only the trade tests run here, not the file-sharing ones this class inherits its set-up from
    if _n.startswith("test_") and _n not in TradeApp.__dict__: setattr(TradeApp, _n, None)


if __name__ == "__main__":
    unittest.main()
