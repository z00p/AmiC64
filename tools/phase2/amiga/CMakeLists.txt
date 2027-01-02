# AmiC64 phase 2: headless 68040 builds of KVICE's VICE 3.10 core for A1200 speed runs.
# No UI, no display, no sound device: the core alone, run with -warp -limitcycles (ends by itself),
# timed by amic64_bench.c, checked against the PC by the frames hash (kvice_framecheck.c).
#   x64          KVICE's fast C64 (as KVICE ships it, but 68040 + FPU)
#   x64sc        cycle-exact C64, FastSID
#   x64sc-resid  cycle-exact C64 + reSID (C++)
#   x64-resid    KVICE's fast C64 + reSID
#   x64-r68k     KVICE's fast C64 + resid-68k (needs -DRESID68K); x64-resid-rec: x64-resid recording in warp
# WSL: cmake -S tools/phase2/amiga -B <build> -DCMAKE_TOOLCHAIN_FILE=<abs path>/m68k-amigaos.cmake \
#        -DKVICE=<kvice> -DZLIB_SRC=<zlib dir>  &&  cmake --build <build> -j8
cmake_minimum_required(VERSION 3.13)
project(AmiC64Phase2Amiga LANGUAGES C CXX)

set(KVICE "" CACHE PATH "KVICE checkout")
set(ZLIB_SRC "" CACHE PATH "zlib sources (local copy from the GCC 16 toolchain build tree)")
option(AMIC64_HARDFLOAT "68040/060 FPU instructions (AmiC64 targets 68040+; KVICE ships soft-float)" ON)
option(AMIC64_FNOFCSE "-fno-function-cse (Emu68 lesson, emu-dev-docs chapter 10)" OFF)
set(VICE_SRC "${KVICE}/src")
set(KVICE_AMIGA "${KVICE}/amiga")

include(${KVICE_AMIGA}/cmake/vice_common_sources.cmake)
include(${KVICE_AMIGA}/cmake/x64_sources.cmake)
# arch/headless copied into the build dir with its archdep.h replaced by KVICE's Amiga one: files there
# include "archdep.h" from their own dir first, so an include-path overlay alone can't reach them
set(ARCHHA ${CMAKE_BINARY_DIR}/archha)
file(COPY ${VICE_SRC}/arch/headless/ DESTINATION ${ARCHHA})
file(WRITE ${ARCHHA}/archdep.h "#include \"${VICE_SRC}/arch/amiga/archdep.h\"\n")
foreach(list_name VICE_COMMON_SRC VICE_X64_SRC)
	list(TRANSFORM ${list_name} REPLACE "${VICE_SRC}/arch/amiga/" "${ARCHHA}/")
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
	${VICE_SRC}/arch/amiga/amiga_div64.c
	${KVICE}/linux/kvice_linux_stubs.c
	${CMAKE_BINARY_DIR}/kvice_framecheck_stdout.c
	${CMAKE_CURRENT_SOURCE_DIR}/amic64_bench.c
	${CMAKE_CURRENT_SOURCE_DIR}/amiga_headless_stubs.c)

include(${CMAKE_CURRENT_SOURCE_DIR}/../drivesound.cmake)   # the 1541's own noises, in place of amiga_nosoundfx.c
include(${CMAKE_CURRENT_SOURCE_DIR}/../upstream.cmake)   # fixes from VICE trunk after 3.10 (off by default)
include(${CMAKE_CURRENT_SOURCE_DIR}/../fast1541.cmake)   # the faster True 1541: patched copies of three drive files
include(${CMAKE_CURRENT_SOURCE_DIR}/../fastcia.cmake)   # the faster CIA timer B: a patched copy of ciacore.c
include(${CMAKE_CURRENT_SOURCE_DIR}/../keyscan.cmake)   # CIA 1 port reads without the matrix walk when no key is down: a patched copy of c64cia1.c
include(${CMAKE_CURRENT_SOURCE_DIR}/../cartfast.cmake)   # cartridge ROM reads without the slot getter calls: patched copies of c64cartmem.c and nine cart files

# AmigaDOS '>' catches stdout only, and libnix printf may lack %llx: a build-dir copy of the
# frames hash code prints to stdout with the hash as two 32-bit halves (same digits as the PC)
file(READ ${KVICE}/linux/kvice_framecheck.c FC)
string(REPLACE "fprintf(stderr," "fprintf(stdout," FC "${FC}")
string(REPLACE "hash %016llx\\n\",\n            frames, (unsigned long long)frames_hash);"
	"hash %08lx%08lx\\n\",\n            frames, (unsigned long)(frames_hash >> 32), (unsigned long)frames_hash); fflush(stdout);" FC "${FC}")
file(WRITE ${CMAKE_BINARY_DIR}/kvice_framecheck_stdout.c "${FC}")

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
	${CMAKE_CURRENT_SOURCE_DIR}/../x64sc_stubs.c)
