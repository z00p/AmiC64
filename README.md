# AmiC64

A Commodore 64 emulator for AGA and RTG Amigas: VICE 3.10's x64, by way of krabobmkd's
[KVICE](https://github.com/krabobmkd/KVICE), with an Amiga front end (menu, AGA and RTG screens,
Paula or AHI sound, joysticks and CD32 pads, and in the 2.1 Preview Xbox and PlayStation pads on USB).
GPL-2.0.

**It needs a PiStorm with Emu68** (or WinUAE with its JIT). A real 68060 is too slow.

Downloads are on the [Releases](https://github.com/z00p/AmiC64/releases) page and on Aminet
(misc/emu/AmiC64_Emu68.lha). The user guide is [Docs/ReadMe.txt](Docs/ReadMe.txt). The C64's ROMs are not
included: the guide lists the files and their checksums.

## What it runs

The classics, and the new games the C64 scene is still putting out. Disks, tapes, cartridges
(OneLoad64 included) and programs. Most disks load in seconds, and a whole 1541 drive takes over by itself
when a game needs one for its own fast loader or copy protection.

**Classics**

<table>
<tr>
<td><img src="Docs/screens/classic-ikplus.png" width="260" alt="IK+"><br>IK+ (1987)</td>
<td><img src="Docs/screens/classic-giana.png" width="260" alt="The Great Giana Sisters"><br>The Great Giana Sisters (1987)</td>
<td><img src="Docs/screens/classic-wizball.png" width="260" alt="Wizball"><br>Wizball (1987)</td>
</tr>
<tr>
<td><img src="Docs/screens/classic-turrican2.png" width="260" alt="Turrican II"><br>Turrican II (1991)</td>
<td><img src="Docs/screens/classic-creatures2.png" width="260" alt="Creatures II"><br>Creatures II (1992)</td>
<td><img src="Docs/screens/classic-mayhem.png" width="260" alt="Mayhem in Monsterland"><br>Mayhem in Monsterland (1993)</td>
</tr>
</table>

**New games**

<table>
<tr>
<td><img src="Docs/screens/modern-samsjourney.png" width="260" alt="Sam's Journey"><br>Sam's Journey (2020)</td>
<td><img src="Docs/screens/modern-sherwood.png" width="260" alt="Sherwood"><br>Sherwood (2021)</td>
<td><img src="Docs/screens/modern-hessian.png" width="260" alt="Hessian"><br>Hessian (2019)</td>
</tr>
<tr>
<td><img src="Docs/screens/modern-wolfling.png" width="260" alt="Wolfling"><br>Wolfling (2020)</td>
<td><img src="Docs/screens/modern-knightsslimes.png" width="260" alt="Knights &amp; Slimes"><br>Knights &amp; Slimes (2022)</td>
<td><img src="Docs/screens/modern-bearessentials.png" width="260" alt="The Bear Essentials"><br>The Bear Essentials (2017)</td>
</tr>
</table>

Screenshots from VICE's x64, the core AmiC64 runs. Games are their makers' own; none come with AmiC64.

## The PowerPC beside the 68k (new in 2.0)

Emu68 26 can run PowerPC code on a second core of the Pi while the 68k carries on with its own work. AmiC64 uses it
for a new SID quality, **Exact (PowerPC)**: reSID worked out one cycle at a time, which is far too much for the 68k.
**High**, the normal quality, runs there by itself too when there's a PowerPC and enough fast RAM. It sounds the same and
leaves the 68k less to do.

It may be handy as an example if you'd like to try the same in a program of yours. The 68k runs the C64 and
posts each write to the SID, with its time, into a list in memory. The PowerPC runs the SID up to each one and puts the samples
in a second list. Neither waits for the other, except when a game reads the SID and at the end of a frame.
No library calls are made while they work, and the PowerPC sleeps when it has nothing to do.

- `src/ppcsid/ppcsid.h`: the shared memory, and the rules for using it from both sides.
- `src/ppcsid/ppcsid_68k.c`: the 68k's side: finding Emu68's PowerPC, starting the program, and giving up on it cleanly.
- `src/ppcsid/ppc_main.cc`: the PowerPC program, with no operating system calls and no C library.
- `tools/ppcsid_test`: runs both sides on a PC under qemu and compares every sample with plain reSID.

Without an Emu68 PowerPC, AmiC64 runs as before and everything stays on the 68k.

## Layout

- `src/amic64`: the emulator's Amiga side (start-up, menu actions, display and sound hooks, save
  states, disk images in RAM). `amic64_autodrive.c` is the Automatic drive: the true 1541 waits behind the virtual
  drive and takes over at the first command only a real one can answer. `amic64_cartsave.c` keeps what games save
  on their cartridge in a file of its own, and `amic64_zip.c` opens games in .zip files (tested on the PC by
  `tools/phase2/zip_test.sh`).
