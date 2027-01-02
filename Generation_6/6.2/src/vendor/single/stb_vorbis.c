#include <stdlib.h>

#include "../memory.h"
#include "stb_vorbis.h"

#define malloc(bytes) vendorAllocate(bytes)
#define free(memory) vendorFree(memory)

#include "stb_vorbis.inc.h"
