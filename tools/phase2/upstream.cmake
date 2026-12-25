# Fixes from VICE trunk after 3.10 (upstream.py): patched copies of KVICE's core/ciacore.c, drive/iec/via1d1541.c,
# drive/rotation.c, interrupt.c (KVICE's lost event clock) and joyport/joystick.c (no random stick delay) in the build dir. fastcia.py and fast1541.py take the CIA and rotation copies as their base
# (AMIC64_UP_ARGS = --up <dir>); with either of them off, the copy itself takes the original's place here.
# KVICE stays as it is. Include before fast1541.cmake and fastcia.cmake, after the source lists are complete.
option(AMIC64_UPSTREAM "fixes from VICE trunk after 3.10: CIA, 1541 VIA1 port B, rotation snapshot (upstream.py); on since 1.2 (17 Dec 2026)" ON)
set(AMIC64_UP_ARGS "")
if(AMIC64_UPSTREAM)
	find_program(AMIC64_PYTHON3 python3 NO_CMAKE_FIND_ROOT_PATH)
	if(NOT AMIC64_PYTHON3)
		message(FATAL_ERROR "AMIC64_UPSTREAM needs python3 on the build host (or -DAMIC64_UPSTREAM=OFF)")
	endif()
	set(UPSTREAM_DIR ${CMAKE_BINARY_DIR}/upstream)
	execute_process(COMMAND ${AMIC64_PYTHON3} -I ${CMAKE_CURRENT_LIST_DIR}/upstream.py ${VICE_SRC} ${UPSTREAM_DIR}
		RESULT_VARIABLE UPSTREAM_RC)
	if(NOT UPSTREAM_RC EQUAL 0)
		message(FATAL_ERROR "upstream.py failed: KVICE's files changed? (-DAMIC64_UPSTREAM=OFF builds without)")
	endif()
	set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_CURRENT_LIST_DIR}/upstream.py
		${VICE_SRC}/core/ciacore.c ${VICE_SRC}/drive/iec/via1d1541.c ${VICE_SRC}/drive/rotation.c
		${VICE_SRC}/interrupt.c ${VICE_SRC}/joyport/joystick.c)
	set(AMIC64_UP_ARGS --up ${UPSTREAM_DIR})
	# fastcia / fast1541 not yet declared on a first configure: their default is ON
	set(UPSTREAM_FILES drive/iec/via1d1541.c interrupt.c joyport/joystick.c)
	if(DEFINED AMIC64_FASTCIA AND NOT AMIC64_FASTCIA)
		list(APPEND UPSTREAM_FILES core/ciacore.c)
	endif()
	if(DEFINED AMIC64_FAST1541 AND NOT AMIC64_FAST1541)
		list(APPEND UPSTREAM_FILES drive/rotation.c)
	endif()
	foreach(f ${UPSTREAM_FILES})
		set(UPSTREAM_FOUND 0)
		foreach(list_name VICE_COMMON_SRC VICE_X64_SRC)
			list(FIND ${list_name} ${VICE_SRC}/${f} UPSTREAM_AT)
			if(NOT UPSTREAM_AT LESS 0)
				list(REMOVE_ITEM ${list_name} ${VICE_SRC}/${f})
				list(APPEND ${list_name} ${UPSTREAM_DIR}/${f})
				set(UPSTREAM_FOUND 1)
			endif()
		endforeach()
		if(NOT UPSTREAM_FOUND)
			message(FATAL_ERROR "upstream: ${f} is not in VICE_COMMON_SRC or VICE_X64_SRC")
		endif()
	endforeach()
endif()
