# AmiC64 phase 2: headless Linux builds of KVICE's VICE 3.10 tree for cost comparisons.
# Builds from ext/kvice (untracked, read only) without changing it:
#   x64        KVICE as shipped (fast VIC-II, FastSID), same as its linux/CMakeLists.txt
#   x64sc      the cycle-exact C64 (viciisc, c64cpusc, c64memsc), FastSID
#   x64sc-resid the same with VICE's reSID (C++)
#   x64-resid  KVICE's fast C64 with reSID
# usage (WSL): cmake -S tools/phase2 -B <build> -DKVICE=<ext/kvice> -DROMDIR=<roms> && cmake --build <build> -j4
# M68K_LINUX=ON (with -DCMAKE_TOOLCHAIN_FILE=tools/phase2/m68k-linux.cmake): x64 and x64-app only, built for
# m68k-linux and run under qemu-m68k (big-endian, 32-bit long, zlib from ZLIB_SRC): the 68k harness for the
# assembler 6510 core (frame hashes and 68k instruction counts; 18 Dec 2026)
cmake_minimum_required(VERSION 3.13)
option(M68K_LINUX "build x64 and x64-app for m68k-linux (C only, no reSID)" OFF)
if(M68K_LINUX)
	project(AmiC64Phase2 LANGUAGES C)
else()
	project(AmiC64Phase2 LANGUAGES C CXX)
endif()

if(NOT CMAKE_BUILD_TYPE)
	set(CMAKE_BUILD_TYPE Release)
endif()
set(KVICE "${CMAKE_CURRENT_SOURCE_DIR}/../../ext/kvice" CACHE PATH "KVICE checkout")
set(ROMDIR "${CMAKE_CURRENT_SOURCE_DIR}/../../roms" CACHE PATH "VICE data dir with C64/ and DRIVES/")
set(VICE_SRC "${KVICE}/src")
set(KVICE_AMIGA "${KVICE}/amiga")
set(KVICE_LINUX "${KVICE}/linux")

include(${KVICE_AMIGA}/cmake/vice_common_sources.cmake)
include(${KVICE_AMIGA}/cmake/x64_sources.cmake)
foreach(list_name VICE_COMMON_SRC VICE_X64_SRC)
	list(TRANSFORM ${list_name} REPLACE "/arch/amiga/" "/arch/headless/")
endforeach()
set(EXCL
	${VICE_SRC}/arch/shared/socketdrv/socketdrv.c
	${VICE_SRC}/gfxoutputdrv/ffmpegexedrv.c
	${VICE_SRC}/vicii/vicii-clock-stretch.c
	${VICE_SRC}/drive/drive-sound.c
	${VICE_SRC}/datasette/datasette-sound.c)
list(REMOVE_ITEM VICE_COMMON_SRC ${EXCL})
list(REMOVE_ITEM VICE_X64_SRC ${EXCL})
list(APPEND VICE_COMMON_SRC
	${VICE_SRC}/lib/md5/md5.c
	${VICE_SRC}/arch/amiga/amiga_nosoundfx.c
	${KVICE_LINUX}/kvice_linux_stubs.c
	${KVICE_LINUX}/kvice_framecheck.c)

include(${CMAKE_CURRENT_SOURCE_DIR}/drivesound.cmake)   # the 1541's own noises, in place of amiga_nosoundfx.c
include(${CMAKE_CURRENT_SOURCE_DIR}/upstream.cmake)   # fixes from VICE trunk after 3.10 (off by default)
include(${CMAKE_CURRENT_SOURCE_DIR}/fast1541.cmake)   # the faster True 1541: patched copies of three drive files
include(${CMAKE_CURRENT_SOURCE_DIR}/fastcia.cmake)   # the faster CIA timer B: a patched copy of ciacore.c
include(${CMAKE_CURRENT_SOURCE_DIR}/keyscan.cmake)   # CIA 1 port reads without the matrix walk when no key is down: a patched copy of c64cia1.c
include(${CMAKE_CURRENT_SOURCE_DIR}/cartfast.cmake)   # cartridge ROM reads without the slot getter calls: patched copies of c64cartmem.c and nine cart files

