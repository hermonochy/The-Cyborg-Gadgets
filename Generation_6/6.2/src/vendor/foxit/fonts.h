#pragma once

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
  const unsigned char* data;
  size_t bytes;
} FoxitFont;

// Sans, serif and mono, each in regular, bold, italic and bold italic; then symbols and dingbats.
extern const FoxitFont foxitFonts[14];

#ifdef __cplusplus
}
#endif
