/* pl_mpeg (MIT, third_party/pl_mpeg.h) in its own file so it can be built with -O3 (mk.sh). Used by host/mov.c. */
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#define PL_MPEG_IMPLEMENTATION
#define PLM_NO_STDIO
#include "../third_party/pl_mpeg.h"