- `src/amiga`: the Amiga layer (display, sound, menu, pads), from Arnold for Amiga. See
  `src/amiga/SOURCE.txt`.
- `src/amiga/amiga_unipad.c`: Xbox and PlayStation pads on USB, read from the pad list that Lemaru's
  [unipad.class](https://github.com/LemaruX/unipad.class) keeps in memory. `src/amiga/unipad/unipad.h` is that
  class's own header (MPL-2.0). `tools/unipad` tests the pad rules on a PC, and has a made-up pad for testing on
  an Amiga without one.
- `tools/phase2/amiga`: the CMake build for the Amiga.
- `tools/phase2`: reSID at twice the rate (`resid2x_*`) and the shared reSID patches.
- `tools/phase2/fast1541.py`, `fastcia.py`, `vicdiv.py`, `keyscan.py`, `cartfast.py`: build-time
  patches for a faster True 1541, CIA timers, VIC-II raster position, keyboard reads and cartridge
  ROM reads, with the same emulation. They write patched copies of a few VICE files into the build
  directory; KVICE itself stays unchanged.
- `tools/phase2/upstream.py`: six fixes from VICE after 3.10 (CIA timers and TOD, the 1541's VIA1)
  and one for KVICE (interrupts noticed late), applied the same way (`AMIC64_UPSTREAM`, on by default).
  It also takes out VICE's random joystick delay.
- `tools/phase2/sidbox.py`: reSID's fast mode with each voice averaged over the step (High quality), its
  envelope on the one-cycle model's time, and fixes for ENV3, 8580 writes and save states, applied the
  same way. `tools/sid/fir27.py` makes the filter that goes with it. It also cuts the work a sample
  takes, with the same output.
- `tools/phase2/drivesound.cmake`: takes the 1541's motor and head recordings out of VICE's own source at build time,
  for the drive sound option (`src/amic64/amic64_drivesound.c`). `tools/drivesound` plays a PC run's drive noises
  to a file, to compare with VICE's.
- `tools/leadsim`: a PC model of the AGA frame pacing, using the same rule files as AmiC64
  (`src/amiga/lead_drop.h` and `src/amiga/late_start.h`).
- `tools/phase2/hotloop.py`: a cheaper 6510 loop and VIC-II register paths, applied the same way
  (`AMIC64_HOTLOOP`, off by default, on in releases).
- `tools/phase2/amiga/profile.txz`: branch counts from real runs, which GCC uses to lay out the
  emulation's code (`AMIC64_PGO_USE`, on in releases).
- `tools/menu`: the icon and logo makers.

## Building

You need:

- the m68k-amigaos GCC toolchain (bebbo's amiga-gcc) with the NDK 3.2 headers, in `/opt/amiga`;
- KVICE, commit `402ddcbdf0cecf36a1eded4ceb90a857ce4b2b41` (main), unchanged;
- the zlib sources (1.3 or later);
- for Exact (PowerPC), a PowerPC GCC and Python 3 (`g++-powerpc-linux-gnu` and `python3` on Debian and Ubuntu). Without
  that compiler, or with `-DAMIC64_PPC=OFF`, AmiC64 builds without it.

```sh
mkdir /tmp/amic64-profile
tar xJf tools/phase2/amiga/profile.txz -C /tmp/amic64-profile
cmake -S tools/phase2/amiga -B build-amiga \
      -DCMAKE_TOOLCHAIN_FILE=$PWD/tools/phase2/amiga/m68k-amigaos.cmake \
      -DKVICE=/src/vice -DZLIB_SRC=/src/zlib \
      -DAMIC64_OPT=-O2 -DAMIC64_HOTLOOP=xcrs -DAMIC64_PGO_USE=/tmp/amic64-profile
cmake --build build-amiga --target AmiC64 -j8
m68k-amigaos-strip -o AmiC64 build-amiga/AmiC64
```

GCC finds each file's counts by its path, so for the same speed as the releases put (or link) this
repository at `/src/amic64`, KVICE at `/src/vice` and zlib at `/src/zlib`, and run the commands from
`/src/amic64`. Elsewhere it still builds and works, but slower. Without the last line of options you
get the plain build.

## Credits

VICE: the VICE team, with reSID by Dag Lem. KVICE: krabobmkd. The first Amiga VICE: AmiDog. The
Amiga layer: Arnold for Amiga, with CD32 pad reading the FAmiga way (Afrotechmods). rtgfw: MIT
(`src/amiga/rtgfw`). Xbox and PlayStation pads: the interface is from Lemaru's unipad.class (MPL-2.0).
Palettes: Colodore and Pepto by Philip "Pepto" Timmermann, Frodo's by Christian Bauer.
Drive recordings: Kajtar Zsolt, from VICE.
