"""zip_test.py <zip_test program>: .zips made here, picked, and what comes out compared (zip_test.sh)"""
import os, struct, subprocess, sys, tempfile, zipfile, random, shutil
B = sys.argv[1]; D = tempfile.mkdtemp(); R = D + "/Unzipped"; bad = 0
rnd = random.Random(1)
def body(n, seed): r = random.Random(seed); return bytes(r.choice(b"\0\0\0AB\xff") for _ in range(n))
def mk(name, files, how=zipfile.ZIP_DEFLATED, d=D):
    os.makedirs(d, exist_ok=True)
    with zipfile.ZipFile(d + "/" + name, "w", how) as z:
        for f, b in files: z.writestr(f, b)
    return d + "/" + name
def pick(z, slot=1, limit=0):
    p = subprocess.run([B, "open", R, str(limit), str(slot), z], capture_output=True, text=True, timeout=30)
    if p.returncode: print(p.stderr[-1500:]); return ["crash", "", "", ""]
    return p.stdout.rstrip("\n").split("|")
def ls(d): return sorted(f for f in os.listdir(R + "/" + d) if f != "Unzipped by AmiC64.txt")
def rd(f): return open(R + "/" + f, "rb").read()
def eq(what, got, want):
    global bad
    ok = got == want; bad += not ok
    print(("ok   " if ok else "BAD  ") + what + ("" if ok else ": %r, not %r" % (got, want)))
