"""Gen 2 (Crystal) save swap (msgd g2 ...) on a REAL new-game Crystal save made on a Miyoo (tests/fixtures/crystal_new.srm).
Checksums are computed here independently of the C code.
Run: cd msgd && ./build-native.sh && python3 -m unittest tests.test_gen2 -v"""
import json, os, shutil, subprocess, tempfile, unittest

HERE = os.path.dirname(os.path.abspath(__file__)); MSGD = os.path.join(HERE, "..", "msgd-native")
FIX = os.path.join(HERE, "fixtures", "crystal_new.srm")
KADABRA, ABRA, ONIX, STEELIX, SLOWPOKE, SLOWKING, POLIWHIRL, POLITOED, SEADRA, KINGDRA, PORYGON, PORYGON2 = 64, 63, 95, 208, 79, 199, 61, 186, 117, 230, 137, 233
ALAKAZAM, KINGS_ROCK, METAL_COAT, DRAGON_SCALE, UP_GRADE, FLOWER_MAIL = 65, 0x52, 0x8F, 0x97, 0xAC, 0x9E


def enc(s, n=11): return bytes((0x80 + ord(c) - 65) if c.isupper() else (0xA0 + ord(c) - 97) for c in s) + b"\x50" * (n - len(s))
def mon(species, level=20, item=0, moves=(33, 0, 0, 0), ot="BOB", nick=None):
    m = bytearray(32); m[0] = species; m[1] = item; m[2:6] = bytes(moves); m[6:8] = (0x12, 0x34); m[8:11] = (0, 0x10, 0); m[21:23] = (0xAB, 0xCD); m[23] = 35; m[27] = 70; m[31] = level
    return bytes(m).hex() + enc(ot).hex() + enc(nick or "X").hex()


def total(b): return sum(b[0x2009:0x2B83]) & 0xFFFF