# x64sc: the x64 list with the fast VIC-II and the x64 CPU/memory/model/stubs swapped for the sc ones
set(VICE_X64SC_SRC ${VICE_X64_SRC})
list(FILTER VICE_X64SC_SRC EXCLUDE REGEX "/vicii/")
list(REMOVE_ITEM VICE_X64SC_SRC
	${VICE_SRC}/c64/c64cpu.c ${VICE_SRC}/c64/c64mem.c ${VICE_SRC}/c64/c64model.c ${VICE_SRC}/c64/c64-stubs.c)
foreach(f vicii-chip-model vicii-cmdline-options vicii-color vicii-cycle vicii-draw vicii-draw-cycle
		vicii-fetch vicii-irq vicii-lightpen vicii-mem vicii-phi1 vicii-resources vicii-snapshot vicii-timing vicii)
	list(APPEND VICE_X64SC_SRC ${VICE_SRC}/viciisc/${f}.c)
endforeach()
list(APPEND VICE_X64SC_SRC
	${VICE_SRC}/c64/c64cpusc.c ${VICE_SRC}/c64/c64memsc.c ${VICE_SRC}/c64/c64scmodel.c ${VICE_SRC}/c64/c64sc-stubs.c
	${CMAKE_CURRENT_SOURCE_DIR}/x64sc_stubs.c)
include(${CMAKE_CURRENT_SOURCE_DIR}/vicdiv.cmake)   # VIC-II raster position without 64-bit divisions (after the x64sc list)
include(${CMAKE_CURRENT_SOURCE_DIR}/hotloop.cmake)   # cheaper 6510 loop and VIC-II register paths (after vicdiv)

set(RESID_SRC ${VICE_SRC}/sid/resid.cc)
foreach(f dac envelope extfilt filter8580new pot sid version voice wave)   # as the Amiga build and VICE's default (until 25 Dec 2026 the PC had the older filter.cc)
	list(APPEND RESID_SRC ${VICE_SRC}/resid/${f}.cc)
endforeach()
include(${CMAKE_CURRENT_SOURCE_DIR}/sidbox.cmake)   # SIDBOX_DIR: reSID that can average its voices

set(INC_COMMON
	${KVICE_AMIGA}/include ${VICE_SRC} ${VICE_SRC}/arch/headless ${VICE_SRC}/arch/shared ${VICE_SRC}/arch
	${VICE_SRC}/arch/shared/hotkeys ${VICE_SRC}/arch/shared/socketdrv ${VICE_SRC}/arch/shared/sounddrv
	${VICE_SRC}/c64 ${VICE_SRC}/c64/cart ${VICE_SRC}/c64dtv ${VICE_SRC}/plus4 ${VICE_SRC}/core ${VICE_SRC}/core/rtc
	${VICE_SRC}/datasette ${VICE_SRC}/diag ${VICE_SRC}/diskimage ${VICE_SRC}/drive ${VICE_SRC}/drive/iec
	${VICE_SRC}/drive/iec/c64exp ${VICE_SRC}/drive/ieee ${VICE_SRC}/drive/tcbm ${VICE_SRC}/fileio ${VICE_SRC}/fsdevice
	${VICE_SRC}/gfxoutputdrv ${VICE_SRC}/hvsc ${VICE_SRC}/imagecontents ${VICE_SRC}/joyport ${VICE_SRC}/lib
	${VICE_SRC}/lib/p64 ${VICE_SRC}/lib/libzmbv ${VICE_SRC}/lib/md5 ${VICE_SRC}/monitor ${VICE_SRC}/printerdrv
	${VICE_SRC}/raster ${VICE_SRC}/rs232drv ${VICE_SRC}/samplerdrv ${VICE_SRC}/serial ${VICE_SRC}/sid
	${VICE_SRC}/tape ${VICE_SRC}/tapeport ${VICE_SRC}/userport ${VICE_SRC}/vdrive ${VICE_SRC}/video ${KVICE_LINUX})

