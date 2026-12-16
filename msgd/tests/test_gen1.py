"""Gen 1 save swap (msgd g1 ...): list / take / put on a synthetic Red/Blue save (built here, checksums computed independently).
Run: cd msgd && ./build-native.sh && python3 -m unittest tests.test_gen1 -v"""
import glob, json, os, shutil, subprocess, tempfile, unittest

HERE = os.path.dirname(os.path.abspath(__file__)); MSGD = os.path.join(HERE, "..", "msgd-native")
PIKA, KADABRA, ALAKAZAM, MACHOKE, GRAVELER, HAUNTER, EEVEE, MEW = 0x54, 0x26, 0x95, 0x29, 0x27, 0x93, 0x66, 0x15


def open_(p):
    with open(p, "rb") as f: return f.read()
def put_(p, b):
    with open(p, "wb") as f: f.write(b)


def cs(b, a, z): return (~sum(b[a:z])) & 255
def enc(s, n=11): return bytes((0x80 + ord(c) - 65) if c.isupper() else (0xA0 + ord(c) - 97) if c.islower() else 0x7F for c in s) + b"\x50" * (n - len(s))
def mon(species, level=20, moves=(33, 0, 0, 0)):
    m = bytearray(33); m[0] = species; m[1:3] = (0, 40); m[3] = level; m[5] = m[6] = 0x18
    m[8:12] = bytes(moves); m[12:14] = (0x12, 0x34); m[14:17] = (0, 1, 0); m[29:33] = bytes([20, 0, 0, 0]); return bytes(m)


def fix(b):
    for bank in (0x4000, 0x6000):
        for i in range(6): b[bank + 0x1A4D + i] = cs(b, bank + i * 0x462, bank + (i + 1) * 0x462)
        b[bank + 0x1A4C] = cs(b, bank, bank + 0x1A4C)
    b[0x3523] = cs(b, 0x2598, 0x3523)


def box(mons):
    d = bytearray(0x462); d[0] = len(mons); d[1:22] = b"\xff" * 21; d[682:1122] = b"\x50" * 440
    for i, (m, ot, nick) in enumerate(mons):
        d[1 + i] = m[0]; d[22 + i * 33:55 + i * 33] = m; d[682 + i * 11:693 + i * 11] = enc(ot); d[902 + i * 11:913 + i * 11] = enc(nick)
    return d


def make_save(party, curbox=0, boxes=None):
    b = bytearray(b"\x00" * 0x8000); b[0x2598:0x25A3] = enc("TESTER"); b[0x2605:0x2607] = (0x12, 0x34)
    b[0x2F2C] = len(party); b[0x2F2D:0x2F35] = b"\xff" * 8
    for i, (m, ot, nick) in enumerate(party):
        b[0x2F2D + i] = m[0]; b[0x2F34 + i * 44:0x2F34 + i * 44 + 33] = m; b[0x2F34 + i * 44 + 33] = m[3]; b[0x2F34 + i * 44 + 3] = 0              # the party copy keeps its level in the extra part (box level byte unused)
        b[0x303C + i * 11:0x303C + i * 11 + 11] = enc(ot); b[0x307E + i * 11:0x307E + i * 11 + 11] = enc(nick)
    b[0x284C] = 0x80 | curbox
    boxes = boxes or {}
    for n in range(12):
        d = box(boxes.get(n, []))
        base = 0x4000 if n < 6 else 0x6000
        b[base + (n % 6) * 0x462:base + (n % 6 + 1) * 0x462] = d
        if n == curbox: b[0x30C0:0x30C0 + 0x462] = d
    fix(b); return b


def run(*a):
    p = subprocess.run([MSGD, "g1", *a], capture_output=True, text=True, timeout=20)
    return p.returncode, (json.loads(p.stdout) if p.stdout.strip() else None)


def check_sums(t, b):
    t.assertEqual(b[0x3523], cs(b, 0x2598, 0x3523), "main checksum")
    for bank in (0x4000, 0x6000):
        t.assertEqual(b[bank + 0x1A4C], cs(b, bank, bank + 0x1A4C), "all-boxes checksum")
        for i in range(6): t.assertEqual(b[bank + 0x1A4D + i], cs(b, bank + i * 0x462, bank + (i + 1) * 0x462), "box checksum")