class T(unittest.TestCase):
    def setUp(self):
        self.d = tempfile.mkdtemp(); self.srm = os.path.join(self.d, "c.srm"); self.bk = os.path.join(self.d, "bk"); os.makedirs(self.bk)
        shutil.copy(FIX, self.srm)
    def tearDown(self): shutil.rmtree(self.d)
    def run_(self, *a):
        p = subprocess.run([MSGD, "g2", a[0], self.srm, *a[1:]], capture_output=True, text=True); return p.returncode, json.loads(p.stdout) if p.stdout.strip() else None
    def save(self):
        with open(self.srm, "rb") as f: return f.read()
    def sums_ok(self, b):
        self.assertEqual(len(b), 0x8000); self.assertEqual(b[0x2D0D] | b[0x2D0E] << 8, total(b)); self.assertEqual(b[0x1F0D] | b[0x1F0E] << 8, total(b))
        self.assertEqual(b[0x1209:0x1D83], b[0x2009:0x2B83])

    def test_real_save_lists_the_starter(self):
        rc, l = self.run_("list"); self.assertEqual(rc, 0)
        self.assertEqual([(e["where"], e["species"], e["name"], e["level"], e["item"]) for e in l], [("party", 158, "TOTODILE", 5, 173)])
        self.sums_ok(self.save())

    def test_not_a_crystal_save(self):
        open(self.srm, "wb").write(b"\0" * 0x8000); rc, o = self.run_("list"); self.assertEqual(rc, 2)
        b = bytearray(open(FIX, "rb").read()); b[0x2100] ^= 1; open(self.srm, "wb").write(b); self.assertEqual(self.run_("list")[0], 2)    # checksum no longer matches

    def test_put_into_box_keeps_every_checksum_and_marks_the_dex(self):
        rc, o = self.run_("put", self.bk, mon(ABRA, 12, nick="ABRA")); self.assertEqual((rc, o["ok"], o["box"], o["evolved"]), (0, True, 0, 0))
        b = self.save(); self.sums_ok(b)
        self.assertEqual(b[0x2D10], 1); self.assertEqual(b[0x2D11], ABRA); self.assertEqual(b[0x2D12], 0xFF)         # the live box
        self.assertEqual(b[0x4000], 1)                                                                              # and its stored copy
        self.assertTrue(b[0x2A27 + 7] & 0x40 and b[0x2A47 + 7] & 0x40)                                              # Abra = #63 -> byte 7, bit 6
        rc, l = self.run_("list"); self.assertEqual([(e["where"], e["name"], e["level"]) for e in l], [("party", "TOTODILE", 5), ("box", "ABRA", 12)])
        self.assertEqual(len(os.listdir(self.bk)), 1)

    def test_take_from_box_and_party_rules(self):
        self.run_("put", self.bk, mon(ABRA, 12))
        rc, o = self.run_("take", self.bk, "box0", "0"); self.assertEqual((rc, o["ok"]), (0, True)); self.assertEqual(o["mon"][:2], "3f")
        b = self.save(); self.sums_ok(b); self.assertEqual(b[0x2D10], 0)
        rc, o = self.run_("take", self.bk, "party", "0"); self.assertEqual(rc, 4)                                  # the last party Pokemon stays

    def test_trade_evolutions(self):
        for sp, item, to, kept in [(KADABRA, 0, ALAKAZAM, 0), (ONIX, METAL_COAT, STEELIX, 0), (SLOWPOKE, KINGS_ROCK, SLOWKING, 0), (POLIWHIRL, KINGS_ROCK, POLITOED, 0),
                                   (SEADRA, DRAGON_SCALE, KINGDRA, 0), (PORYGON, UP_GRADE, PORYGON2, 0), (ONIX, 0, ONIX, 0), (KADABRA, KINGS_ROCK, ALAKAZAM, KINGS_ROCK)]:
            shutil.copy(FIX, self.srm)
            rc, o = self.run_("put", self.bk, mon(sp, 30, item)); self.assertEqual((rc, o["species"]), (0, to), (sp, item))
            b = self.save(); self.sums_ok(b); self.assertEqual(b[0x2D11], to); self.assertEqual(b[0x2D10 + 22 + 1], kept)   # the evolution item is used up; other items stay

    def test_default_nickname_follows_the_evolution(self):
        self.run_("put", self.bk, mon(KADABRA, 30, nick="KADABRA")); b = self.save()
        self.assertEqual(b[0x2D10 + 882:0x2D10 + 893], enc("ALAKAZAM"))
        shutil.copy(FIX, self.srm); self.run_("put", self.bk, mon(KADABRA, 30, nick="SPOON")); self.assertEqual(self.save()[0x2D10 + 882:0x2D10 + 893], enc("SPOON"))

    def test_bad_offers_are_refused(self):
        for bad in (mon(0), mon(252), mon(ABRA, 1), mon(ABRA, 101), mon(ABRA, 20, FLOWER_MAIL), mon(ABRA, 20, moves=(0, 0, 0, 0)), mon(ABRA, 20, moves=(252, 0, 0, 0)), "zz", mon(ABRA)[:-2]):
            rc, o = self.run_("put", self.bk, bad); self.assertEqual(rc, 4, bad)
        self.assertEqual(self.save(), open(FIX, "rb").read())

    def test_boxes_full(self):
        for i in range(14 * 20):
            rc, o = self.run_("put", self.bk, mon(ABRA, 5 + i % 90)); self.assertEqual(rc, 0, i)
        rc, o = self.run_("put", self.bk, mon(ABRA)); self.assertEqual((rc, o["err"]), (4, "boxes full")); self.sums_ok(self.save())


