// How CyborgOS builds the Helix AAC decoder: AAC-LC and HE-AAC.
#pragma once

#include <stdlib.h>
#include <string.h>

#include "../memory.h"

#ifndef ARDUINO
#define ARDUINO 1
#endif
#define USE_DEFAULT_STDLIB
#define HELIX_FEATURE_AUDIO_CODEC_AAC_SBR
#define AAC_ENABLE_SBR

#define helix_malloc(bytes) vendorAllocateCleared(1, bytes)
#define helix_free(memory) vendorFree(memory)
