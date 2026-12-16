# AmiC64

A Commodore 64 emulator for AGA and RTG Amigas: VICE 3.10's x64, by way of krabobmkd's
[KVICE](https://github.com/krabobmkd/KVICE), with an Amiga front end (menu, AGA and RTG screens,
Paula or AHI sound, joystick and CD32 pads). GPL-2.0.

**It needs a PiStorm with Emu68** (or WinUAE with its JIT). A real 68060 is too slow.

Downloads are on the [Releases](https://github.com/z00p/AmiC64/releases) page and on Aminet
(misc/emu/AmiC64_Emu68.lha). The user guide is [Docs/ReadMe.txt](Docs/ReadMe.txt). The C64's ROMs are not
included: the guide lists the files and their checksums.

## Layout

- `src/amic64`: the emulator's Amiga side (start-up, menu actions, display and sound hooks, save
  states, disk images in RAM).
- `src/amiga`: the Amiga layer (display, sound, menu, pads), from Arnold for Amiga. See
  `src/amiga/SOURCE.txt`.
- `tools/phase2/amiga`: the CMake build for the Amiga.
- `tools/phase2`: reSID at twice the rate (`resid2x_*`) and the shared reSID patches.
- `tools/phase2/fast1541.py`, `fastcia.py`: build-time patches for a faster True 1541 and faster CIA
  timers, exact to the cycle. They write patched copies of a few VICE files into the build
  directory; KVICE itself stays unchanged.
- `tools/menu`: the icon and logo makers.

## Building

You need:

- the m68k-amigaos GCC toolchain (bebbo's amiga-gcc) with the NDK 3.2 headers, in `/opt/amiga`;
- KVICE, commit `402ddcbdf0cecf36a1eded4ceb90a857ce4b2b41` (main), unchanged;
- the zlib sources (1.3 or later).

```sh
cmake -S tools/phase2/amiga -B build-amiga \
      -DCMAKE_TOOLCHAIN_FILE=$PWD/tools/phase2/amiga/m68k-amigaos.cmake \
      -DKVICE=/path/to/KVICE -DZLIB_SRC=/path/to/zlib
cmake --build build-amiga --target AmiC64 -j8
m68k-amigaos-strip -o AmiC64 build-amiga/AmiC64
```

## Credits

VICE: the VICE team, with reSID by Dag Lem. KVICE: krabobmkd. The first Amiga VICE: AmiDog. The
Amiga layer: Arnold for Amiga, with CD32 pad reading the FAmiga way (Afrotechmods). rtgfw: MIT
(`src/amiga/rtgfw`).
