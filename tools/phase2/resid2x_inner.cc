/* AmiC64: VICE's reSID engine (sid/resid.cc) built under another name, so resid2x_engine.c can
   wrap it as resid_hooks. The file itself is unchanged. */
#define resid_hooks vice_resid_hooks
#include "sid/resid.cc"