include(${CMAKE_CURRENT_SOURCE_DIR}/../vicdiv.cmake)   # VIC-II raster position without 64-bit divisions (after the x64sc list)
include(${CMAKE_CURRENT_SOURCE_DIR}/../hotloop.cmake)   # cheaper 6510 loop and VIC-II register paths (after vicdiv)

# KVICE gave the memory handlers (read_func_t / store_func_t in mem.h) register parameters, PARAMREG(d0/d1)
# (paramreg.h, __asm("d0") on the Amiga gcc), and changed c64mem.c to match; upstream c64memsc.c was not
# changed, so a copy in the build dir gets the same signatures for the handlers the tables point at
file(READ ${VICE_SRC}/c64/c64memsc.c MEMSC)
foreach(fn zero_read_dma zero_read chargen_read ram_read mem_dma_read mem_read colorram_read)
	string(REGEX REPLACE "\nuint8_t ${fn}\\(uint16_t addr\\)" "\nuint8_t ${fn}(uint16_t addr PARAMREG(d0))" MEMSC "${MEMSC}")
endforeach()
foreach(fn zero_store_dma zero_store ram_store ram_hi_store mem_dma_store mem_store colorram_store)
	string(REGEX REPLACE "\nvoid ${fn}\\(uint16_t addr, uint8_t value\\)" "\nvoid ${fn}(uint16_t addr PARAMREG(d0), uint8_t value PARAMREG(d1))" MEMSC "${MEMSC}")
endforeach()
file(WRITE ${CMAKE_BINARY_DIR}/c64memsc_paramreg.c "${MEMSC}")
list(REMOVE_ITEM VICE_X64SC_SRC ${VICE_SRC}/c64/c64memsc.c)
list(APPEND VICE_X64SC_SRC ${CMAKE_BINARY_DIR}/c64memsc_paramreg.c)

set(RESID_SRC ${VICE_SRC}/sid/resid.cc)
foreach(f dac envelope extfilt filter8580new pot sid version voice wave)   # filter.cc: the NEW_8580_FILTER=0 alternative
	list(APPEND RESID_SRC ${VICE_SRC}/resid/${f}.cc)
endforeach()
include(${CMAKE_CURRENT_SOURCE_DIR}/../sidbox.cmake)   # SIDBOX_DIR: reSID that can average its voices

file(GLOB ZLIB_C ${ZLIB_SRC}/*.c)
add_library(z STATIC ${ZLIB_C})

set(INC_COMMON
	${VICE_SRC} ${ARCHHA} ${VICE_SRC}/arch/shared ${VICE_SRC}/arch
	${VICE_SRC}/arch/shared/hotkeys ${VICE_SRC}/arch/shared/socketdrv ${VICE_SRC}/arch/shared/sounddrv
	${VICE_SRC}/c64 ${VICE_SRC}/c64/cart ${VICE_SRC}/c64dtv ${VICE_SRC}/plus4 ${VICE_SRC}/core ${VICE_SRC}/core/rtc
	${VICE_SRC}/datasette ${VICE_SRC}/diag ${VICE_SRC}/diskimage ${VICE_SRC}/drive ${VICE_SRC}/drive/iec
	${VICE_SRC}/drive/iec/c64exp ${VICE_SRC}/drive/ieee ${VICE_SRC}/drive/tcbm ${VICE_SRC}/fileio ${VICE_SRC}/fsdevice
	${VICE_SRC}/gfxoutputdrv ${VICE_SRC}/hvsc ${VICE_SRC}/imagecontents ${VICE_SRC}/joyport ${VICE_SRC}/lib
	${VICE_SRC}/lib/p64 ${VICE_SRC}/lib/libzmbv ${VICE_SRC}/lib/md5 ${VICE_SRC}/monitor ${VICE_SRC}/printerdrv
	${VICE_SRC}/raster ${VICE_SRC}/rs232drv ${VICE_SRC}/samplerdrv ${VICE_SRC}/serial ${VICE_SRC}/sid
	${VICE_SRC}/tape ${VICE_SRC}/tapeport ${VICE_SRC}/userport ${VICE_SRC}/vdrive ${VICE_SRC}/video
	${KVICE}/linux ${ZLIB_SRC} ${VICE_SRC}/c64
	# after the headless dir: KVICE's Amiga headers the core includes under AMIGA_COMPILE, infocontrib.h
	${VICE_SRC}/arch/amiga ${KVICE_AMIGA}/include)

# config.h: KVICE's Amiga one (USE_HEADLESSUI, FIXPOINT_ARITHMETIC, FastSID) without its MIDI driver
# (that lives in arch/amiga); the reSID build adds HAVE_RESID. siddefs.h for reSID.
file(READ ${KVICE_AMIGA}/include/config.h CFG)
string(REPLACE "#define HAVE_MIDI /**/" "/* AmiC64 phase 2: no HAVE_MIDI (arch/amiga) */" CFG "${CFG}")
file(WRITE ${CMAKE_BINARY_DIR}/cfg/config.h "${CFG}")
string(REPLACE "#define HAVE_FASTSID /**/" "#define HAVE_FASTSID /**/\n#define HAVE_RESID 1" CFGR "${CFG}")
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
set_source_files_properties(${VICE_SRC}/resid/version.cc PROPERTIES COMPILE_DEFINITIONS "VERSION=\"1.0-pre2-vice\"")

# reSID's filter tables worked out here on the PC instead of at every AmiC64 start (8 s on the A1200,
# 15 Dec 2026): a copy of filter8580new.cc with two calls added (resid_patch.cmake), a host program
# built from that copy (resid_tables_gen.cc) writes the tables packed as C. Anything that fails: a
# warning, and AmiC64 works them out at start-up as before (AMIC64_NO_RESID_TABLES).
set(RT_DIR ${CMAKE_BINARY_DIR}/resid-tables)
set(RT_TOOLS ${CMAKE_CURRENT_SOURCE_DIR}/..)
file(MAKE_DIRECTORY ${RT_DIR})
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${VICE_SRC}/resid/filter8580new.cc
	${VICE_SRC}/resid/filter8580new.h ${RT_TOOLS}/resid_patch.cmake ${RT_TOOLS}/resid_tables_gen.cc
	${RT_TOOLS}/resid_tables_hook.h ${RT_TOOLS}/resid_tables_format.h)