# config.h per build: KVICE's Linux one, plus HAVE_RESID for the reSID build; siddefs.h for reSID
file(READ ${KVICE_LINUX}/include/config.h CFG)
if(M68K_LINUX)
	string(REPLACE "/* #  undef WORDS_BIGENDIAN */" "#  define WORDS_BIGENDIAN 1" CFG "${CFG}")
	string(REPLACE "#define SIZEOF_UNSIGNED_LONG 8" "#define SIZEOF_UNSIGNED_LONG 4" CFG "${CFG}")
	set(ZLIB_SRC "/src/zlib" CACHE PATH "zlib sources, built in for m68k-linux")
	file(GLOB ZLIB_C ${ZLIB_SRC}/adler32.c ${ZLIB_SRC}/crc32.c ${ZLIB_SRC}/deflate.c ${ZLIB_SRC}/inflate.c
		${ZLIB_SRC}/inffast.c ${ZLIB_SRC}/inftrees.c ${ZLIB_SRC}/trees.c ${ZLIB_SRC}/zutil.c ${ZLIB_SRC}/compress.c
		${ZLIB_SRC}/uncompr.c ${ZLIB_SRC}/gzlib.c ${ZLIB_SRC}/gzread.c ${ZLIB_SRC}/gzwrite.c ${ZLIB_SRC}/gzclose.c)
	add_library(zm68k STATIC ${ZLIB_C})
	target_include_directories(zm68k PUBLIC ${ZLIB_SRC})
	target_compile_options(zm68k PRIVATE -O2 -w)
	target_compile_definitions(zm68k PRIVATE HAVE_UNISTD_H=1 Z_HAVE_UNISTD_H=1)
endif()
file(WRITE ${CMAKE_BINARY_DIR}/cfg/config.h "${CFG}")
string(REPLACE "/* #undef HAVE_RESID */ /* KVICE: as the Amiga build */" "#define HAVE_RESID 1" CFGR "${CFG}")
file(WRITE ${CMAKE_BINARY_DIR}/cfg-resid/config.h "${CFGR}")
file(READ ${VICE_SRC}/resid/siddefs.h.in SD)
string(REPLACE "@RESID_INLINING@" "1" SD "${SD}")
string(REPLACE "@RESID_INLINE@" "inline" SD "${SD}")
string(REPLACE "@RESID_BRANCH_HINTS@" "1" SD "${SD}")
string(REPLACE "@NEW_8580_FILTER@" "1" SD "${SD}")
string(REPLACE "@HAVE_BOOL@" "1" SD "${SD}")
string(REPLACE "@HAVE_BUILTIN_EXPECT@" "1" SD "${SD}")
string(REPLACE "@HAVE_LOG1P@" "1" SD "${SD}")
file(WRITE ${CMAKE_BINARY_DIR}/cfg-resid/siddefs.h "${SD}")

# RASTER_CHECK=ON: a copy of raster-changes.h whose add functions report (once) and refuse a change past
# RASTER_CHANGES_MAX instead of writing past the array (diagnosis of the Lykia/Gunship crash, 18 Dec 2026)
option(RASTER_CHECK "bounds-checked raster changes (diagnosis)" OFF)
# m68k-linux (GCC 14): with VICE's own raster-changes.h, Lykia and Gunship crash in raster_changes_apply, and with
# -fno-strict-aliasing Lykia's hash differs from the PC's; no change ever overflows. With the checked copy all ten
# drive_regress games match the PC build. So it's on for M68K_LINUX: the cause (code generation) is still open.
if(M68K_LINUX)
	set(RASTER_CHECK ON CACHE BOOL "bounds-checked raster changes (diagnosis)" FORCE)
endif()
if(RASTER_CHECK)
	file(READ ${VICE_SRC}/raster/raster-changes.h RCH)
	set(RCK "if (changes->count >= RASTER_CHANGES_MAX) { static int said; if (!said) { said = 1; fprintf(stderr, \"raster changes overflow at %u (%s)\\n\", changes->count, __func__); } return; }")
	string(REPLACE "    raster_changes_action_t *action;\n\n    action = changes->actions + changes->count++;"
		"    raster_changes_action_t *action;\n    ${RCK}\n    action = changes->actions + changes->count++;" RCH "${RCH}")
	string(REPLACE "    int j, i = (int)changes->count - 1;\n"
		"    int j, i = (int)changes->count - 1;\n    ${RCK}\n" RCH "${RCH}")
	string(PREPEND RCH "#include <stdio.h>\n")
	file(WRITE ${CMAKE_BINARY_DIR}/rcheck/raster-changes.h "${RCH}")