class Gold(T):
    """The same checks on a real new-game Gold save (Silver has this layout). Different offsets, and the backup copy is left alone."""
    def setUp(self):
        self.d = tempfile.mkdtemp(); self.srm = os.path.join(self.d, "g.srm"); self.bk = os.path.join(self.d, "bk"); os.makedirs(self.bk)
        shutil.copy(os.path.join(HERE, "fixtures", "gold_new.srm"), self.srm)
    def sums_ok(self, b):
        self.assertEqual(len(b), 0x8000); self.assertEqual(b[0x2D69] | b[0x2D6A] << 8, sum(b[0x2009:0x2D69]) & 0xFFFF); self.assertEqual(b[0x2D6B], 0x7F)
        orig = open(os.path.join(HERE, "fixtures", "gold_new.srm"), "rb").read(); self.assertEqual(b[0x0800:0x2000], orig[0x0800:0x2000])      # backup area untouched
    def test_real_save_lists_the_starter(self):
        rc, l = self.run_("list"); self.assertEqual(rc, 0)
        self.assertEqual([(e["where"], e["species"], e["name"], e["level"], e["item"]) for e in l], [("party", 152, "CHIKORITA", 5, 173)])
    def test_put_into_box_keeps_every_checksum_and_marks_the_dex(self):
        rc, o = self.run_("put", self.bk, mon(ABRA, 12, nick="ABRA")); self.assertEqual((rc, o["ok"], o["box"]), (0, True, 0))
        b = self.save(); self.sums_ok(b)
        self.assertEqual((b[0x2D6C], b[0x2D6D]), (1, ABRA)); self.assertTrue(b[0x2A4C + 7] & 0x40 and b[0x2A6C + 7] & 0x40)
        rc, l = self.run_("list"); self.assertEqual([(e["where"], e["name"]) for e in l], [("party", "CHIKORITA"), ("box", "ABRA")])
    def test_take_from_box_and_party_rules(self):
        self.run_("put", self.bk, mon(ABRA, 12)); rc, o = self.run_("take", self.bk, "box0", "0"); self.assertEqual((rc, o["ok"]), (0, True)); self.sums_ok(self.save())
        self.assertEqual(self.run_("take", self.bk, "party", "0")[0], 4)
    def test_trade_evolutions(self):
        rc, o = self.run_("put", self.bk, mon(ONIX, 30, METAL_COAT)); self.assertEqual((rc, o["species"]), (0, STEELIX)); b = self.save(); self.sums_ok(b); self.assertEqual(b[0x2D6C + 22 + 1], 0)
    test_default_nickname_follows_the_evolution = test_bad_offers_are_refused = test_trade_evolutions_crystal_only = None      # Crystal-offset checks, covered above
    def test_not_a_gold_save(self):
        b = bytearray(open(self.srm, "rb").read()); b[0x2100] ^= 1; open(self.srm, "wb").write(b); self.assertEqual(self.run_("list")[0], 2)


class Silver(Gold):
    """A real new-game Silver save (made on a Miyoo): same layout as Gold, checked on the real file."""
    FIXTURE = "silver_new.srm"
    def setUp(self):
        self.d = tempfile.mkdtemp(); self.srm = os.path.join(self.d, "s.srm"); self.bk = os.path.join(self.d, "bk"); os.makedirs(self.bk)
        shutil.copy(os.path.join(HERE, "fixtures", "silver_new.srm"), self.srm)
    def sums_ok(self, b):
        self.assertEqual(b[0x2D69] | b[0x2D6A] << 8, sum(b[0x2009:0x2D69]) & 0xFFFF); self.assertEqual((b[0x2008], b[0x2D6B]), (0x63, 0x7F))
    def test_real_save_lists_the_starter(self):
        rc, l = self.run_("list"); self.assertEqual(rc, 0)
        self.assertEqual([(e["where"], e["species"], e["name"], e["level"], e["item"]) for e in l], [("party", 155, "CYNDAQUIL", 5, 173)])
    def test_put_into_box_keeps_every_checksum_and_marks_the_dex(self):
        rc, o = self.run_("put", self.bk, mon(ABRA, 12, nick="ABRA")); self.assertEqual((rc, o["box"]), (0, 0)); self.sums_ok(self.save())
        rc, l = self.run_("list"); self.assertEqual([(e["where"], e["name"]) for e in l], [("party", "CYNDAQUIL"), ("box", "ABRA")])