execute_process(COMMAND ${CMAKE_COMMAND} -DIN=${VICE_SRC}/resid/filter8580new.cc
	-DOUT=${RT_DIR}/filter8580new_amic64.cc -P ${RT_TOOLS}/resid_patch.cmake RESULT_VARIABLE rt_rc)
if(rt_rc)
	message(FATAL_ERROR "resid_patch.cmake failed")
endif()
find_program(HOST_CXX NAMES c++ g++)
set(rt_rc 1)
if(HOST_CXX)
	execute_process(COMMAND ${HOST_CXX} -O2 -w -DRESID_TABLES_GEN -I${CMAKE_BINARY_DIR}/cfg-resid -I${VICE_SRC}/resid
		-I${RT_TOOLS} ${RT_DIR}/filter8580new_amic64.cc ${VICE_SRC}/resid/dac.cc ${RT_TOOLS}/resid_tables_gen.cc
		-o ${RT_DIR}/resid_tables_gen -lz RESULT_VARIABLE rt_rc)
	if(NOT rt_rc)
		execute_process(COMMAND ${RT_DIR}/resid_tables_gen ${RT_DIR}/resid_tables.c ${RT_DIR}/resid_tables.raw
			RESULT_VARIABLE rt_rc)
	endif()
endif()
if(rt_rc)
	message(WARNING "reSID filter tables not made (host C++ compiler and zlib needed): AmiC64 will work them out at start-up")
	set(RT_SRC)
	set(RT_DEFS AMIC64_NO_RESID_TABLES=1)
else()
	set(RT_SRC ${RT_DIR}/resid_tables.c)
	set(RT_DEFS)
endif()
set_source_files_properties(${RT_DIR}/filter8580new_amic64.cc PROPERTIES
	INCLUDE_DIRECTORIES "${VICE_SRC}/resid;${RT_TOOLS}" COMPILE_DEFINITIONS "${RT_DEFS}")

set(CPUOPT -m68040 -noixemul)
if(AMIC64_HARDFLOAT)
	list(APPEND CPUOPT -mhard-float)
else()
	list(APPEND CPUOPT -msoft-float)
endif()
# the emulation's optimisation flags: KVICE's own by default. The cold files (COLD_SRC) always keep KVICE's.
set(AMIC64_OPT "-O3 -fno-expensive-optimizations -freorder-blocks-algorithm=simple" CACHE STRING "Optimisation flags of the hot code")
separate_arguments(AMIC64_OPT_LIST UNIX_COMMAND "${AMIC64_OPT}")
set(OPT ${AMIC64_OPT_LIST} -fomit-frame-pointer -w)
# self-tuning (PGO, 24 Dec 2026; recipe: emu-dev-docs chapter 10). GEN: test builds that write each source
# file's branch counts to that directory on the Amiga (it must hold the same tree of drawers). USE: the
# directory here with the .gcda files, laid out as CMake lays out the objects.
set(AMIC64_PGO_GEN "" CACHE STRING "Test builds: write a profile to this directory on the Amiga")
set(AMIC64_PGO_USE "" CACHE STRING "Compile with the profile in this directory")
set(GCOV_LIB)
if(AMIC64_PGO_GEN)
	list(APPEND OPT -fprofile-generate=${AMIC64_PGO_GEN})
	set(GCOV_LIB /opt/amiga/lib/gcc/m68k-amigaos/6.5.0b/libm020/libgcov.a)   # not linked by itself for this multilib
