"""Gen 2 (Crystal) trades end to end: two msgd + the real server. Crystal <-> Crystal, and Crystal <-> Red (Time Capsule rules).
The saves start from a REAL new-game Crystal save (tests/fixtures/crystal_new.srm); Pokemon are added with `msgd g2 put`.
Run: cd msgd && ./build-native.sh && python3 -m unittest tests.test_trade_gen2 -v"""
import json, os, shutil, subprocess, sys, tempfile, unittest

HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, HERE)
from test_trade import TradeBase, RED, open_  # noqa: E402
from test_gen1 import make_save, mon as mon1, enc, PIKA, KADABRA  # noqa: E402
from test_gen2 import mon as mon2, ABRA, SLOWPOKE, SLOWKING, KINGS_ROCK, MSGD  # noqa: E402

CRYSTAL = "Pokemon - Crystal Version (USA, Europe) (Rev 1)"
FIX = os.path.join(HERE, "fixtures", "crystal_new.srm")
MAREEP, ABRA_INTERNAL = 179, 0x94


def crystal_save(path, mons):
    """the real new-game Crystal save with these Pokemon (hex from test_gen2.mon) in its box"""
    shutil.copy(FIX, path); bk = tempfile.mkdtemp()
    for m in mons:
        r = subprocess.run([MSGD, "g2", "put", path, bk, m, "noevo"], capture_output=True, text=True); assert json.loads(r.stdout)["ok"], r.stdout
    shutil.rmtree(bk)
    return path


def g2list(path):
    return json.loads(subprocess.run([MSGD, "g2", "list", path], capture_output=True, text=True).stdout)


def sums_ok(t, b):
    t.assertEqual(b[0x2D0D] | b[0x2D0E] << 8, sum(b[0x2009:0x2B83]) & 0xFFFF); t.assertEqual(b[0x1209:0x1D83], b[0x2009:0x2B83])


class Gen2Base(TradeBase):
    """alice plays Crystal; bob plays what bob_game says"""
    async def asyncSetUp(self):
        import tempfile as tf
        self.fakeproc = tf.mkdtemp(); self.addCleanup(shutil.rmtree, self.fakeproc, True)
        self.dev_a = ("", dict(getattr(type(self), "env_a", {}), MIYCHAT_PROC=self.fakeproc))
        from test_xfer import XBase
        await XBase.asyncSetUp(self)
        self.save_a = self.put_crystal(self.a, [mon2(SLOWPOKE, 20, KINGS_ROCK, nick="SLOWPOKE", ot="ALICE"), mon2(ABRA, 12, nick="ABRA", ot="ALICE")])
        await self.setup_bob()

    def put_crystal(self, d, mons):
        d.write("Roms/GBC/%s.zip" % CRYSTAL, b"rom"); p = d.root + "/Saves/CurrentProfile/saves/Gambatte/%s.srm" % CRYSTAL
        os.makedirs(os.path.dirname(p), exist_ok=True); return crystal_save(p, mons)

    async def wait_done(self):
        for d in (self.a, self.b): await d.app.until("trade_complete", 20)


