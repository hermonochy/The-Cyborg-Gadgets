// How CyborgOS builds h264bsd.
#pragma once

#include <stdlib.h>
#include <string.h>

#include "../memory.h"

#define malloc(bytes) vendorAllocate(bytes)
#define free(memory) vendorFree(memory)