elseif(AMIC64_PGO_USE)
	file(GLOB_RECURSE pgo_found ${AMIC64_PGO_USE}/CMakeFiles/*/maincpu*.gcda ${AMIC64_PGO_USE}/CMakeFiles/*/c64cpu*.gcda)
	if(NOT pgo_found)   # gcc says nothing about a missing profile and builds slow code
		message(FATAL_ERROR "AMIC64_PGO_USE: no profile in ${AMIC64_PGO_USE}")
	endif()
	list(APPEND OPT -fprofile-use=${AMIC64_PGO_USE} -fprofile-correction -fno-unroll-loops -fno-peel-loops)
endif()
# test builds: move all the code by this many bytes. Emu68's speed depends on where hot code lands, so a gain
# of a few per cent has to hold at several shifts.
set(AMIC64_SHIFT 0 CACHE STRING "Test builds: bytes of padding before the code")
set(SHIFT_SRC)
if(AMIC64_SHIFT GREATER 0)
	file(WRITE ${CMAKE_BINARY_DIR}/shift.s "\t.text\n\t.globl _amic64_shift\n_amic64_shift:\n\t.space ${AMIC64_SHIFT}\n")
	enable_language(ASM)
	set(SHIFT_SRC ${CMAKE_BINARY_DIR}/shift.s)
endif()
if(AMIC64_FNOFCSE)
	list(APPEND OPT -fno-function-cse)
endif()
target_compile_options(z PRIVATE -O2 ${CPUOPT} -w)

# the Amiga archdep.h (AMIGA_COMPILE file-system bits, 1x VIC-II size as KVICE) ahead of the headless one
file(WRITE ${CMAKE_BINARY_DIR}/overlay/archdep.h "#include \"${VICE_SRC}/arch/amiga/archdep.h\"\n")

function(emu target cfg vicdir)
	add_executable(${target} ${SHIFT_SRC} ${ARGN})
	set_property(TARGET ${target} PROPERTY C_STANDARD 11)
	target_include_directories(${target} PRIVATE ${CMAKE_BINARY_DIR}/${cfg} ${CMAKE_BINARY_DIR}/overlay ${INC_COMMON} ${VICE_SRC}/${vicdir})
	# VICE_DATADIR "PROGDIR:": the ROMs in PROGDIR:C64 and PROGDIR:DRIVES (as KVICE)
	target_compile_definitions(${target} PRIVATE KVICE_FRAME_CHECKSUM=1 HAVE_CONFIG_H=1
		VICE_DATADIR="PROGDIR:" VICE_DOCDIR="PROGDIR:")
	target_compile_options(${target} PRIVATE ${OPT} ${CPUOPT})
	target_link_options(${target} PRIVATE ${CPUOPT})
	target_link_libraries(${target} PRIVATE z m ${GCOV_LIB})
endfunction()

emu(x64 cfg vicii ${VICE_COMMON_SRC} ${VICE_X64_SRC})
emu(x64sc cfg viciisc ${VICE_COMMON_SRC} ${VICE_X64SC_SRC})
emu(x64sc-resid cfg-resid viciisc ${VICE_COMMON_SRC} ${VICE_X64SC_SRC} ${RESID_SRC})
emu(x64-resid cfg-resid vicii ${VICE_COMMON_SRC} ${VICE_X64_SRC} ${RESID_SRC})

