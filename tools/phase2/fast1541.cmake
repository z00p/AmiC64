# AmiC64's faster True 1541 (fast1541.py): build-dir copies of KVICE's drive/rotation.c, drive/iec/memiec.c
# and drive/drivecpu.c (with its own 6510core_drive.c) take the place of the originals in VICE_COMMON_SRC.
# Same emulation bit for bit, fewer instructions: see fast1541.py. KVICE stays as it is.
# Include after VICE_COMMON_SRC is complete and before anything copies it.
option(AMIC64_FAST1541 "faster True 1541 (patched copies of three KVICE drive files, same emulation)" ON)
if(AMIC64_FAST1541)
	find_program(AMIC64_PYTHON3 python3 NO_CMAKE_FIND_ROOT_PATH)
	if(NOT AMIC64_PYTHON3)
		message(FATAL_ERROR "AMIC64_FAST1541 needs python3 on the build host (or -DAMIC64_FAST1541=OFF)")
	endif()
	set(FAST1541_DIR ${CMAKE_BINARY_DIR}/fast1541)
	# test builds only: a fast1541.py test mode (stats, shadow, lockstep... see fast1541.py)
	set(AMIC64_FAST1541_MODE "" CACHE STRING "test only: fast1541.py test mode (empty for a normal build)")
	execute_process(COMMAND ${AMIC64_PYTHON3} -I ${CMAKE_CURRENT_LIST_DIR}/fast1541.py ${AMIC64_UP_ARGS} ${VICE_SRC} ${FAST1541_DIR}
		${AMIC64_FAST1541_MODE}
		RESULT_VARIABLE FAST1541_RC)
	if(NOT FAST1541_RC EQUAL 0)
		message(FATAL_ERROR "fast1541.py failed: KVICE's drive files changed? (-DAMIC64_FAST1541=OFF builds without)")
	endif()
	set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_CURRENT_LIST_DIR}/fast1541.py ${CMAKE_CURRENT_LIST_DIR}/upstream.py
		${VICE_SRC}/drive/rotation.c ${VICE_SRC}/drive/iec/memiec.c ${VICE_SRC}/drive/drivecpu.c ${VICE_SRC}/6510core.c)
	foreach(f drive/rotation.c drive/iec/memiec.c drive/drivecpu.c)
		list(FIND VICE_COMMON_SRC ${VICE_SRC}/${f} FAST1541_AT)
		if(FAST1541_AT LESS 0)
			message(FATAL_ERROR "fast1541: ${f} is not in VICE_COMMON_SRC")
		endif()
		list(REMOVE_ITEM VICE_COMMON_SRC ${VICE_SRC}/${f})
		get_filename_component(FAST1541_NAME ${f} NAME)
		list(APPEND VICE_COMMON_SRC ${FAST1541_DIR}/${FAST1541_NAME})
	endforeach()
endif()
