AmiC64 for Amiga 2.1 Preview (2.1.2027)
=======================================
Commodore 64 emulator for AGA and RTG Amigas, built on VICE 3.10.
VICE (c) the VICE team; Amiga version by z00p. GPL-2.0 (see COPYING).
It needs a PiStorm with Emu68, or WinUAE with its JIT: a real 68060 is
too slow.

Which icon to start
  AGA      the AGA screen
  RTG      the RTG screen of a graphics board (PiStorm's HDMI output,
           Picasso96 or CyberGraphX boards)
  AmiC64   the program itself, with its own settings
  Each icon keeps its own settings: set them once in each and Save Prefs.
  With no game given, the menu opens: pick a game and press Power ON.

Before the first start: the ROMs
  AmiC64 needs the C64's own ROMs, which are Commodore's and can't come with
  it. Put them in the C64 and DRIVES drawers with exactly these names:

    C64/kernal-901227-03.bin                    8192 bytes   needed
    C64/basic-901226-01.bin                     8192 bytes   needed
    C64/chargen-901225-01.bin                   4096 bytes   needed
    DRIVES/dos1541ii-251968-03.bin             16384 bytes   for a real 1541
    DRIVES/dos1541-325302-01+901229-05.bin     16384 bytes   or this one

  The three C64 ROMs are enough for most games. Games with fast loaders or
  copy protection need a real 1541, so add one of the two drive ROMs as well.

  The same ROMs turn up under other names (kernal.rom, 901227-03.u4, basic,
  chargen and so on). Whatever they're called, the right ones have these
  checksums; rename them to the names above.

    File                              CRC32     SHA-1
    kernal-901227-03.bin              dbe3e7c7  1d503e56df85a62fee696e7618dc5b4e781df1bb
    basic-901226-01.bin               f833d117  79015323128650c742a3694c9429aa91f355905e
    chargen-901225-01.bin             ec4272ee  adc7c31e18c7c7413d54802ef2f4193da14711aa
    dos1541ii-251968-03.bin           899fa3c5  d3b78c3dbac55f5199f33f3fe0036439811f7fb3
    dos1541-325302-01+901229-05.bin   57224cde  ab16f56989b27d89babe5f89c5a8cb3da71a82f0

    MD5
    kernal-901227-03.bin              39065497630802346bce17963f13c092
    basic-901226-01.bin               57af4ae21d4b705c2991d98ed5c1f7b8
    chargen-901225-01.bin             12a4202f5331d45af846af6c58fba946
    dos1541ii-251968-03.bin           ada295382a1f2df772a7e5c5c6f34215
    dos1541-325302-01+901229-05.bin   a0ce8439d1b8dcf2e1430461f7233a72

  Where to look: C64 Forever (Cloanto) has them with a licence, and they're in
  a desktop VICE's C64 and DRIVES folders. On a PC, 7-Zip's right-click
  CRC SHA menu shows a file's CRC32 and SHA-1. If one is missing or the wrong
  size, AmiC64 says which at the start.