endif()

function(emu target cfg vicdir)
	add_executable(${target} ${ARGN})
	if(RASTER_CHECK)
		target_include_directories(${target} BEFORE PRIVATE ${CMAKE_BINARY_DIR}/rcheck)
	endif()
	set_property(TARGET ${target} PROPERTY C_STANDARD 11)
	set_property(TARGET ${target} PROPERTY CXX_STANDARD 11)
	target_include_directories(${target} PRIVATE ${CMAKE_BINARY_DIR}/${cfg} ${INC_COMMON} ${VICE_SRC}/${vicdir})
	target_compile_definitions(${target} PRIVATE KVICE_FRAME_CHECKSUM=1 KVICE_LINUX=1 HAVE_CONFIG_H=1
		VICE_DATADIR="${ROMDIR}" VICE_DOCDIR="${KVICE}/doc")
	target_compile_options(${target} PRIVATE -O3 -g -fno-omit-frame-pointer -Wno-unused-parameter -w)
	if(M68K_LINUX)
		target_compile_options(${target} PRIVATE -m68040)
		target_link_libraries(${target} PRIVATE zm68k m pthread dl)
		target_link_options(${target} PRIVATE -static)
	else()
		target_link_libraries(${target} PRIVATE z m pthread dl)
	endif()
endfunction()

emu(x64 cfg vicii ${VICE_COMMON_SRC} ${VICE_X64_SRC})
if(NOT M68K_LINUX)
emu(x64sc cfg viciisc ${VICE_COMMON_SRC} ${VICE_X64SC_SRC})
emu(x64sc-resid cfg-resid viciisc ${VICE_COMMON_SRC} ${VICE_X64SC_SRC} ${RESID_SRC})
emu(x64-resid cfg-resid vicii ${VICE_COMMON_SRC} ${VICE_X64_SRC} ${RESID_SRC})
# reSID's version.cc takes VERSION from VICE's resid/Makefile.am (-DVERSION=...)
set_source_files_properties(${VICE_SRC}/resid/version.cc PROPERTIES COMPILE_DEFINITIONS "VERSION=\"1.0-pre2-vice\"")

# x64-resid-rec: x64-resid whose sound recording also works in warp mode, for the SID listening pack
# (VICE writes the recording device only inside its real-time wait loop, so warp runs record nothing)
file(READ ${VICE_SRC}/sound.c SND)
string(REPLACE "while (!warp_mode_enabled) {" "while (!warp_mode_enabled || snddata.recdev) {" SND "${SND}")
file(WRITE ${CMAKE_BINARY_DIR}/rec/sound.c "${SND}")
set(VICE_COMMON_REC ${VICE_COMMON_SRC})
list(REMOVE_ITEM VICE_COMMON_REC ${VICE_SRC}/sound.c)
emu(x64-resid-rec cfg-resid vicii ${VICE_COMMON_REC} ${CMAKE_BINARY_DIR}/rec/sound.c ${VICE_X64_SRC} ${RESID_SRC})
# x64-resid2x-rec: the same, with reSID run at 2x the output rate and filtered down (resid2x_engine.c,
# switched by AMIC64_SID2X): the high-quality option chosen on 14 Dec 2026
set(RESID2X_SRC ${RESID_SRC})
list(REMOVE_ITEM RESID2X_SRC ${VICE_SRC}/sid/resid.cc)
amic64_sidbox(RESID2X_SRC)
list(APPEND RESID2X_SRC ${CMAKE_CURRENT_SOURCE_DIR}/resid2x_inner.cc ${CMAKE_CURRENT_SOURCE_DIR}/resid2x_engine.c)
emu(x64-resid2x-rec cfg-resid vicii ${VICE_COMMON_REC} ${CMAKE_BINARY_DIR}/rec/sound.c ${VICE_X64_SRC} ${RESID2X_SRC} ${CMAKE_CURRENT_SOURCE_DIR}/../drivesound/log.c)
target_link_options(x64-resid2x-rec PRIVATE -Wl,--wrap=drive_sound_update -Wl,--wrap=drive_sound_head)   # AMIC64_DRVLOG=file (tools/drivesound)
endif()

