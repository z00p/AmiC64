"""Lay out the release drawer as z00p snapshotted it on the A1200 (16 Dec 2026, Games:Emulators/AmiC64):
icon positions for the program, AGA, RTG and the four drawers, text icons (MultiView) for the four
text files so they show and stay put, and the drawer window's size.
  python -I tools/menu/layout.py build/release
templates/text.info is AmiPCEngine's ReadMe.txt.info (z00p's own page picture)."""
import os, struct, sys

HERE = os.path.dirname(os.path.abspath(__file__))
POS = {                                   # icon -> (x, y), Workbench icon coordinates in the drawer
    'AmiC64.info': (59, 15), 'AGA.info': (20, 81), 'RTG.info': (107, 81),
    'DRIVES.info': (293, 4), 'Game Prefs.info': (294, 69), 'C64.info': (293, 129),
    'Saves.info': (202, 163),             # 1.4: the free spot in the bottom row
    'Unzipped.info': (293, 190),          # 2.1: under C64; the window is 28 taller for it
}
TEXT = {'LICENSE-rtgfw.info': (195, 8), 'ROMs.txt.info': (194, 82),   # read off the photo of the snapshot
        'COPYING.info': (26, 153), 'ReadMe.txt.info': (109, 153)}
WINDOW = (314, 53, 383, 278)             # left, top, width, height of the drawer window


def put_pos(data, x, y):
    if data[:2] != b'\xe3\x10':
        sys.exit('not an icon')
    return data[:58] + struct.pack('>ii', x, y) + data[66:]


def main(rel):
    d = os.path.join(rel, 'AmiC64')
    for name, (x, y) in POS.items():
        p = os.path.join(d, name)
        data = put_pos(open(p, 'rb').read(), x, y)      # read before the file is opened for writing
        open(p, 'wb').write(data)
    tmpl = open(os.path.join(HERE, 'templates', 'text.info'), 'rb').read()
    for name, (x, y) in TEXT.items():
        if not os.path.exists(os.path.join(d, name[:-5])):
            sys.exit('no file for ' + name)
        open(os.path.join(d, name), 'wb').write(put_pos(tmpl, x, y))
    p = os.path.join(rel, 'AmiC64.info')                 # the drawer icon: its DrawerData's NewWindow
    data = bytearray(open(p, 'rb').read())
    if struct.unpack('>i', data[66:70])[0] == 0:
        sys.exit('drawer icon without DrawerData')
    data[78:86] = struct.pack('>hhhh', *WINDOW)
    open(p, 'wb').write(bytes(data))
    print('laid out', len(POS) + len(TEXT), 'icons and the window in', rel)


if __name__ == '__main__':
    main(sys.argv[1])