class PartyArrival(unittest.TestCase):
    """Gen 2 Pokemon can land in the party: stats worked out (checked against what the real games stored), full HP, dex marked, party full -> box."""
    LAY = {"crystal_new.srm": (0x2865, 0x2D0D, 0x2B83, 0x2A27), "gold_new.srm": (0x288A, 0x2D69, 0x2D69, 0x2A4C), "silver_new.srm": (0x288A, 0x2D69, 0x2D69, 0x2A4C)}
    def run_(self, srm, *a):
        p = subprocess.run([MSGD, "g2", a[0], srm, *a[1:]], capture_output=True, text=True); return p.returncode, json.loads(p.stdout)
    def real_mon(self, fixture):                                                     # the starter the real game made: hex of 32 bytes + OT + nick, and its stored stats
        b = open(os.path.join(HERE, "fixtures", fixture), "rb").read(); pa = self.LAY[fixture][0]
        hx = (b[pa + 8:pa + 40] + b[pa + 8 + 288:pa + 8 + 288 + 11] + b[pa + 8 + 288 + 66:pa + 8 + 288 + 66 + 11]).hex()
        return hx, b[pa + 8 + 32:pa + 8 + 48]
    def test_stats_match_the_real_games_in_all_three(self):
        for fx in self.LAY:
            hx, real = self.real_mon(fx)
            for tgt in self.LAY:                                                     # into every game's save, not just its own
                d = tempfile.mkdtemp(); srm = os.path.join(d, "x.srm"); bk = os.path.join(d, "bk"); os.makedirs(bk); shutil.copy(os.path.join(HERE, "fixtures", tgt), srm)
                rc, o = self.run_(srm, "put", bk, hx, "party", "noevo"); self.assertEqual((rc, o["party"], o["box"]), (0, 1, -1), (fx, tgt))
                pa, ck, z, dex = self.LAY[tgt]; b = open(srm, "rb").read(); self.assertEqual(b[pa], 2)
                m = b[pa + 8 + 48:pa + 8 + 96]
                self.assertEqual(m[34:36], m[36:38]); self.assertEqual((m[32], m[33]), (0, 0))      # full HP, no status
                self.assertEqual(bytes(m[36:48]), bytes(real[4:16]), (fx, tgt))             # MaxHP, Atk, Def, Spd, SpA, SpD as the real game stored them
                self.assertEqual(b[ck] | b[ck + 1] << 8, sum(b[0x2009:z]) & 0xFFFF)
                rc, l = self.run_(srm, "list"); self.assertEqual([e["where"] for e in l], ["party", "party"])
                shutil.rmtree(d)
    def test_party_full_goes_to_a_box_and_stats_grow_with_level(self):
        d = tempfile.mkdtemp(); srm = os.path.join(d, "x.srm"); bk = os.path.join(d, "bk"); os.makedirs(bk); shutil.copy(os.path.join(HERE, "fixtures", "crystal_new.srm"), srm)
        for i in range(5):
            rc, o = self.run_(srm, "put", bk, mon(ABRA, 10 + i * 20), "party", "noevo"); self.assertEqual((rc, o["party"]), (0, 1))
        b = open(srm, "rb").read(); self.assertEqual(b[0x2865], 6)
        hp = [b[0x2865 + 8 + i * 48 + 36] << 8 | b[0x2865 + 8 + i * 48 + 37] for i in range(1, 6)]; self.assertEqual(hp, sorted(hp)); self.assertTrue(hp[0] < hp[-1])
        rc, o = self.run_(srm, "put", bk, mon(ABRA, 30), "party", "noevo"); self.assertEqual((rc, o["party"], o["box"]), (0, 0, 0))
        self.assertEqual(open(srm, "rb").read()[0x2865], 6)
        shutil.rmtree(d)


class BoxInUse(unittest.TestCase):
    """The box in use is wCurBox (Crystal 0x2700, Gold 0x2724): Pokemon go there first, listing and taking use it."""
    def run_(self, srm, bk, *a):
        p = subprocess.run([MSGD, "g2", a[0], srm, *a[1:]], capture_output=True, text=True); return p.returncode, json.loads(p.stdout)
    def test_both_games(self):
        for fixture, curbox, live in (("crystal_new.srm", 0x2700, 0x2D10), ("gold_new.srm", 0x2724, 0x2D6C), ("silver_new.srm", 0x2724, 0x2D6C)):
            d = tempfile.mkdtemp(); srm = os.path.join(d, "x.srm"); bk = os.path.join(d, "bk"); os.makedirs(bk)
            b = bytearray(open(os.path.join(HERE, "fixtures", fixture), "rb").read()); b[curbox] = 2          # box 3 in use
            b[0x4000 + 2 * 0x450:0x4000 + 3 * 0x450] = b[live:live + 0x450]                                  # its stored copy matches the live one
            ck = 0x2D0D if fixture.startswith("crystal") else 0x2D69; z = 0x2B83 if fixture.startswith("crystal") else 0x2D69
            b[ck:ck + 2] = (sum(b[0x2009:z]) & 0xFFFF).to_bytes(2, "little")
            if fixture.startswith("crystal"): b[0x1209:0x1209 + 0xB7A] = b[0x2009:0x2009 + 0xB7A]; b[0x1F0D:0x1F0F] = b[ck:ck + 2]
            open(srm, "wb").write(b)
            rc, o = self.run_(srm, bk, "put", bk, mon(ABRA, 12)); self.assertEqual((rc, o["box"]), (0, 2), fixture)
            b2 = open(srm, "rb").read(); self.assertEqual((b2[live], b2[live + 1]), (1, ABRA)); self.assertEqual(b2[0x4000 + 2 * 0x450], 1)
            rc, l = self.run_(srm, bk, "list"); self.assertEqual([(e["where"], e["box"]) for e in l if e["where"] == "box"], [("box", 2)])
            shutil.rmtree(d)


if __name__ == "__main__": unittest.main()