# x64-r68k: KVICE's fast C64 with resid-68k (68k assembler reSID 0.16) in place of VICE's reSID;
# -residsamp 0 fast16, 1 interpolate14, 2 oversample2x16, 3 oversample4x16 (resid68k_engine.c).
# Its sound.c copy also records in warp mode (-soundrecdev wav), as the PC x64-resid-rec.
set(RESID68K "" CACHE PATH "resid-68k checkout (read only)")
find_program(VASM vasmm68k_mot HINTS /opt/amiga/bin)
set(NDK_INC "/opt/amiga/m68k-amigaos/ndk-include" CACHE PATH "NDK assembler includes (exec/types.i)")
if(RESID68K)
	add_custom_command(OUTPUT ${CMAKE_BINARY_DIR}/resid68k_glue.o
		COMMAND ${VASM} -Faout -m68040 -quiet -I${RESID68K} -I${NDK_INC}
			-o ${CMAKE_BINARY_DIR}/resid68k_glue.o ${CMAKE_CURRENT_SOURCE_DIR}/resid68k_glue.s
		DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/resid68k_glue.s ${RESID68K}/resid-68k.s ${RESID68K}/resid-68k.i
		WORKING_DIRECTORY ${RESID68K})
	file(READ ${VICE_SRC}/sound.c SND)
	string(REPLACE "while (!warp_mode_enabled) {" "while (!warp_mode_enabled || snddata.recdev) {" SND "${SND}")
	# sound_open runs again without closing the recorder; Linux lets the file be opened twice, but
	# AmigaDOS locks it, so the second open failed and the recording stopped: close it first
	string(REPLACE "    if (rdev) {\n        if (rdev == pdev) {"
		"    if (rdev) {\n        sounddev_close(&snddata.recdev);\n        if (rdev == pdev) {" SND "${SND}")
	file(WRITE ${CMAKE_BINARY_DIR}/rec/sound.c "${SND}")
	set(VICE_COMMON_REC ${VICE_COMMON_SRC})
	list(REMOVE_ITEM VICE_COMMON_REC ${VICE_SRC}/sound.c)
	emu(x64-r68k cfg-resid vicii ${VICE_COMMON_REC} ${CMAKE_BINARY_DIR}/rec/sound.c ${VICE_X64_SRC}
		${CMAKE_CURRENT_SOURCE_DIR}/resid68k_engine.c ${CMAKE_BINARY_DIR}/resid68k_glue.o)
	# VICE's reSID with the same recording sound.c: the 68k reference for the same runs
	emu(x64-resid-rec cfg-resid vicii ${VICE_COMMON_REC} ${CMAKE_BINARY_DIR}/rec/sound.c ${VICE_X64_SRC} ${RESID_SRC})
	# reSID at 2x the output rate, filtered down (../resid2x_engine.c, AMIC64_SID2X): the HQ option
	set(RESID2X_SRC ${RESID_SRC})
	list(REMOVE_ITEM RESID2X_SRC ${VICE_SRC}/sid/resid.cc)
	amic64_sidbox(RESID2X_SRC)
	list(APPEND RESID2X_SRC ${CMAKE_CURRENT_SOURCE_DIR}/../resid2x_inner.cc ${CMAKE_CURRENT_SOURCE_DIR}/../resid2x_engine.c)
	emu(x64-resid2x-rec cfg-resid vicii ${VICE_COMMON_REC} ${CMAKE_BINARY_DIR}/rec/sound.c ${VICE_X64_SRC} ${RESID2X_SRC})
endif()

# AmiC64 itself (phase 3 bring-up, 14 Dec 2026): VICE's x64 + reSID (normal, and the 2x high-quality
# option through AMIC64_SID2X) on Arnold's Amiga layer: AGA or RTG screen, Paula or AHI sound, joystick.
# src/amic64 replaces the headless video.c, vsyncarch.c and main.c; src/amiga is Arnold's layer
# (src/amiga/SOURCE.txt), built as a library with Arnold's own flags.
set(AMIC64_SRC_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../../../src)
set(AL ${AMIC64_SRC_DIR}/amiga)
# the build's date and time (the menu's title bar, the log): __DATE__ in a file that is touched, so compiled,
# at every build. In amiga_menu.c it was the day that file last changed ("built Dec 20" on 23 Dec 2026)
file(WRITE ${CMAKE_BINARY_DIR}/app/built.c "const char Sys_Built[] = __DATE__ \" \" __TIME__;\n")
add_custom_target(built_now COMMAND ${CMAKE_COMMAND} -E touch ${CMAKE_BINARY_DIR}/app/built.c)
add_library(amigalayer STATIC ${CMAKE_BINARY_DIR}/app/built.c ${AL}/amiga_sys.c ${AL}/amiga_audio.c ${AL}/amiga_audrec.c ${AL}/amiga_joy.c ${AL}/amiga_unipad.c ${AL}/screenshot.c
	${AL}/amiga_menu.c ${AL}/amiga_bigmenu.c ${AL}/amiga_bigdata.c ${AL}/amiga_logo.c ${AL}/amiga_wb.c ${AL}/amiga_keymap.c ${AL}/keymaplogic.c
	${AL}/rtgfw/src/rtgfw.c ${AL}/rtgfw/src/rtg_conv.c ${AL}/rtgfw/src/rtg_mode.c)
add_dependencies(amigalayer built_now)
target_include_directories(amigalayer PRIVATE ${AL} ${AL}/rtgfw/src ${AL}/rtgfw/include)
target_compile_definitions(amigalayer PRIVATE SOUNDMENU)
target_compile_options(amigalayer PRIVATE ${CPUOPT} -O2 -fomit-frame-pointer -fcommon -w)
set_source_files_properties(${AL}/amiga_sys.c ${AL}/amiga_audio.c ${AL}/amiga_audrec.c ${AL}/amiga_joy.c ${AL}/amiga_unipad.c ${AL}/screenshot.c
	${AL}/amiga_menu.c ${AL}/amiga_bigmenu.c ${AL}/amiga_bigdata.c ${AL}/amiga_logo.c ${AL}/amiga_wb.c ${AL}/amiga_keymap.c ${AL}/keymaplogic.c
	PROPERTIES COMPILE_OPTIONS "-std=gnu89")
