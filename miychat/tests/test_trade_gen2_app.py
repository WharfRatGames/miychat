"""Gen 2 trade through the real app (headless, scripted buttons) + real msgd on both ends + real server.
crumbo (the app) plays Pokemon Crystal on a real new-game save; bob (a real msgd) plays Blue, so only Gen 1 compatible Pokemon can go.
Run: see test_app.py (needs build/miychat-native and ../msgd/msgd-native)."""
import asyncio, os, re, sys, unittest

HERE = os.path.dirname(os.path.abspath(__file__)); ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE); sys.path.insert(0, os.path.join(ROOT, "..", "msgd", "tests"))
from test_app import LOGIN  # noqa: E402
import test_files_app as TF  # noqa: E402
from test_gen1 import make_save, mon as mon1, check_sums, open_, PIKA  # noqa: E402
from test_gen2 import mon as mon2, ABRA, SLOWPOKE, KINGS_ROCK  # noqa: E402
from test_trade_gen2 import crystal_save, g2list, sums_ok, CRYSTAL  # noqa: E402

BLUE = "Pokemon - Blue Version (USA, Europe)"


class TradeGen2App(TF.TestFilesApp):
    async def asyncSetUp(self):
        await super().asyncSetUp()
        self.write(self.root + "/Roms/GBC/%s.zip" % CRYSTAL, b"rom"); p = self.root + "/Saves/CurrentProfile/saves/Gambatte/%s.srm" % CRYSTAL; os.makedirs(os.path.dirname(p), exist_ok=True)
        self.save_c = crystal_save(p, [mon2(SLOWPOKE, 20, KINGS_ROCK, nick="SLOWPOKE", ot="CRUMBO"), mon2(ABRA, 12, nick="ABRA", ot="CRUMBO")])
        self.write(self.broot + "/Roms/GB/%s.zip" % BLUE, b"rom"); sb = self.broot + "/Saves/CurrentProfile/saves/Gambatte/%s.srm" % BLUE
        self.write(sb, bytes(make_save([(mon1(PIKA, 31), "BOB", "PIKA"), (mon1(0x54, 5), "BOB", "SPARE")], curbox=2))); self.save_b = sb
        await self.bob.send({"t": "trade_games"}); await self.bob.until("trade_games", 10); await asyncio.sleep(0.5)          # bob's msgd tells the server which generations his ROMs are (a ROM added after start-up is noticed here)

    async def crumbo_online(self):
        for _ in range(300):
            if len(self.srv.conns.get("crumbo", [])) >= 2: return
            await asyncio.sleep(0.1)
        self.fail("the app never logged in")

    async def test_crystal_to_a_gen1_friend_greys_out_what_cannot_go_and_the_trade_works(self):
        async def bob_answers():
            await self.crumbo_online()
            off = await self.bob.until("trade_offer", 30)
            self.assertEqual((off["from"], off["game"], len(off["mon"]), off["mon"][:2]), ("crumbo", "crystal", 108, "3f"))            # Abra, a Gen 2 Pokemon
            await self.bob.send({"t": "trade_pick", "tid": off["tid"], "v": "blue", "w": "p", "b": 0, "i": 0, "dest": "box"})
            await self.bob.until("trade_review", 15); await self.bob.send({"t": "trade_confirm", "tid": off["tid"]})
        async def bob_done():
            await self.bob.until("trade_complete", 40)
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
wait 800
shot gen2_games
key down
key a
expect screen trade_notice
key down
key a
expect screen trade_mons
wait 1000
shot gen2_mons
key a
expect screen trade_msg
shot gen2_cannot
key a
expect screen trade_mons
wait 1000
key down
key a
expect screen trade_msg
key a
wait 1000
key down
key down
key a
expect screen trade_review
shot gen2_review
key a
sync answered
expect screen trade_agree
wait 300
shot gen2_agree
key a
expect screen trade_status
sync done
expect screen trade_anim
shot gen2_anim_start
wait 6300
shot gen2_anim_party
wait 5700
shot gen2_anim_end
"""
        rc, out, err = await self.run_app(script, [("answered", bob_answers), ("done", bob_done)], timeout=120)
        if rc: print("MSGD LOG", open(self.dir + "/msgd.log").read()[-1500:] if os.path.exists(self.dir + "/msgd.log") else "none", file=sys.stderr)
        self.assertEqual(rc, 0, err + out)
        a = open_(self.save_c); sums_ok(self, a)
        self.assertEqual([(e["name"], e["level"], e["item"]) for e in g2list(self.save_c) if e["where"] == "box"], [("SLOWPOKE", 20, KINGS_ROCK)])
        self.assertEqual([(e["name"], e["level"]) for e in g2list(self.save_c) if e["where"] == "party"], [("TOTODILE", 5), ("PIKACHU", 31)])          # the default: the party
        b = bytearray(open_(self.save_b)); check_sums(self, b); self.assertEqual((b[0x30C0], b[0x30C1]), (1, 0x94))              # Abra arrived in bob's box as a Gen 1 Pokemon (Abra = 0x94)

    async def test_gen2_names_in_the_app_match_msgd(self):
        g1 = open(os.path.join(ROOT, "..", "msgd", "src", "gen1.h")).read(); g2 = open(os.path.join(ROOT, "..", "msgd", "src", "gen2.h")).read(); n = open(os.path.join(ROOT, "src", "g2names.h")).read()
        q = lambda s, rx: re.findall(r'"([^"]*)"', re.search(rx, s, re.S).group(1))
        self.assertEqual(q(g1, r"g1_dex\[151\] = \{(.*?)\};") + q(g2, r"g2_extra\[100\] = \{(.*?)\};"), q(n, r"g2n_names\[251\] = \{(.*?)\};"))
        self.assertEqual(q(g2, r"g2_items\[190\] = \{(.*?)\};"), q(n, r"g2n_items\[190\] = \{(.*?)\};"))


for _n in dir(TF.TestFilesApp):
    if _n.startswith("test_") and _n not in TradeGen2App.__dict__: setattr(TradeGen2App, _n, None)

if __name__ == "__main__":
    unittest.main()
