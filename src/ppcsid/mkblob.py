"""mkblob.py <linked ELF, made with ld -q> <out>: the PPC program as blob.h loads it: header, image, then the places to fix up."""
import struct, sys
b = open(sys.argv[1], 'rb').read()
assert b[:6] == b'\x7fELF\x01\x02', 'a 32-bit big-endian ELF'
shoff, = struct.unpack_from('>I', b, 32); shn, shstr = struct.unpack_from('>HH', b, 48)
S = [struct.unpack_from('>10I', b, shoff + 40 * i) for i in range(shn)]
name = lambda o, t: b[t[4] + o:b.index(b'\0', t[4] + o)].decode()
sect = {name(s[0], S[shstr]): (i, s) for i, s in enumerate(S)}
syms = {}
_, st = sect['.symtab']
for o in range(st[4], st[4] + st[5], 16):
    n, v, sz, info, oth, shx = struct.unpack_from('>IIIBBH', b, o)
    if n: syms[name(n, S[st[6]])] = v
end, bssend = syms['__image_end'], syms['__bss_end']
img = bytearray(end)
for s in S:
    if s[2] & 2 and s[1] == 1: assert s[3] + s[5] <= end; img[s[3]:s[3] + s[5]] = b[s[4]:s[4] + s[5]]
    assert not (s[2] & 2 and s[1] not in (1, 8)), 'an unknown section in memory'
a32, aha, seen = [], [], {}
for s in S:
    if s[1] != 4 or not S[s[7]][2] & 2: continue
    for o in range(s[4], s[4] + s[5], 12):
        off, info, add = struct.unpack_from('>IIi', b, o); t = info & 255; seen[t] = seen.get(t, 0) + 1
        if t == 1: assert off % 4 == 0; a32.append(off)
        elif t in (5, 6): aha.append(off)                       # ADDR16_HI, ADDR16_HA
        else: assert t in (0, 4, 10, 11, 18, 26, 252), 'reloc type %d' % t    # ADDR16_LO, REL24, REL14, PLTREL24, REL32, REL16HA
h = struct.pack('>7I', 0x50534931, end, bssend - end, syms['ppc_start'], syms['ppc_mbox'], len(a32), len(aha))
open(sys.argv[2], 'wb').write(h + img + b''.join(struct.pack('>I', x) for x in a32 + aha))
print('blob: image %d, bss %d, %d words and %d halves to move, relocs %s' % (end, bssend - end, len(a32), len(aha), seen))
