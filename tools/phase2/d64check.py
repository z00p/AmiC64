#!/usr/bin/env python3
"""d64check.py blank <file> | list <file>: an empty formatted .d64, or its files with every block chain checked against
the block map ("OK a:1 b:1", or "BAD ..." for a crossed, broken or unmarked chain)."""
import sys

SPT = [0] + [21] * 17 + [19] * 7 + [18] * 6 + [17] * 5
off = lambda t, s: (sum(SPT[:t]) + s) * 256

if sys.argv[1] == "blank":
    d = bytearray(174848)
    b = bytearray(256)
    b[0:4] = bytes([18, 1, 0x41, 0])
    for t in range(1, 36):
        free = (1 << SPT[t]) - 1
        if t == 18:
            free &= ~3
        b[t * 4:t * 4 + 4] = bytes([bin(free).count("1"), free & 255, free >> 8 & 255, free >> 16 & 255])
    b[0x90:0xAB] = b"\xa0" * 27
    b[0x90:0x94] = b"TEST"
    b[0xA2:0xA4] = b"01"
    b[0xA5:0xA7] = b"2A"
    d[off(18, 0):off(18, 0) + 256] = b
    d[off(18, 1) + 1] = 255
    open(sys.argv[2], "wb").write(d)
    sys.exit()

d = open(sys.argv[2], "rb").read()
bam = d[off(18, 0):off(18, 0) + 256]
used, bad, names = {}, [], []
t, s, seen = 18, 1, set()
while t and (t, s) not in seen:
    seen.add((t, s))
    x = d[off(t, s):off(t, s) + 256]
    for i in range(0, 256, 32):
        e = x[i:i + 32]
        if not e[2]:
            continue
        n = e[5:21].rstrip(b"\xa0").decode("latin1").lower()
        ft, fs, k = e[3], e[4], 0
        data = b""
        while ft:
            if not (1 <= ft <= 35 and fs < SPT[ft]):
                bad.append("%s: chain to %d/%d" % (n, ft, fs))
                break
            if (ft, fs) in used:
                bad.append("%s and %s share %d/%d" % (n, used[ft, fs], ft, fs))
                break
            used[ft, fs] = n
            if bam[ft * 4 + 1 + fs // 8] >> (fs % 8) & 1:
                bad.append("%s: %d/%d is free in the block map" % (n, ft, fs))
            c = d[off(ft, fs):off(ft, fs) + 256]
            data += c[2:] if c[0] else c[2:c[1] + 1]
            ft, fs, k = c[0], c[1], k + 1
        if not e[2] & 0x80:
            bad.append(n + ": not closed")
        if n.upper().encode() * 6 not in data:
            bad.append(n + ": not its own data")
        names.append("%s:%d" % (n, k))
    t, s = x[0], x[1]
print("BAD " + "; ".join(bad) if bad else "OK", " ".join(names) or "(empty)", "size %d" % len(d))
