#define FT2_BUILD_LIBRARY
// FreeType's ftsystem.c for CyborgOS: fonts are read from memory, and memory comes from PSRAM.
#include "../memory.h"
#include "ft2build.h"
#include "ftobjs.h"
#include "ftsystem.h"

static void* allocate(FT_Memory memory, long bytes) {
  (void)memory;
  return vendorAllocate((size_t)bytes);
}

static void* reallocate(FT_Memory memory, long before, long bytes, void* block) {
  (void)memory;
  (void)before;
  return vendorReallocate(block, (size_t)bytes);
}

static void release(FT_Memory memory, void* block) {
  (void)memory;
  vendorFree(block);
}

FT_BASE_DEF(FT_Memory) FT_New_Memory(void) {
  FT_Memory memory = (FT_Memory)vendorAllocateCleared(1, sizeof(*memory));
  if (!memory) return NULL;
  memory->alloc = allocate;
  memory->realloc = reallocate;
  memory->free = release;
  return memory;
}

FT_BASE_DEF(void) FT_Done_Memory(FT_Memory memory) { vendorFree(memory); }

FT_BASE_DEF(FT_Error) FT_Stream_Open(FT_Stream stream, const char* path) {
  (void)stream;
  (void)path;
  return FT_Err_Unimplemented_Feature;
}