# x64-app: x64 with AmiC64's own link-time change to VICE (src/amic64/amic64_autostart.c: autostart looks
# once a raster line), for PC checks of what AmiC64 runs (tools/phase2/drive_regress.sh)
emu(x64-app cfg vicii ${VICE_COMMON_SRC} ${VICE_X64_SRC} ${CMAKE_CURRENT_SOURCE_DIR}/../../src/amic64/amic64_autostart.c
	${CMAKE_CURRENT_SOURCE_DIR}/../../src/amic64/amic64_drive.c ${CMAKE_CURRENT_SOURCE_DIR}/../../src/amic64/amic64_autodrive.c
	${CMAKE_CURRENT_SOURCE_DIR}/../../src/amic64/amic64_cartsave.c)
target_compile_definitions(x64-app PRIVATE AMIC64_CARTSAVE)
target_link_options(x64-app PRIVATE -Wl,--wrap=easyflash_crt_attach -Wl,--wrap=easyflash_config_setup -Wl,--wrap=easyflash_detach -Wl,--wrap=easyflash_snapshot_read_module
	-Wl,--wrap=gmod2_crt_attach -Wl,--wrap=gmod2_config_setup -Wl,--wrap=gmod2_detach -Wl,--wrap=gmod2_snapshot_read_module
	-Wl,--wrap=flash040core_store -Wl,--wrap=m93c86_write_select
	-Wl,--wrap=autostart_advance -Wl,--wrap=vsync_do_vsync
	-Wl,--wrap=vdrive_command_execute -Wl,--wrap=serial_iec_bus_open -Wl,--wrap=serial_iec_bus_write -Wl,--wrap=serial_trap_attention -Wl,--wrap=serial_trap_send -Wl,--wrap=serial_trap_receive -Wl,--wrap=kvice_frame_checksum)
# x64-drvtest: x64-app with a script of its own (drive_state_test.c): disk saves before and after state loads
emu(x64-drvtest cfg vicii ${VICE_COMMON_SRC} ${VICE_X64_SRC} ${CMAKE_CURRENT_SOURCE_DIR}/../../src/amic64/amic64_autostart.c
	${CMAKE_CURRENT_SOURCE_DIR}/../../src/amic64/amic64_drive.c ${CMAKE_CURRENT_SOURCE_DIR}/../../src/amic64/amic64_autodrive.c
	${CMAKE_CURRENT_SOURCE_DIR}/drive_state_test.c)
target_include_directories(x64-drvtest PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../../src/amic64)
target_link_options(x64-drvtest PRIVATE -Wl,--wrap=autostart_advance -Wl,--wrap=vsync_do_vsync -Wl,--wrap=kvice_frame_canvas
	-Wl,--wrap=vdrive_command_execute -Wl,--wrap=serial_iec_bus_open -Wl,--wrap=serial_iec_bus_write -Wl,--wrap=serial_trap_attention -Wl,--wrap=serial_trap_send -Wl,--wrap=serial_trap_receive -Wl,--wrap=kvice_frame_checksum)
# AMIC64_ROTX2=ON (test only): the read circuit run twice on demand (src/amic64/amic64_rotx2.c), to check that
# its modes keep the frame hash
option(AMIC64_ROTX2 "test: the True 1541 read circuit run twice (AMIC64_ROTX2=s|2)" OFF)
if(AMIC64_ROTX2)
	target_sources(x64-app PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../../src/amic64/amic64_rotx2.c)
	if(AMIC64_FAST1541)   # AMIC64_CELL=0: VICE's read passes (fast1541's rotation.c only)
		set_property(SOURCE ${FAST1541_DIR}/rotation.c APPEND PROPERTY COMPILE_DEFINITIONS AMIC64_CELL_SWITCH)
	endif()
	target_link_options(x64-app PRIVATE -Wl,--wrap=rotation_rotate_disk)
endif()
