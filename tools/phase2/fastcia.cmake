# AmiC64's faster CIA (fastcia.py): a build-dir copy of KVICE's core/ciacore.c takes the place of the original
# in VICE_COMMON_SRC (or VICE_X64_SRC). Timer B leaves out its idle underflow alarms, as VICE does for timer A;
# exact to the cycle (see fastcia.py). KVICE stays as it is.
# Include after the source lists are complete and before anything copies them.
option(AMIC64_FASTCIA "faster CIA timer B (patched copy of KVICE's ciacore.c, same emulation)" ON)
if(AMIC64_FASTCIA)
	find_program(AMIC64_PYTHON3 python3 NO_CMAKE_FIND_ROOT_PATH)
	if(NOT AMIC64_PYTHON3)
		message(FATAL_ERROR "AMIC64_FASTCIA needs python3 on the build host (or -DAMIC64_FASTCIA=OFF)")
	endif()
	set(FASTCIA_DIR ${CMAKE_BINARY_DIR}/fastcia)
	execute_process(COMMAND ${AMIC64_PYTHON3} -I ${CMAKE_CURRENT_LIST_DIR}/fastcia.py ${AMIC64_UP_ARGS} ${VICE_SRC} ${FASTCIA_DIR}
		RESULT_VARIABLE FASTCIA_RC)
	if(NOT FASTCIA_RC EQUAL 0)
		message(FATAL_ERROR "fastcia.py failed: KVICE's ciacore.c changed? (-DAMIC64_FASTCIA=OFF builds without)")
	endif()
	set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_CURRENT_LIST_DIR}/fastcia.py ${CMAKE_CURRENT_LIST_DIR}/upstream.py
		${VICE_SRC}/core/ciacore.c ${VICE_SRC}/core/ciatimer.h)
	set(FASTCIA_FOUND 0)
	foreach(list_name VICE_COMMON_SRC VICE_X64_SRC)
		list(FIND ${list_name} ${VICE_SRC}/core/ciacore.c FASTCIA_AT)
		if(NOT FASTCIA_AT LESS 0)
			list(REMOVE_ITEM ${list_name} ${VICE_SRC}/core/ciacore.c)
			list(APPEND ${list_name} ${FASTCIA_DIR}/ciacore.c)
			set(FASTCIA_FOUND 1)
		endif()
	endforeach()
	if(NOT FASTCIA_FOUND)
		message(FATAL_ERROR "fastcia: core/ciacore.c is not in VICE_COMMON_SRC or VICE_X64_SRC")
	endif()
endif()
