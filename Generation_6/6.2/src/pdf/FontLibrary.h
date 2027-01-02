#pragma once

#include "../vendor/freetype/ft2build.h"
#include "../vendor/freetype/freetype.h"
#include "../vendor/freetype/ftoutln.h"
#include "../vendor/freetype/ftstroke.h"

namespace cyborg::pdf {

// FreeType, which reads the fonts and turns outlines into pixels. Null without memory. Only for the deep task.
FT_Library fontLibrary();

}  // namespace cyborg::pdf