class Gen1(unittest.TestCase):
    def setUp(self):
        self.d = tempfile.mkdtemp(); self.bk = os.path.join(self.d, "Trade backups"); self.srm = os.path.join(self.d, "Pokemon - Red Version.srm")
        self.addCleanup(shutil.rmtree, self.d, True)

    def write(self, b): put_(self.srm, b)
    def read(self): return bytearray(open_(self.srm))

    def basic(self):
        return make_save([(mon(PIKA, 30), "TESTER", "SPARKY"), (mon(KADABRA, 38, (93, 0, 0, 0)), "TESTER", "KADABRA"), (mon(EEVEE, 10), "TESTER", "Fluffy")],
                         curbox=1, boxes={1: [(mon(MACHOKE, 33), "TESTER", "MACHOKE")], 4: [(mon(HAUNTER, 25), "OTHER", "Boo")]})

    def test_list_shows_party_and_boxes_in_the_live_box(self):
        self.write(self.basic()); rc, j = run("list", self.srm); self.assertEqual(rc, 0)
        self.assertEqual([(m["where"], m["name"], m["level"]) for m in j],
                         [("party", "PIKACHU", 30), ("party", "KADABRA", 38), ("party", "EEVEE", 10), ("box", "MACHOKE", 33), ("box", "HAUNTER", 25)])
        self.assertEqual([m["nick"] for m in j][2], "Fluffy"); self.assertEqual(j[3]["box"], 1); self.assertEqual(j[4]["box"], 4)

    def test_not_a_gen1_save(self):
        self.write(b"\xff" * 0x8000); rc, j = run("list", self.srm); self.assertEqual(rc, 2); self.assertFalse(j["ok"])
        bad = self.basic(); bad[0x2600] ^= 1; self.write(bad); self.assertEqual(run("list", self.srm)[0], 2)      # checksum
        self.write(self.basic()[:100]); self.assertEqual(run("list", self.srm)[0], 2)

    def test_take_backs_up_first_and_keeps_checksums(self):
        orig = self.basic(); self.write(orig)
        rc, j = run("take", self.srm, self.bk, "party", "1"); self.assertEqual((rc, j["ok"]), (0, True))
        b = self.read(); check_sums(self, b); self.assertEqual(b[0x2F2C], 2); self.assertEqual(b[0x2F2D:0x2F30], bytes([PIKA, EEVEE, 0xFF]))
        self.assertEqual(b[0x2F34 + 44 + 33], 10); self.assertEqual(b[0x2F34 + 44 + 4:0x2F34 + 44 + 33], mon(EEVEE, 10)[4:])   # Eevee moved up
        self.assertEqual(b[0x307E + 11:0x307E + 22], enc("Fluffy"))
        bk = glob.glob(self.bk + "/*.srm"); self.assertEqual(len(bk), 1); self.assertEqual(open_(bk[0]), bytes(orig))   # exact copy of the save before the change
        self.assertEqual(j["mon"][:2], "26"); self.assertEqual(j["mon"][6:8], "26")                          # species byte travels; level 38 = 0x26 is put in the box-format level byte

    def test_cannot_take_the_last_party_member_and_nothing_changes(self):
        s = make_save([(mon(PIKA), "T", "PIKA")]); self.write(s)
        rc, j = run("take", self.srm, self.bk, "party", "0"); self.assertEqual((rc, j["ok"]), (4, False)); self.assertEqual(self.read(), s)

    def test_take_from_the_live_box_updates_the_stored_copy_too(self):
        self.write(self.basic()); self.assertEqual(run("take", self.srm, self.bk, "box1", "0")[0], 0)
        b = self.read(); check_sums(self, b); self.assertEqual(b[0x30C0], 0); self.assertEqual(b[0x4000 + 0x462], 0)     # live copy and slot both empty

    def test_put_evolves_kadabra_renames_default_nick_and_marks_pokedex(self):
        src = self.basic(); self.write(src); rc, j = run("take", self.srm, self.bk, "party", "1"); hx = j["mon"]
        dst = os.path.join(self.d, "friend.srm"); put_(dst, make_save([(mon(PIKA), "F", "PIKA")], curbox=0)); before = open_(dst)
        rc, j = run("put", dst, self.bk, hx); self.assertEqual((rc, j["ok"], j["evolved"], j["species"]), (0, True, True, ALAKAZAM))
        b = bytearray(open_(dst)); check_sums(self, b)
        self.assertEqual((b[0x30C0], b[0x30C1], b[0x30C0 + 22]), (1, ALAKAZAM, ALAKAZAM)); self.assertEqual(b[0x30C0 + 902:0x30C0 + 913], enc("ALAKAZAM"))   # default nickname follows
        self.assertEqual(b[0x30C0 + 682:0x30C0 + 693], enc("TESTER"))                                       # original trainer kept
        self.assertTrue(b[0x25A3 + 64 // 8] & (1 << (64 % 8)) and b[0x25B6 + 64 // 8] & (1 << (64 % 8)))    # Dex #65 Alakazam owned+seen
        self.assertEqual(b[0x4000 + 0 * 0x462 + 0], 1)                                                      # also stored in its box slot
        self.assertEqual(len(glob.glob(self.bk + "/friend*.srm")), 1)
        self.assertEqual(open_(glob.glob(self.bk + "/friend*.srm")[0]), before)

    def test_custom_nickname_stays_and_non_evolvers_do_not_change(self):
        s = make_save([(mon(PIKA), "T", "PIKA"), (mon(GRAVELER, 30), "T", "Rocky"), (mon(EEVEE, 12), "T", "EEVEE")]); self.write(s)
        hx = run("take", self.srm, self.bk, "party", "1")[1]["mon"]; dst = os.path.join(self.d, "d.srm"); put_(dst, make_save([(mon(PIKA), "F", "PIKA")]))
        rc, j = run("put", dst, self.bk, hx); self.assertEqual(j["species"], 0x31)                         # Graveler -> Golem
        b = open_(dst); self.assertEqual(b[0x30C0 + 902:0x30C0 + 913], enc("Rocky"))
        hx = run("take", self.srm, self.bk, "party", "1")[1]["mon"]; rc, j = run("put", dst, self.bk, hx); self.assertEqual((j["species"], j["evolved"]), (EEVEE, False))

    def test_full_box_goes_to_the_next_box_and_all_full_is_refused(self):
        full = [(mon(PIKA), "T", "P%d" % i) for i in range(20)]
        s = make_save([(mon(PIKA), "T", "PIKA")], curbox=0, boxes={0: full}); self.write(s)
        hx = ("%02x" % EEVEE) + mon(EEVEE).hex()[2:] + enc("T").hex() + enc("EEVEE").hex()
        rc, j = run("put", self.srm, self.bk, hx); self.assertEqual((rc, j["box"]), (0, 1)); b = self.read(); check_sums(self, b); self.assertEqual(b[0x4000 + 0x462], 1)
        s = make_save([(mon(PIKA), "T", "PIKA")], curbox=0, boxes={n: full for n in range(12)}); self.write(s)
        rc, j = run("put", self.srm, self.bk, hx); self.assertEqual((rc, j["ok"]), (4, False)); self.assertEqual(self.read(), s)

    def test_damaged_or_odd_pokemon_is_refused(self):
        self.write(self.basic()); before = self.read()
        good = mon(EEVEE).hex() + enc("T").hex() + enc("EEVEE").hex()
        for bad in (good[:-2], "00" + good[2:], good[:6] + "ff" + good[8:], good[:6] + "00" + good[8:],        # short / species 0 / level 255 / level 0
                    good[:66] + "41" * 11 + good[88:], good[:88] + "12" + "50" * 10,                          # OT of plain bytes / nickname with control chars
                    good[:16] + "ff" + good[18:], "zz" + good[2:]):                                          # move 255 / not hex
            rc, j = run("put", self.srm, self.bk, bad); self.assertNotEqual(rc, 0, bad); self.assertEqual(self.read(), before)
        self.assertFalse(os.path.isdir(self.bk) and glob.glob(self.bk + "/*"))                              # refused before any backup was needed

    def test_old_bytes_after_the_name_end_mark_are_cleaned(self):
        self.write(self.basic()); good = mon(EEVEE).hex() + enc("T").hex() + "91a8afafaba450808b8b50"            # real saves leave old letters after the 0x50
        rc, j = run("put", self.srm, self.bk, good); self.assertEqual(rc, 0); b = self.read()
        self.assertEqual(b[0x30C0 + 902 + 1 * 11:0x30C0 + 902 + 2 * 11], enc("Ripple"))

    def test_no_backup_means_no_change(self):
        s = self.basic(); self.write(s); put_(self.bk, b"a file where the folder should be")      # backup dir cannot be made
        rc, j = run("take", self.srm, self.bk, "party", "1"); self.assertEqual((rc, j["err"]), (3, "backup failed")); self.assertEqual(self.read(), s)
        good = mon(EEVEE).hex() + enc("T").hex() + enc("EEVEE").hex(); rc, j = run("put", self.srm, self.bk, good); self.assertEqual(rc, 3); self.assertEqual(self.read(), s)

    def test_same_second_backups_do_not_overwrite_each_other_and_old_ones_are_pruned(self):
        self.write(self.basic())
        for i in range(45):
            good = mon(EEVEE).hex() + enc("T").hex() + enc("EEVEE").hex(); self.assertEqual(run("put", self.srm, self.bk, good)[0] in (0, 4), True)
            if i == 3: self.assertGreaterEqual(len(glob.glob(self.bk + "/*.srm")), 4)
        self.assertEqual(len(glob.glob(self.bk + "/*.srm")), 20)                                        # only the newest 20 are kept

    def test_find_uses_the_valid_newest_save_from_any_core_folder(self):
        sv = os.path.join(self.d, "saves"); game = "Pokemon - Red Version (USA, Europe)"
        for core, data, age in (("Gambatte", make_save([(mon(PIKA), "T", "A")]), 100), ("mGBA", b"\xff" * 0x8000, 0), ("TGB Dual", make_save([(mon(EEVEE), "T", "B")]), 50), ("gpSP", b"\x00" * 100, 0)):
            os.makedirs(os.path.join(sv, core)); p = os.path.join(sv, core, game + ".srm"); put_(p, data); t = 2000000000 - age; os.utime(p, (t, t))
        rc, j = run("find", sv, game); self.assertEqual((rc, j["ok"]), (0, True)); self.assertTrue(j["path"].endswith("/TGB Dual/" + game + ".srm"))       # newer valid one; the 0xff and short files are skipped
        rc, j = run("find", sv, "Pokemon - Blue Version"); self.assertFalse(j["ok"])

    def test_games_lists_only_red_blue_yellow_roms_with_their_save(self):
        sv = os.path.join(self.d, "saves"); roms = os.path.join(self.d, "Roms")
        for n in ("GB", "GBC"): os.makedirs(os.path.join(roms, n))
        for f in ("GB/Pokemon - Red Version (USA, Europe).zip", "GB/Pokemon - Blue Version (USA, Europe).gb", "GB/Pokemon Pinball (USA).zip", "GBC/Pokemon - Gold Version (USA).zip", "GB/Tetris (World).zip", "GB/Pokemon - Yellow Version (USA).zip"):
            put_(os.path.join(roms, f), b"x")
        os.makedirs(os.path.join(sv, "Gambatte")); put_(os.path.join(sv, "Gambatte", "Pokemon - Red Version (USA, Europe).srm"), make_save([(mon(PIKA), "T", "A")]))
        rc, j = run("games", sv, roms); got = {g["game"]: g["save"] for g in j}
        self.assertEqual(sorted(got), ["Pokemon - Blue Version (USA, Europe)", "Pokemon - Red Version (USA, Europe)", "Pokemon - Yellow Version (USA)"])
        self.assertTrue(got["Pokemon - Red Version (USA, Europe)"].endswith("Gambatte/Pokemon - Red Version (USA, Europe).srm")); self.assertIsNone(got["Pokemon - Blue Version (USA, Europe)"])

    def test_the_real_save_when_given(self):
        p = os.environ.get("G1_REAL_SAVE")
        if not p: self.skipTest("set G1_REAL_SAVE to a real Gen 1 .srm (a copy is used)")
        shutil.copy(p, self.srm); rc, j = run("list", self.srm); self.assertEqual(rc, 0); self.assertGreaterEqual(len(j), 1)
        hx = run("take", self.srm, self.bk, "party", "5")[1]["mon"]; check_sums(self, self.read())
        self.assertEqual(run("put", self.srm, self.bk, hx)[0], 0); check_sums(self, self.read())


if __name__ == "__main__": unittest.main()