Requirements
  AmiC64 needs a lot of CPU power, because the C64 packs a lot into one
  little box. The 6510, the VIC-II (which steals the
  CPU's cycles as it draws), two CIAs and the SID all work in step, a
  million times a second, and games lean on the exact timing between them.
  The 1541 is a second computer, with its own 6502 and chips. AmiC64 keeps
  all of that in step, plays the SID through reSID and, with True 1541,
  runs the drive as well.
  Needs:    a PiStorm with Emu68, or an emulated Amiga such as WinUAE with
            its JIT.
  Too slow: any real 68060, 68040 or 68030. Even a fast 68060 can't keep
            up.
  Screen: AGA, or an RTG card with an 8-bit (256 colour) mode. AmigaOS 3.1
  or later. AHI is optional.
  AmiC64 has been tested on an A1200 with a PiStorm32 CM4, where games run at
  full speed (True 1541 loading a little under).

Games
  Disks (.d64, .g64), tapes (.tap, .t64), cartridges (.crt) and programs
  (.prg). Load them from the menu (Insert disk, Insert tape, Insert
  cartridge, Load program) and press Power ON, or start one straight away:
    From Workbench: give the game file an icon with AmiC64 as its default
      tool and AGA or RTG as a ToolType, then double-click it.
    From a Shell: AmiC64 RTG game.d64 (or AGA). MENU opens the menu first,
      PREFS=file uses that settings file, NOSOUND starts silent.
  Zip files: pick a .zip as it is, or start one straight away. AmiC64
  unpacks the game into the Unzipped drawer beside it and starts it. If
  the .zip has several disks, or there's a .zip for each disk, they swap
  with Amiga+F5 and F6 as usual. The drawer stays, as what a game saves to
  its disk goes into the copy there. Delete the game's drawer to start
  again with the originals. Other archives (.lha, .7z, .rar) have to be
  unpacked first.
  Launchers (Lupa and the like): ONEGAME makes Help quit instead of opening
  the menu.
  If a game's file isn't there, the menu opens and says which.
  The file requesters open where you last loaded that kind of file from. To
  have them start in your games drawer, add a line such as
    gamesdir=Work:C64
  to the AGA or RTG file (plain text, in AmiC64's drawer). Cartridges then
  start in its OneLoad64 drawer, if it has one.

In the game
  Help             the menu (Continue goes back to the game, Reset is the
                   C64's reset button, Exit leaves AmiC64)
  Esc              RUN/STOP
  Tab              CTRL
  Del              CLR/HOME
  Backspace        DEL
  Alt or Amiga     the C= key
  F1 to F8         as on the C64
  F9               fast-forward while held (no sound meanwhile)
  Shift+F9         start and stop a sound recording
  F10              RESTORE
  Left Amiga+F1-F4 save state 1 to 4; Right Amiga+F1-F4 loads it back
  Amiga+F5 / F6    the previous / next disk (or tape side) of a game

The menu
  Project   insert disks, tapes, cartridges and programs, swap disks, rewind
            the tape, eject all, screenshot, save states, Save Prefs, Save
            for game, Forget for game, Quit
  Options   C64 model (C64 or C64C, PAL or NTSC), Drive 8 (Automatic,
            Virtual or True 1541), Fast first load, Fast tape, RAM
            expansion, Write disks back, PAL/NTSC from GameBase64,
            Import GameBase64
  Sound     sound on/off, SID quality and chip, tone, Louder, Paula 14-bit,
            Drive sound, Paula or AHI output and the AHI mode
  Controls  keyboard as joystick, swap joystick ports, second button jumps,
            mouse (paddles or 1351), Pad 1 and Pad 2, USB pads, key maps
            and the key map editor
  Display   video mode, RTG mode, RTG scanlines, palette, AGA picture, drive
            light
  Save Prefs writes the settings to the icon's own file (AGA or RTG). Save
  for game keeps them for that game only, in the Game Prefs drawer; Forget
  for game deletes them again.
  Anything you change in the menu counts for the game you start from it,
  even if that game has settings of its own.

  On a widescreen RTG mode the big menu fills the whole width. For the
  old 4:3 layout, add the line menu=4:3 to the RTG settings file, or the
  ToolType BIGMENU=4:3 to the icon.

PAL or NTSC
  Most European games are PAL and want a PAL C64. On an NTSC model some
  of them run their music or screens slower, as they would on a real
  NTSC C64 (Bubble Bobble's title and between-round music, for one). If a
  game drags, try C64 (PAL) first.

  AmiC64 can pick PAL or NTSC for you, game by game, from GameBase64, the
  big C64 games database. AmiC64 doesn't come with it: it's free, but you
  get your own copy.
  1. Download "GB64 Database" (about 7 MB) from www.gb64.com, Downloads.
  2. On a Windows PC, unpack it (7-Zip) and run the setup program inside;
     it installs the database for GameBase's own front end. Copy
     GBC_v19.mdb, the database, from the folder it installed to your
     Amiga. (On Linux or a Mac, "innoextract" takes it out of the setup
     program without running it.)
  3. In AmiC64's menu: Options > Import GameBase64..., and pick that file.
     It takes from a few seconds to a minute or two, and writes
     GameBase64.db in AmiC64's drawer. You can delete the .mdb after.
  From then on, Power ON looks the game up by its file name: an NTSC game
  gets the NTSC C64, and every other game the PAL one (C64 or C64C as you
  chose). That includes games GameBase64 says run on both, because the
  copies around are nearly all PAL versions, and some of those break on
  NTSC (IK+, for one). A short note on the picture says when it switched.
  Games newer than the database, or with names it doesn't know, keep your
  choice. Options > PAL/NTSC from GameBase64 turns it off, and Save for game
  always wins.
  GameBase64.db is made from GameBase64's data: it's for you, so please
  don't pass it on (their licence).

Drive 8
  Automatic loads in seconds, and when a game needs a real 1541 (for its own
  fast loader, say) a whole 1541 drive takes over by itself: "True 1541" comes
  up on the screen for a moment. Protected .g64 originals get the whole 1541
  from the start. It needs one of the two drive ROMs; without one, AmiC64
  only has the virtual drive.
  Virtual (fast) never switches: most games load in seconds, but a few don't
  work. True 1541 is the whole drive all the time, and loading takes as long
  as it did on a C64 (minutes, for some). A few games load quicker with
  Virtual than with Automatic. Save for game keeps the choice for that game.
  Fast first load (Options, on by default): with True 1541 and a .d64 disk,
  the game's first file comes in at once and the True 1541 takes over
  straight after, so the game's own loader still works. It cuts a minute or
  two off many disk games. Protected .g64 originals load as before.
  Write disks back saves changes (high scores, saved games) to the disk file.
  AmiC64 reads the whole disk into RAM when it goes in the drive, which is
  much quicker from a network drive. What a game writes goes back to the
  file when you open the menu, eject the disk or quit.

Games on more than one disk
  Put all the disks in the same drawer and start the first one. AmiC64 spots
  the others by their names ("Disk 1", "Side A", "disc2", "1 of 3", "game-a"
  and so on). In the game, Amiga+F6 puts the next disk in the drive and
  Amiga+F5 the one before; the disk number shows on screen. Project > Swap
  disk lists them all. Save states remember which disk was in the drive.
  Tapes work the same way: with no disk in the drive, a tape's sides
  ("Side 1", "Side 2") are a set, and Amiga+F6 turns the tape over (at the
  start of the side, with PLAY pressed).

Tapes
  A tape game loads by itself after Power ON. Fast tape (Options, on by
  default) runs the C64 flat out while the tape plays, with ">>" on screen
  and no sound, then drops back to normal speed when it stops. On a PiStorm
  A1200 that's two to five times a real datasette: Last Ninja 2 in about
  2 minutes rather than 6 and a half. Hold F9 to fast-forward by hand.
  Project > Rewind tape winds it back to the start.
  Put a tape in while a game is running and PLAY is pressed for you when
  you Continue. Some cartridges made from tape games still ask for the
  tape: Turrican II does when you take its continue. Any .tap will do, and
  the game carries on from the cartridge.

Cartridges that save
  Some EasyFlash and GMod2 games save to the cartridge itself (high scores,
  levels reached, saved games). AmiC64 keeps that in a file of its own in the
  Saves drawer, named after the cartridge, and never changes the .crt. It's
  written about a second after the game saves, and put back when you next use
  the cartridge. To start afresh, delete the file with AmiC64 closed. Saves
  that 1.3 or earlier wrote into a .crt are still there.

RAM expansion
  A few games need a RAM expansion (a Commodore REU), Sonic the Hedgehog for
  one. Options > RAM expansion gives 512 KB or 16 MB from the next Power ON;
  Save for game keeps it for that game only. Most games want none.

Save states
  Four slots a game, from the keys above or Project > Save state and Load
  state. They go in the States drawer. A state keeps the whole C64 with its
  disk or tape, mid-load included. What a game saves to its disk after you
  load a state goes to the disk file as usual. A state from 1.2.1 or earlier
  may hold a different copy of the disk from the one in the file: AmiC64 then
  tells you that saves to its disk won't be kept.

Joystick and pads
  The pad in Amiga port 2 is the C64's port 2, where most games want it.
  Swap joystick ports (Amiga+J in the menu) puts it in the C64's port 1 for
  the games that use that one. Pad 2 adds a second joystick in Amiga port 1
  for two players (port 1 is then no longer the mouse). CD32 pads work;
  try KTRL CD32+ if the buttons flicker.
  Second button jumps (Controls): a C64 joystick has one button, so many
  games jump with up. With this on, a pad's second button is up as well (on
  a CD32 pad blue, yellow or green). Save for game keeps it for just that
  game.
  USB pads (Controls): Xbox and PlayStation pads work through Lemaru's
  unipad.class, a USB driver you install yourself. It needs Poseidon 6.0 to
  6.2, or Neptune 6.3 or later, and is at
  https://github.com/LemaruX/unipad.class. Its guide says which pads it knows
  and how to set it up. Once it's running there's nothing to set in AmiC64.
  Pads from other makers need to be in their Xbox (XInput) mode.
  The first pad joins the joystick in Amiga port 2, and a second pad is the
  other player. Use the d-pad or the left stick. A (cross on a PlayStation
  pad) is fire, and B, X and Y are the second button. To see which pads
  AmiC64 has found, pick Xbox and PlayStation under USB pads: the menu's
  bottom line names them. Other USB pads may work with "The same, and
  lowlevel ports 2 and 3", if their driver puts them there.
  Keyboard as joystick plays without a pad (cursor keys or the numeric pad).
  Mouse (Controls): any mouse, a USB one or one in Amiga port 1, goes in the
  C64's port 1 (port 2 with the ports swapped), which is then not a
  joystick. Paddles turns the C64's paddle, left button as fire: for
  Arkanoid, pick it and then Paddles in the game's own menu. 1351 mouse
  makes it a Commodore 1351, for GEOS and paint programs. Save for game
  keeps either for just that game.

Key map
  Controls > Key map has ready-made ones (Space as fire, Q A O P as a
  joystick and so on). Controls > Edit key map... makes your own: press Add,
  press the Amiga key, then pick the C64 key or joystick direction from the
  list. Save for game keeps a key map with that game.

Sound
  SID quality: High (reSID at twice the rate, the default) sounds closest to
  a real SID; Fast and FastSID use less of the CPU.
  Exact (PowerPC), new in 2.0, works out every cycle of the SID. That's too
  much for the 68k, so it runs on Emu68's PowerPC while the 68k runs the rest
  of the C64. The difference from High is small. It needs Emu68 26 with its
  PowerPC turned on (the line dtoverlay=ppc in config.txt on the PiStorm's SD
  card) and about 23 MB more fast RAM. Without a PowerPC you can't pick it.
  With the PowerPC turned on, High runs there by itself too, if there's
  64 MB of fast RAM free. It sounds the same, and the 68k has less to do.
  If the PowerPC stops answering, AmiC64 carries on with High on the 68k.
  SID chip: 6581 (the C64's, which most games were written for) or 8580 (the
  C64C's). Paula 14-bit uses all four Paula channels for much less hiss.
  Sound tone: Bright, Soft or Warm (like an A1200's filter). Louder
  turns the sound up by 8 dB, about two and a half times the level. It's on
  unless you untick it.
  Drive sound lets you hear the 1541's motor and head while it works. Only
  the true 1541 has them, so with Drive 8 on Virtual you won't hear anything,
  and on Automatic only once the true 1541 has taken over. It's off unless
  you tick it.
  AHI: Sound Output > AHI sends the sound through AHI instead of Paula, for
  example to the PiStorm's HDMI. On the AGA screen you'll only hear it if the
  AGA picture goes out over the PiStorm's HDMI too; AmiC64 warns about that.
  AHI on AGA hasn't been tested much.

Display
  AGA: a full-width PAL screen with the C64's whole border. RTG: an 8-bit
  screen, with the seven scanline settings (Display > RTG scanlines) and the
  screen mode under Display > RTG mode. On a 1080p or 720p output the menu
  opens big and sharp.
  AGA picture (Display): Widest shows as much of the C64's border as AGA can,
  which puts the picture a little left of the middle. If that bothers you on
  a CRT, pick Centred: the picture is then where a normal Amiga screen is,
  with less of the border on its right. A little to the right is in between.
  Palette (Display): Colodore (the default), Pepto, Frodo or VICE. Colodore
  is the modern measured one, warmer and brighter; Pepto is the classic,
  slightly darker; Frodo has the strong colours of the old Frodo emulator;
  VICE is the look of 1.0 and 1.1.
  Drive light: a small red light in the bottom right corner while the True
  1541 is working, with the track it's on beside it, and a green one while
  the tape motor runs (only with a tape in). Handy for games that load for
  minutes with a blank screen. Display > Drive light turns it off.

Known issues
  True 1541     Most disks now load at or close to full speed on a PiStorm
                A1200, with the odd stutter. The hardest copy protection
                (V-MAX, for one) still runs a little slow while it loads.
                Games run at full speed once loaded.
  Freeze        Very rarely the picture and sound stop for a few seconds,
                then carry on. We don't know why yet. If it happens to you,
                quit AmiC64 and send us AmiC64.log from its drawer: it now
                notes what was going on.
  RTG           Now and then the picture may tear. Press Help, then
                Continue: AmiC64 measures the screen again.
  USB pads      New in this Preview. Tried so far on an A1200 with Neptune
                6.5, on the RTG screen: a wired Xbox 360 pad and an 8BitDo
                Pro 2 in Xbox mode. PlayStation pads, two pads at once, USB
                hubs and the AGA screen haven't been tried with real pads.
  Disks         .nib disk images aren't supported (VICE can't read them);
                convert them to .g64 first.
  Network       Starting AmiC64 straight from a network share (SMB) once
                reset an A1200; it hasn't happened since. Copying the drawer
                to a local drive is safest.

Credits
  VICE        the VICE team (www.vice-emu.org), including reSID by Dag Lem
              and the drive recordings by Kajtar Zsolt
  KVICE       krabobmkd: the Amiga build of VICE that AmiC64 starts from
  AmiDog      the original Amiga port of VICE
  Amiga side  display, sound, menu and pads from Arnold for Amiga (z00p);
              CD32 pad reading the FAmiga way (Afrotechmods); the
              Xbox and PlayStation pads' interface is from Lemaru's
              unipad.class (MPL 2.0)
  rtgfw       the RTG display framework (MIT, see LICENSE-rtgfw)
  Palettes    Colodore and Pepto by Philip "Pepto" Timmermann, Frodo's by
              Christian Bauer

Licence
  GPL-2.0, as VICE (see COPYING). The source is on GitHub (z00p/AmiC64).

History
  2.1 Preview (2.1.2027)  Xbox and PlayStation pads on USB, through Lemaru's
                         unipad.class. It's on by default, and does nothing
                         until the class is running.
  2.0 (1.1.2027)  The SID can run on Emu68's PowerPC, alongside the 68k.
                         With the PowerPC turned on, High moves there by
                         itself: it sounds the same, and the 68k has less to
                         do. Exact (PowerPC) is a new SID quality that works
                         out every cycle of the SID. High is still the
                         default.
                         Drive sound (Sound menu): hear the 1541's motor and
                         head while the true 1541 works. It's off until you
                         tick it. Louder is now +8 dB instead of +6.
                         A tape put in while a game runs gets PLAY pressed.
                         Fixed: with VideoCore.card 2.0 the RTG picture
                         wasn't timed to the screen, so it could tear.
  1.4 (31.12.2026)  Quicker with the True 1541, also when Automatic brings
                         it in: Lykia takes about a quarter less work a
                         frame than on 1.3, and its slow moments while it
                         loads are nearly all gone (timed on a PiStorm
                         A1200, RTG). Quicker with games that leave a C64
                         timer running at zero, such as Grand Prix Circuit
                         (about a fifth less work) and VVVVV. EasyFlash and
                         GMod2 games now save to a file in the Saves drawer,
                         and the .crt is never changed. Before, EasyFlash
                         saves were written into the .crt when you ejected it
                         or quit, and GMod2 saves were lost.
                         New: games in .zip files start as they are. The
                         second button of a pad can be up, for games that
                         jump with it (Controls). The AGA picture can be
                         centred for a CRT, and there's a Frodo palette
                         (both under Display). A file AmiC64 can't start
                         now says so on the screen.
  1.3 (30.12.2026)  Drive 8 has a new setting, Automatic: quick loading,
                         and a whole 1541 takes over by itself when a game
                         needs one. New setups start with it. If you're
                         updating, your saved settings stay as they are, so
                         pick it in the menu and Save Prefs. Louder (Sound
                         menu) doubles the sound level. It's on by default,
                         also if you're updating. The controls answer sooner:
                         on AGA, about 6 ms on average from pad to picture.
                         A setting changed in the menu now counts for the
                         game you start, even if the game has its own. Fixed:
                         on AGA, one long hitch could leave the picture
                         behind the joystick for up to half a minute, and the
                         edge of messages and the drive light was cut off.
  1.2.4 (29.12.2026)  AGA: if one frame ran late, the picture could stay up
                         to a frame behind the joystick until you opened the
                         menu. Now it catches up after about a second (in
                         Bounder, about 15 ms sooner on average). Quicker
                         sound that sounds just the same: 2 to 17% less work
                         a frame, over three games timed on a PiStorm A1200
                         (RTG, High quality).
  1.2.3 (26.12.2026)  The sound. High SID quality has its treble back (Paula
                         and AmiC64's own filter took some of it away) and
                         fewer false tones in bright tunes. It takes about
                         0.6 ms more of each frame (a frame has 20). Notes
                         start, rise and fade when they should: some came in
                         at the wrong moment, in IK+ and Skate or Die most of
                         all. Fixed: with the 8580, notes could go missing or
                         stay silent after fast-forward or a fast load.
                         Fixed: loading a state could start a held note again
                         or leave it stuck. Programs that read voice 3's
                         envelope (ENV3) always got the same value.
  1.2.2 (25.12.2026)  The first full release. Quicker: about 20% less work
                         a frame on average, over five games timed on a
                         PiStorm A1200 (RTG). The joystick answers sooner, by
                         10 ms or more on average. Fixed: with True 1541,
                         what a game saved to disk after you loaded a state
                         was lost. A disk that can't be written to is now
                         reported, and you can try again. Ejecting a
                         cartridge took the RAM expansion out too. With a
                         cartridge and a disk in, a second Power ON started
                         the disk. The picture stood still during
                         fast-forward. Loading a state now sets the menu's
                         drive type and RAM expansion as well. If the screen
                         can't open, you should now get the menu back.
  1.2.1 beta (24.12.2026)  Quicker True 1541, .g64 disks above all: Bounder
                         now loads at full speed most of the time. 1351 mouse
                         for GEOS and paint programs (Controls > Mouse).
                         Fixed: some interrupts were noticed slightly late
                         (Times of Lore on disk, Miner 2049'er, Blackwyche
                         and others). RTG: AmiC64 could miss the screen's
                         refresh at Power ON, and the picture could tear:
                         much rarer now. A mouse setting picked before
                         Power ON went back to the saved one for a new game.
                         Less work a frame for sound, cartridges and keys.
                         The title bar shows when AmiC64 was built.
  1.2 beta (17.12.2026)  Fast tape: tapes load flat out, two to five times a
                         datasette. Fast first load for True 1541 disk
                         games. Palettes: Colodore (new default), Pepto or
                         VICE. Mouse as paddles, for Arkanoid and the like.
                         Six fixes from VICE after 3.10 (CIA timers and TOD
                         clock, the 1541's VIA).
  1.1 beta (16.12.2026)  Faster with games that work the C64's timers hard:
                         Defender of the Crown and The Way of the Exploding
                         Fist now run at full speed. Faster True 1541:
                         loading nearer full speed, and games that keep the
                         drive busy after loading (Bounder) now play at full
                         speed. RTG picture no longer freezes while the game
                         runs on. Track number beside the drive light.
                         Keyboard focus comes back if another window takes
                         it. Longer names fit in the menu. Joy keys shows the
                         right keys.
  1.0 beta (15.12.2026)  First release, a beta: see Known issues.