a, b, c, d = (body(174848, i) for i in range(4))
z = mk("Lykia (2023).zip", [("readme.txt", b"hi"), ("LYKIA.D64", a)])
eq("one disk", pick(z), ["1", "Lykia (2023)/LYKIA.D64", "Lykia (2023)", ""]); eq("its bytes", rd("Lykia (2023)/LYKIA.D64") == a, True)
open(R + "/Lykia (2023)/LYKIA.D64", "wb").write(b); pick(z); eq("a game's save in it stays", rd("Lykia (2023)/LYKIA.D64") == b, True)
z = mk("Lykia (2023).zip", [("LYKIA.D64", c)], d=D + "/other")
eq("another .zip of that name: its own drawer", pick(z)[1], "Lykia (2023) 2/LYKIA.D64"); eq("its bytes", rd("Lykia (2023) 2/LYKIA.D64") == c, True)
eq("and the same one again", pick(z)[1], "Lykia (2023) 2/LYKIA.D64")
z = mk("stored.zip", [("x/y/g.g64", a)], zipfile.ZIP_STORED); eq("stored, in drawers", pick(z)[1], "stored/g.g64"); eq("its bytes", rd("stored/g.g64") == a, True)
z = mk("Set.zip", [("Game Side B.d64", b), ("Game Side A.d64", a), ("Game Side A.g64", c)])
eq("two sides: A goes in, .d64 before .g64", pick(z)[1:2] + [ls("Set")], ["Set/Game Side A.d64", ["Game Side A.d64", "Game Side A.g64", "Game Side B.d64"]])
z = mk("Same.zip", [("Disk 2/GAME.D64", b), ("Disk 1/GAME.D64", a), ("Disk 10/GAME.D64", c)])
eq("the same name in three drawers", [pick(z)[1], ls("Same")], ["Same/Disk 1 GAME.D64", ["Disk 1 GAME.D64", "Disk 10 GAME.D64", "Disk 2 GAME.D64"]])
z = mk("Both.zip", [("g.crt", a), ("g.d64", b), ("g.prg", c[:2000]), ("g.tap", d)])
eq("the slot's kind", [pick(z, s)[1] for s in range(4)], ["Both/g.crt", "Both/g.d64", "Both/g.prg", "Both/g.tap"])
z = mk("Tape.zip", [("g.tap", d)]); eq("a tape picked as a disk", pick(z)[1], "Tape/g.tap")
S = D + "/sib"
for i, x in ((1, a), (2, b), (3, c)): mk("Demo (Disk %d).zip" % i, [("DEMO.D64", x)], d=S)
mk("Demo (Disk 1) old.zip", [("OLD.D64", d)], d=S)
r = pick(S + "/Demo (Disk 2).zip"); eq("a .zip for each disk, the second picked", [r[1], r[2], ls("Demo (Disk 1)")], ["Demo (Disk 1)/Demo (Disk 2).D64", "Demo (Disk 1)", ["Demo (Disk %d).D64" % i for i in (1, 2, 3)]])
eq("the first picked", pick(S + "/Demo (Disk 1).zip")[1], "Demo (Disk 1)/Demo (Disk 1).D64"); eq("each its own disk", [rd("Demo (Disk 1)/Demo (Disk %d).D64" % i) for i in (1, 2, 3)] == [a, b, c], True)
L = "A Very Long Name Of A Demo By Some Group (2019)(Group)"
z = mk(L + ".zip", [(L + "(Disk %d of 3).d64" % i, x) for i, x in ((1, a), (2, b), (3, c))])
r = pick(z, 1, 30); q = os.path.dirname(r[1])
eq("30 character names", [os.path.basename(r[1]), ls(q), len(q) <= 30], ["A Very Long Name (Disk 1).d64", ["A Very Long Name (Disk %d).d64" % i for i in (1, 2, 3)], True])
eq("in order", [rd(q + "/A Very Long Name (Disk %d).d64" % i) for i in (1, 2, 3)] == [a, b, c], True)
z = mk("Many.zip", [("Game %02d %s.d64" % (i, n), a[:1000 + i]) for i, n in enumerate("alpha bravo carol delta early foxes gamma hotel india julia kilos limas mikes novem oscar papas quebe romeo".split())])
r = pick(z); eq("18 different disks: only the first", [r[1], len(ls("Many")), r[3]], ["Many/Game 00 alpha.d64", 1, "Game 00 alpha.d64 is in. For the zip's other 17 files, unpack it."])
z = mk("Few.zip", [("Alpha.d64", a[:999]), ("Bravo.d64", b[:999])]); r = pick(z); eq("two games", [r[1], len(ls("Few")), r[3]], ["Few/Alpha.d64", 2, "Alpha.d64 is in. The zip's other file is in Unzipped."])
z = mk("Evil.zip", [("../../out.d64", a[:500]), ("C:\\x\\y:z?.prg", b[:50])]); eq("a path out of the drawer", [pick(z)[1], os.path.exists(D + "/out.d64")], ["Evil/out.d64", False])
eq("a : in the name", pick(z, 2)[1], "Evil/y_z_.prg")
z = mk("Mac.zip", [("__MACOSX/._g.d64", b"x"), ("g.d64", a)]); eq("a Mac's .zip", pick(z)[1:], ["Mac/g.d64", "Mac", ""])
z = mk("Docs.zip", [("readme.txt", b"x"), ("pic.d64.png", b"y")]); eq("no game in it", pick(z)[3], "No C64 disk, tape, cartridge or program in Docs.zip.")
z = mk("Empty.zip", []); eq("empty", pick(z)[3], "No C64 disk, tape, cartridge or program in Empty.zip.")
open(D + "/No.zip", "wb").write(a); eq("not a .zip", pick(D + "/No.zip")[3], "No.zip is damaged, or not really a .zip.")
eq("not there", pick(D + "/Gone.zip")[3], "Can't read Gone.zip.")
z = mk("Lzma.zip", [("g.d64", a)], zipfile.ZIP_LZMA); eq("another packing", pick(z)[3], "Lzma.zip is packed in a way AmiC64 can't read.")
z = mk("Pass.zip", [("g.d64", a)]); q = bytearray(open(z, "rb").read()); q[6] |= 1; q[q.rindex(b"PK\1\2") + 8] |= 1; open(z, "wb").write(q)
eq("a password", pick(z)[3], "Pass.zip has a password: unpack it first.")
z = mk("Crc.zip", [("g.d64", a)], zipfile.ZIP_STORED); q = bytearray(open(z, "rb").read()); q[5000] ^= 1; open(z, "wb").write(q)
eq("a flipped bit", [pick(z)[3], ls("Crc")], ["Crc.zip is damaged, or not really a .zip.", []])
z = mk("Sfx.zip", [("g.d64", a)]); q = open(z, "rb").read(); open(z, "wb").write(b"#!/bin/sh junk" * 9 + q + b""); eq("something in front of it", pick(z)[1], "Sfx/g.d64")
open(D + "/file", "w").close(); R0, R = R, D + "/file"; z = D + "/Tape.zip"; eq("nowhere to unpack to", pick(z)[3], "Can't unpack into AmiC64's Unzipped drawer. Is the disk full?"); R = R0
for i in range(40):
    fs = [("f%d %s.%s" % (k, "x" * rnd.randrange(90), rnd.choice(["d64", "PRG", "crt", "tap", "txt"])), body(rnd.randrange(1, 40000), rnd.random())) for k in range(rnd.randrange(1, 12))]
    z = mk("r%d.zip" % i, fs, rnd.choice([zipfile.ZIP_STORED, zipfile.ZIP_DEFLATED])); r = pick(z, rnd.randrange(4))
    want = dict(fs); got = {f: rd("r%d/" % i + f) for f in ls("r%d" % i)} if r[0] == "1" else {}
    if any(want[f] != b for f, b in got.items()) or (r[0] == "1") != any(not f.endswith("txt") for f in want): eq("random %d" % i, r, "?")
print("ok   40 random ones" if not bad else "")
for q in (mk("Fz1.zip", [("Game (Disk %d).d64" % i, body(3000, i)) for i in (1, 2)] + [("a.txt", b"hello")]), mk("Fz2.zip", [("a/g.prg", body(300, 1)), ("b/g.prg", body(300, 2))], zipfile.ZIP_STORED)):
    p = subprocess.run([B, "fuzz", D + "/fz" + os.path.basename(q)[2], q, "4000"], capture_output=True, text=True, timeout=100); print("fuzz:", p.stdout.strip(), p.stderr[-1500:]); bad += p.returncode != 0
shutil.rmtree(D); print("all right" if not bad else "%d BAD" % bad); sys.exit(bad != 0)
