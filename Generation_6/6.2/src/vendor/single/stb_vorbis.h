// The streaming half of stb_vorbis: it is fed pieces of an Ogg file and needs no file functions.
#pragma once

#define STB_VORBIS_NO_STDIO
#define STB_VORBIS_NO_PULLDATA_API
#define STB_VORBIS_NO_INTEGER_CONVERSION
#define STB_VORBIS_MAX_CHANNELS 8

#define STB_VORBIS_HEADER_ONLY
#include "stb_vorbis.inc.h"
#undef STB_VORBIS_HEADER_ONLY