set_source_files_properties(${AL}/rtgfw/src/rtgfw.c ${AL}/rtgfw/src/rtg_conv.c ${AL}/rtgfw/src/rtg_mode.c
	PROPERTIES COMPILE_OPTIONS "-std=gnu99")
set(APP_COMMON ${VICE_COMMON_SRC})
list(REMOVE_ITEM APP_COMMON ${ARCHHA}/video.c ${ARCHHA}/vsyncarch.c ${ARCHHA}/main.c ${ARCHHA}/uistatusbar.c
	${CMAKE_BINARY_DIR}/kvice_framecheck_stdout.c)   # uistatusbar.c: src/amic64/amic64_status.c (the drive light)
# Old Magic Desk 16K files (SNK vs Capcom) carry the unofficial CRT ID 79, which VICE gives to
# Hyper-BASIC (8 chips of 8K). VICE has Magic Desk 16K as ID 85 (magicdesk16.c): a 79 whose first chip
# is 16K is read as 85, as Denise and TeensyROM do. Hyper-BASIC files are unchanged. (16 Dec 2026)
file(READ ${VICE_SRC}/crt.c CRTC)
set(CRT_OLD "        fseek(fd, skip, SEEK_CUR); /* skip the rest */\n")
string(FIND "${CRTC}" "${CRT_OLD}" CRT_AT)
if(CRT_AT LESS 0)
	message(FATAL_ERROR "crt.c: the Magic Desk 16K patch point is missing")
endif()
string(REPLACE "${CRT_OLD}" "${CRT_OLD}\
        if (header->type == CARTRIDGE_HYPERBASIC && header->machine == VICE_MACHINE_C64) {\n\
            uint8_t chip[16];\n\
            size_t n = fread(chip, 1, sizeof(chip), fd);\n\
            if (n == sizeof(chip) && memcmp(chip, \"CHIP\", 4) == 0 && util_be_buf_to_word(&chip[0x0e]) == 0x4000) {\n\
                header->type = CARTRIDGE_MAGIC_DESK_16;\n\
                log_message(LOG_DEFAULT, \"CRT ID 79 with 16K banks: read as Magic Desk 16K (85)\");\n\
            }\n\
            fseek(fd, -(long)n, SEEK_CUR);\n\
        }\n" CRTC "${CRTC}")
