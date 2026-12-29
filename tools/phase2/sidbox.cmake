# AmiC64's averaged SID voices (sidbox.py): a build-dir copy of reSID whose fast mode can average each voice
# over the step, turned on by resid2x_engine.c's mode 4 (the Sound menu's high quality). KVICE stays as it is.
# Include after RESID_SRC is set; amic64_sidbox(LIST) swaps the copies into a list that ends up in a build
# with resid2x_engine.c. resid2x_inner.cc must see the copy's headers (the class has more in it), hence AMIC64_SIDBOX.
option(AMIC64_SIDBOX "average the SID voices in the high-quality option (patched reSID copy)" ON)
set(SIDBOX_DIR ${CMAKE_BINARY_DIR}/sidbox/resid)
if(AMIC64_SIDBOX)
	find_program(AMIC64_PYTHON3 python3 NO_CMAKE_FIND_ROOT_PATH)
	if(NOT AMIC64_PYTHON3)
		message(FATAL_ERROR "AMIC64_SIDBOX needs python3 on the build host (or -DAMIC64_SIDBOX=OFF)")
	endif()
	execute_process(COMMAND ${AMIC64_PYTHON3} -I ${CMAKE_CURRENT_LIST_DIR}/sidbox.py ${VICE_SRC} ${SIDBOX_DIR}
		RESULT_VARIABLE SIDBOX_RC)
	if(NOT SIDBOX_RC EQUAL 0)
		message(FATAL_ERROR "sidbox.py failed: KVICE's reSID changed? (-DAMIC64_SIDBOX=OFF builds without)")
	endif()
	set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_CURRENT_LIST_DIR}/sidbox.py)
	set_source_files_properties(${SIDBOX_DIR}/version.cc PROPERTIES COMPILE_DEFINITIONS "VERSION=\"1.0-pre2-vice\"")
	set_source_files_properties(${CMAKE_CURRENT_LIST_DIR}/resid2x_inner.cc ${CMAKE_CURRENT_LIST_DIR}/resid2x_engine.c
		PROPERTIES COMPILE_DEFINITIONS AMIC64_SIDBOX=1 INCLUDE_DIRECTORIES ${CMAKE_BINARY_DIR}/sidbox)
endif()
# amic64_sidbox_flags(): call it after the list's own options are set. A profile made before the copies has
# another SID::clock in it: gcc then takes the SID's inner loop for cold code and builds it small, +0.8 ms a
# frame on the A1200 (25 Dec 2026). amiga/profile.txz has the copies in it since 26 Dec 2026. After a change to
# their clocking, until a new profile is made: -DAMIC64_SIDBOX_FLAGS="-O3 -fno-profile-use -fno-branch-probabilities".
set(AMIC64_SIDBOX_FLAGS "-O3" CACHE STRING "Extra compiler flags of the reSID copies")
separate_arguments(AMIC64_SIDBOX_FLAG_LIST UNIX_COMMAND "${AMIC64_SIDBOX_FLAGS}")
macro(amic64_sidbox_flags)
	if(AMIC64_SIDBOX)
		foreach(sbf dac envelope extfilt filter8580new pot sid version voice wave)
			set_property(SOURCE ${SIDBOX_DIR}/${sbf}.cc APPEND PROPERTY COMPILE_OPTIONS ${AMIC64_SIDBOX_FLAG_LIST})
		endforeach()
	endif()
endmacro()
macro(amic64_sidbox list_name)
	if(AMIC64_SIDBOX)
		foreach(sbf dac envelope extfilt filter8580new pot sid version voice wave)
			list(FIND ${list_name} ${VICE_SRC}/resid/${sbf}.cc SIDBOX_AT)
			if(NOT SIDBOX_AT LESS 0)
				list(REMOVE_ITEM ${list_name} ${VICE_SRC}/resid/${sbf}.cc)
				list(APPEND ${list_name} ${SIDBOX_DIR}/${sbf}.cc)
			endif()
		endforeach()
	endif()
endmacro()