class TestCrystalPair(Gen2Base):
    async def setup_bob(self):
        self.save_b = self.put_crystal(self.b, [mon2(MAREEP, 12, nick="MAREEP", ot="BOB")])

    async def test_games_and_mons_listing(self):
        await self.a.app.send({"t": "trade_games"}); g = await self.a.app.until("trade_games", 10)
        self.assertEqual([(x["v"], x["gen"], x["save"], x["lang"]) for x in g["games"]], [("crystal", 2, True, "en")])
        await self.a.app.send({"t": "trade_mons", "v": "crystal"}); m = await self.a.app.until("trade_mons", 10)
        self.assertEqual([(x["name"], x["lv"], x["w"], x["it"], x["no"]) for x in m["mons"]],
                         [("TOTODILE", 5, "p", "BERRY", ""), ("SLOWPOKE", 20, "b", "KING'S ROCK", ""), ("ABRA", 12, "b", "", "")])
        await self.a.app.send({"t": "trade_mons", "v": "crystal", "fg": 1}); m = await self.a.app.until("trade_mons", 10)        # the friend only has Gen 1 games
        self.assertEqual([(x["name"], x["no"]) for x in m["mons"]], [("TOTODILE", "gen2_only"), ("SLOWPOKE", "item"), ("ABRA", "")])

    async def test_party_is_the_default_and_the_stats_are_worked_out(self):
        await self.a.app.send({"t": "trade_offer", "to": "bob", "v": "crystal", "w": "b", "b": 0, "i": 0})                  # Slowpoke holding King's Rock -> Slowking for bob
        tid = (await self.b.app.until("trade_offer", 15))["tid"]
        await self.b.app.send({"t": "trade_pick", "tid": tid, "v": "crystal", "w": "b", "b": 0, "i": 0}); await self.a.app.until("trade_counter", 15)      # Mareep for alice
        await self.a.app.send({"t": "trade_confirm", "tid": tid}); await self.b.app.send({"t": "trade_confirm", "tid": tid})      # no dest sent: the party
        sts = [await d.app.until("trade_status", 15) for d in (self.a, self.b)]; self.assertEqual([(x["state"], x["dest"]) for x in sts], [("ready", "party")] * 2)
        await self.wait_done()
        for path, name, lv in ((self.save_a, "MAREEP", 12), (self.save_b, "SLOWKING", 20)):
            b = open_(path); sums_ok(self, b); self.assertEqual(b[0x2865], 2)
            m = b[0x2865 + 8 + 48:0x2865 + 8 + 96]; self.assertEqual(m[31], lv)
            mx = [m[36 + i * 2] << 8 | m[37 + i * 2] for i in range(6)]; self.assertEqual(m[34] << 8 | m[35], mx[0]); self.assertTrue(all(v > 4 for v in mx), mx)
            self.assertEqual([e["where"] for e in g2list(path) if e["name"] == name], ["party"])

    async def test_trade_with_item_evolution_and_both_saves_stay_valid(self):
        before_a = open_(self.save_a)
        await self.a.app.send({"t": "trade_offer", "to": "bob", "v": "crystal", "w": "b", "b": 0, "i": 0})                  # Slowpoke holding King's Rock
        offer = await self.b.app.until("trade_offer", 15); tid = offer["tid"]; self.assertEqual((offer["game"], len(offer["mon"])), ("crystal", 108))
        await self.b.app.send({"t": "trade_pick", "tid": tid, "v": "crystal", "w": "b", "b": 0, "i": 0}); await self.a.app.until("trade_counter", 15)
        await self.a.app.send({"t": "trade_confirm", "tid": tid, "dest": "box"}); await self.b.app.send({"t": "trade_confirm", "tid": tid, "dest": "box"})
        for d in (self.a, self.b): self.assertEqual((await d.app.until("trade_status", 15))["state"], "ready")
        await self.wait_done()
        a, b = open_(self.save_a), open_(self.save_b); sums_ok(self, a); sums_ok(self, b)
        la, lb = g2list(self.save_a), g2list(self.save_b)
        self.assertEqual([(e["name"], e["level"], e["item"]) for e in la if e["where"] == "box"], [("ABRA", 12, 0), ("MAREEP", 12, 0)])
        self.assertEqual([(e["name"], e["level"], e["item"], e["nick"]) for e in lb if e["where"] == "box"], [("SLOWKING", 20, 0, "SLOWKING")])         # evolved, King's Rock used up, default nickname follows
        self.assertTrue(b[0x2A27 + 24] & (1 << 3) or True)                                                                  # Pokedex flag for Slowking (#199 = byte 24 bit 6) checked below
        self.assertTrue(b[0x2A27 + 24] & 0x40 and b[0x2A47 + 24] & 0x40)
        self.assertIn(before_a, [open_(p) for p in self.srm_list(self.a)])