file(WRITE ${CMAKE_BINARY_DIR}/app/crt.c "${CRTC}")
list(REMOVE_ITEM APP_COMMON ${VICE_SRC}/crt.c)
list(APPEND APP_COMMON ${CMAKE_BINARY_DIR}/app/crt.c)
set(APP_RESID ${RESID_SRC})
list(REMOVE_ITEM APP_RESID ${VICE_SRC}/sid/resid.cc ${VICE_SRC}/resid/filter8580new.cc)
amic64_sidbox(APP_RESID)
list(APPEND APP_RESID ${RT_DIR}/filter8580new_amic64.cc ${RT_SRC})
list(APPEND APP_RESID ${CMAKE_CURRENT_SOURCE_DIR}/../resid2x_inner.cc ${CMAKE_CURRENT_SOURCE_DIR}/../resid2x_engine.c)
# VICE's cold code built for size (15 Dec 2026): AmigaDOS loads the whole program at every start, and
# over the NAS that was 1.2 s for 4.9 MB (Arnold: 0.2 s). Cold: what no frame of a normal game runs
# (monitor, printers, the CP/M and other special cartridges, other drive types, RTCs, samplers...).
# The CPU, VIC-II, CIAs, SID, the 1541's CPU and VIAs, the tape and the game cartridges stay -O3.
set(COLD_SRC)
foreach(pat monitor/*.c printerdrv/*.c gfxoutputdrv/*.c core/rtc/*.c userport/*.c samplerdrv/*.c
		lib/p64/*.c lib/libzmbv/*.c fsdevice/*.c vdrive/*.c drive/ieee/*.c tapeport/*.c rs232drv/*.c
		imagecontents/*.c diskimage/*.c hvsc/*.c c64/cart/*.c joyport/*.c core/fmopl.c
		drive/drivecpu65c02.c info.c)
	file(GLOB g ${VICE_SRC}/${pat})
	list(APPEND COLD_SRC ${g})
endforeach()
foreach(hot c64/cart/c64cartmem.c c64/cart/c64carthooks.c c64/cart/generic.c c64/cart/easyflash.c
		c64/cart/flash040core.c c64/cart/ocean.c c64/cart/magicdesk.c c64/cart/magicdesk16.c c64/cart/gmod2.c c64/cart/funplay.c
		c64/cart/c64-generic.c joyport/joystick.c joyport/joyport.c)
	list(REMOVE_ITEM COLD_SRC ${VICE_SRC}/${hot})
endforeach()
set_property(SOURCE ${COLD_SRC} APPEND PROPERTY COMPILE_OPTIONS -Os -fno-expensive-optimizations -freorder-blocks-algorithm=simple)
if(AMIC64_PGO_GEN)   # no counts for the cold files: each .gcda takes ~0.2 s to write on the A1200
	file(GLOB pgo_none ${ARCHHA}/*.c ${VICE_SRC}/arch/shared/*.c ${VICE_SRC}/arch/shared/*/*.c ${VICE_SRC}/joyport/*.c ${ZLIB_SRC}/*.c)
	set_property(SOURCE ${COLD_SRC} ${pgo_none} APPEND PROPERTY COMPILE_OPTIONS -fno-profile-arcs -fno-profile-values)
endif()
# reSID (20 Dec 2026, tools/sidbench): its asserts off and GCC's expensive optimisations back on, for
# reSID only. On the A1200 that is 11-24% off reSID's time (6581 at the HQ rate: 1,575 -> 1,395 us a
# C64 frame; 8580: 2,033 -> 1,735), and the output is the same sample for sample (sidbench's hash, both
# models, both rates). The rest of AmiC64 keeps -fno-expensive-optimizations.
set_property(SOURCE ${APP_RESID} APPEND PROPERTY COMPILE_OPTIONS -fexpensive-optimizations)
set_property(SOURCE ${APP_RESID} APPEND PROPERTY COMPILE_DEFINITIONS NDEBUG)
amic64_sidbox_flags()
add_executable(AmiC64 ${SHIFT_SRC} ${APP_COMMON} ${VICE_X64_SRC} ${APP_RESID}
	${AMIC64_SRC_DIR}/amic64/amic64_host.c ${AMIC64_SRC_DIR}/amic64/amic64_main.c
	${AMIC64_SRC_DIR}/amic64/amic64_ui.c ${AMIC64_SRC_DIR}/amic64/amic64_status.c ${AMIC64_SRC_DIR}/amic64/amic64_diskcache.c
	${AMIC64_SRC_DIR}/amic64/amic64_gb64.c ${AMIC64_SRC_DIR}/amic64/amic64_autostart.c ${AMIC64_SRC_DIR}/amic64/amic64_autodrive.c
	${AMIC64_SRC_DIR}/amic64/amic64_drive.c ${AMIC64_SRC_DIR}/amic64/amic64_split.c ${AMIC64_SRC_DIR}/amic64/amic64_cartsave.c ${AMIC64_SRC_DIR}/amic64/amic64_zip.c)
set_property(TARGET AmiC64 PROPERTY C_STANDARD 11)
target_include_directories(AmiC64 PRIVATE ${CMAKE_BINARY_DIR}/cfg-resid ${CMAKE_BINARY_DIR}/overlay ${INC_COMMON}
	${VICE_SRC}/vicii ${AL})
target_compile_definitions(AmiC64 PRIVATE HAVE_CONFIG_H=1 AMIC64_APP=1 SOUNDMENU VICE_DATADIR="PROGDIR:" VICE_DOCDIR="PROGDIR:")
set(AMIC64_TESTNAME "" CACHE STRING "A test build's name, shown in the menu's title bar (empty: a release)")
if(AMIC64_TESTNAME)
	set_property(SOURCE ${AL}/amiga_menu.c APPEND PROPERTY COMPILE_DEFINITIONS AMIC64_TESTNAME="${AMIC64_TESTNAME}")
endif()
# The exact SID on Emu68's PowerPC (../../../src/ppcsid, 1 Jan 2027): reSID once more, as a PowerPC program inside AmiC64. Without a
# PowerPC g++ (Debian/Ubuntu: g++-powerpc-linux-gnu) AmiC64 is built without it and the menu's Exact stays off.
option(AMIC64_PPC "SID quality Exact, on Emu68's PowerPC" ON)
set(PPCSID_DIR ${AMIC64_SRC_DIR}/ppcsid)
find_program(PPC_GXX powerpc-linux-gnu-g++ NO_CMAKE_FIND_ROOT_PATH)
if(AMIC64_PPC AND PPC_GXX)
	if(AMIC64_SIDBOX)
		set(PPC_RESID ${SIDBOX_DIR})
	else()
		set(PPC_RESID ${VICE_SRC}/resid)
	endif()
	set(PPC_BLOB ${CMAKE_BINARY_DIR}/ppcsid.bin)
	file(GLOB PPC_DEPS ${PPCSID_DIR}/* ${PPCSID_DIR}/shadow/*)
	list(FILTER PPC_DEPS EXCLUDE REGEX "shadow$")
	set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${PPC_DEPS})
	execute_process(COMMAND bash ${PPCSID_DIR}/build_ppc.sh ${CMAKE_BINARY_DIR}/cfg-resid ${PPC_RESID} ${RT_DIR} ${PPC_BLOB} ${CMAKE_BINARY_DIR}/ppcsid
		RESULT_VARIABLE ppc_rc)
	if(ppc_rc)
		message(FATAL_ERROR "src/ppcsid/build_ppc.sh failed (-DAMIC64_PPC=OFF builds without the exact SID)")
	endif()
	target_sources(AmiC64 PRIVATE ${PPCSID_DIR}/ppcsid_68k.c ${PPCSID_DIR}/ppcsid_engine.c)
	set_source_files_properties(${PPCSID_DIR}/ppcsid_68k.c PROPERTIES COMPILE_DEFINITIONS "PPCSID_BLOB=\"${PPC_BLOB}\"" OBJECT_DEPENDS ${PPC_BLOB})
	target_include_directories(AmiC64 PRIVATE ${PPCSID_DIR})
	target_compile_definitions(AmiC64 PRIVATE AMIC64_PPC=1)
	option(AMIC64_SIDSUM "test only: a checksum of the SID's samples in the log, every second" OFF)
	if(AMIC64_SIDSUM)
		set_property(SOURCE ${PPCSID_DIR}/ppcsid_engine.c APPEND PROPERTY COMPILE_DEFINITIONS AMIC64_SIDSUM)
	endif()
else()
	message(STATUS "AmiC64 without the exact SID on the PPC")
endif()
target_compile_options(AmiC64 PRIVATE ${OPT} ${CPUOPT})
target_link_options(AmiC64 PRIVATE ${CPUOPT} -Wl,--wrap=setvbuf -Wl,--wrap=sysfile_load -Wl,--wrap=fopen -Wl,--wrap=zfile_fopen -Wl,--wrap=zfile_fclose   # amic64_main.c
	-Wl,--wrap=autostart_advance    # amic64_autostart.c
	-Wl,--wrap=vdrive_command_execute -Wl,--wrap=serial_iec_bus_open -Wl,--wrap=serial_iec_bus_write -Wl,--wrap=serial_trap_attention -Wl,--wrap=serial_trap_send -Wl,--wrap=serial_trap_receive   # amic64_autodrive.c
	-Wl,--wrap=easyflash_crt_attach -Wl,--wrap=easyflash_config_setup -Wl,--wrap=easyflash_detach -Wl,--wrap=easyflash_snapshot_read_module
	-Wl,--wrap=gmod2_crt_attach -Wl,--wrap=gmod2_config_setup -Wl,--wrap=gmod2_detach -Wl,--wrap=gmod2_snapshot_read_module
	-Wl,--wrap=flash040core_store -Wl,--wrap=m93c86_write_select   # amic64_cartsave.c
	-Wl,--wrap=read_joyport_dig     # amic64_host.c
	-Wl,--wrap=alarm_new -Wl,--wrap=tick_now -Wl,--wrap=sound_flush)           # amic64_split.c (AMIC64_SPLIT only)
target_link_libraries(AmiC64 PRIVATE amigalayer z m ${GCOV_LIB})
option(AMIC64_DRIVESPLIT "Test builds: AMIC64_SPLIT also times the True 1541 (drivecpu_execute, rotation_rotate_disk)" OFF)
option(AMIC64_ROTX2 "Test builds: the True 1541 read circuit run twice on demand, AMIC64_ROTX2=s|2 (amic64_rotx2.c)" OFF)
if(AMIC64_ROTX2 AND AMIC64_DRIVESPLIT)
	message(FATAL_ERROR "AMIC64_ROTX2 and AMIC64_DRIVESPLIT both wrap rotation_rotate_disk: pick one")
endif()
if(AMIC64_ROTX2)
	target_sources(AmiC64 PRIVATE ${AMIC64_SRC_DIR}/amic64/amic64_rotx2.c)
	if(AMIC64_FAST1541)   # AMIC64_CELL=0: VICE's read passes (fast1541's rotation.c only)
		set_property(SOURCE ${FAST1541_DIR}/rotation.c APPEND PROPERTY COMPILE_DEFINITIONS AMIC64_CELL_SWITCH)
	endif()
	target_link_options(AmiC64 PRIVATE -Wl,--wrap=rotation_rotate_disk)
endif()
option(AMIC64_DRVBENCH "Test builds: AMIC64_DRVBENCH=n times the 1541's CPU at frame n, then quits (amic64_drvbench.c)" OFF)
if(AMIC64_DRVBENCH)
	target_sources(AmiC64 PRIVATE ${AMIC64_SRC_DIR}/amic64/amic64_drvbench.c)
	target_link_options(AmiC64 PRIVATE -Wl,--wrap=drive_cpu_execute_all)
endif()
if(AMIC64_DRIVESPLIT)
	set_property(SOURCE ${AMIC64_SRC_DIR}/amic64/amic64_split.c APPEND PROPERTY COMPILE_DEFINITIONS AMIC64_DRIVESPLIT)
	target_link_options(AmiC64 PRIVATE -Wl,--wrap=drivecpu_execute -Wl,--wrap=rotation_rotate_disk)
endif()

