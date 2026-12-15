# AmiC64 (15 Dec 2026): a copy of reSID's filter8580new.cc with two calls added to the Filter
# constructor, around the part that works the filter tables out (resid_tables_hook.h says what they
# do). reSID itself is not touched. cmake -DIN=<filter8580new.cc> -DOUT=<copy> -P resid_patch.cmake
file(READ ${IN} S)
string(REPLACE "\r\n" "\n" S "${S}")

macro(swap from to)
	string(FIND "${S}" "${from}" at)
	if(at EQUAL -1)
		message(FATAL_ERROR "resid_patch: reSID's filter8580new.cc has changed; not found:\n${from}")
	endif()
	string(REPLACE "${from}" "${to}" S "${S}")
endmacro()

swap("#include \"filter8580new.h\"\n"
     "#include \"filter8580new.h\"\n#include \"resid_tables_hook.h\"\n")
swap("  static bool class_init;\n\n  if (!class_init) {\n"
     "  static bool class_init;\n\n  if (!class_init && amic64_resid_load(model_filter, vcr_kVg, vcr_n_Ids_term, &n_snake, &n_param, &nVgt)) {\n    Vw_bias = 0;\n    class_init = true;\n  }\n\n  if (!class_init) {\n")
swap("    class_init = true;\n  }\n\n  enable_filter(true);\n"
     "    amic64_resid_built(model_filter, vcr_kVg, vcr_n_Ids_term, &n_snake, &n_param, &nVgt);\n    class_init = true;\n  }\n\n  enable_filter(true);\n")

file(WRITE ${OUT} "/* made by tools/phase2/resid_patch.cmake from reSID's filter8580new.cc: do not edit */\n${S}")