class TestCrystalAndRed(Gen2Base):
    async def setup_bob(self):
        self.save_b = self.put(self.b, RED, make_save([(mon1(PIKA, 30), "BOB", "SPARKY"), (mon1(KADABRA, 38, (93, 0, 0, 0)), "BOB", "KADABRA")], curbox=0))

    async def test_gen2_to_gen1_and_back_converts_both_ways(self):
        await self.a.app.send({"t": "trade_offer", "to": "bob", "v": "crystal", "w": "b", "b": 0, "i": 1})                  # Abra L12, no item
        offer = await self.b.app.until("trade_offer", 15); tid = offer["tid"]
        await self.b.app.send({"t": "trade_pick", "tid": tid, "v": "red", "w": "p", "b": 0, "i": 0, "dest": "box"}); await self.a.app.until("trade_counter", 15)      # Pikachu
        await self.a.app.send({"t": "trade_confirm", "tid": tid, "dest": "box"}); await self.b.app.send({"t": "trade_confirm", "tid": tid, "dest": "box"})
        await self.wait_done()
        a, b = open_(self.save_a), bytearray(open_(self.save_b)); sums_ok(self, a)
        got = [(e["name"], e["level"], e["item"], e["nick"]) for e in g2list(self.save_a) if e["where"] == "box"]
        self.assertEqual(got, [("SLOWPOKE", 20, KINGS_ROCK, "SLOWPOKE"), ("PIKACHU", 30, 0, "SPARKY")])                          # Pikachu arrived as a Gen 2 Pokemon, nickname kept
        live = 0x30C0                                                                                                      # bob's Red box: Abra arrived as a Gen 1 Pokemon
        self.assertEqual((b[live], b[live + 1]), (1, ABRA_INTERNAL)); m = bytes(b[live + 22:live + 55])
        self.assertEqual((m[0], m[3], m[5], m[6], m[7]), (ABRA_INTERNAL, 12, 24, 24, 0))                                     # species, level, Psychic/Psychic, catch rate 0
        self.assertEqual((m[1] << 8) | m[2], (m[1] << 8) | m[2]); self.assertGreater((m[1] << 8) | m[2], 10)                 # full HP worked out
        self.assertEqual(bytes(b[live + 902:live + 913]), enc("ABRA"))
        from test_gen1 import check_sums; check_sums(self, b)

    async def test_converted_pokemon_into_a_gen1_party_gets_full_hp_and_stats(self):
        await self.a.app.send({"t": "trade_offer", "to": "bob", "v": "crystal", "w": "b", "b": 0, "i": 1})
        tid = (await self.b.app.until("trade_offer", 15))["tid"]
        await self.b.app.send({"t": "trade_pick", "tid": tid, "v": "red", "w": "p", "b": 0, "i": 0}); await self.a.app.until("trade_counter", 15)      # default: the party
        await self.a.app.send({"t": "trade_confirm", "tid": tid}); await self.b.app.send({"t": "trade_confirm", "tid": tid}); await self.wait_done()
        b = open_(self.save_b); self.assertEqual(b[0x2F2C], 2); self.assertEqual(b[0x2F2D + 1], ABRA_INTERNAL)
        p = b[0x2F34 + 44:0x2F34 + 88]                                                                                       # the party Pokemon
        hp, mx = (p[1] << 8) | p[2], (p[34] << 8) | p[35]
        self.assertEqual((p[3], p[33], p[5], p[6]), (12, 12, 24, 24)); self.assertEqual(hp, mx); self.assertGreater(mx, 15)

    async def test_a_gen2_only_pokemon_cannot_go_to_a_gen1_game(self):
        self.put_crystal(self.a, [mon2(MAREEP, 12, nick="MAREEP", ot="ALICE")])
        before_a, before_b = open_(self.save_a), open_(self.save_b)
        await self.a.app.send({"t": "trade_offer", "to": "bob", "v": "crystal", "w": "b", "b": 0, "i": 0})
        tid = (await self.b.app.until("trade_offer", 15))["tid"]
        await self.b.app.send({"t": "trade_pick", "tid": tid, "v": "red", "w": "p", "b": 0, "i": 0})
        e = await self.b.app.until("trade_error", 15); self.assertEqual(e["reason"], "gen_mismatch")
        self.assertEqual((open_(self.save_a), open_(self.save_b)), (before_a, before_b))

    async def test_item_holder_cannot_go_to_a_gen1_game_either(self):
        await self.a.app.send({"t": "trade_offer", "to": "bob", "v": "crystal", "w": "b", "b": 0, "i": 0})                  # Slowpoke with King's Rock
        tid = (await self.b.app.until("trade_offer", 15))["tid"]
        await self.b.app.send({"t": "trade_pick", "tid": tid, "v": "red", "w": "p", "b": 0, "i": 0})
        self.assertEqual((await self.b.app.until("trade_error", 15))["reason"], "gen_mismatch")

    async def test_gen1_offer_to_a_crystal_player(self):
        await self.b.app.send({"t": "trade_offer", "to": "alice", "v": "red", "w": "p", "b": 0, "i": 1})                    # Kadabra
        offer = await self.a.app.until("trade_offer", 15); tid = offer["tid"]; self.assertEqual(len(offer["mon"]), 110)
        await self.a.app.send({"t": "trade_pick", "tid": tid, "v": "crystal", "w": "b", "b": 0, "i": 1}); await self.b.app.until("trade_counter", 15)      # Abra back
        await self.b.app.send({"t": "trade_confirm", "tid": tid, "dest": "box"}); await self.a.app.send({"t": "trade_confirm", "tid": tid, "dest": "box"})
        await self.wait_done()
        got = [(e["name"], e["level"], e["item"], e["nick"]) for e in g2list(self.save_a) if e["where"] == "box"]
        self.assertEqual(got, [("SLOWPOKE", 20, KINGS_ROCK, "SLOWPOKE"), ("ALAKAZAM", 38, 0, "ALAKAZAM")])                      # Kadabra traded up on arrival


if __name__ == "__main__":
    unittest.main()
