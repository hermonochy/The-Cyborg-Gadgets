#pragma once

#include <ArduinoJson.h>

#include "../core/JobRunner.h"
#include "FileService.h"

namespace cyborg {

// Keeps ArduinoJson's memory out of internal RAM.
class LargeJsonAllocator : public ArduinoJson::Allocator {
 public:
  static LargeJsonAllocator* instance();
  void* allocate(size_t size) override { return heap_caps_malloc(size, MALLOC_CAP_SPIRAM); }
  void deallocate(void* memory) override { heap_caps_free(memory); }
  void* reallocate(void* memory, size_t size) override { return heap_caps_realloc(memory, size, MALLOC_CAP_SPIRAM); }
};

// Small documents of application data on internal flash, one file per name.
class JsonStore {
 public:
  JsonStore(FileService& fileService, JobRunner& jobRunner) : files(fileService), jobs(jobRunner) {}

  bool load(const char* name, JsonDocument& document);
  void save(const char* name, const JsonDocument& document);     // Returns at once; written on the file task.
  void saveNow(const char* name, const JsonDocument& document);  // For use just before sleep or power-off.
  bool contains(const char* name) const;
  void erase(const char* name);
  void eraseAll();

 private:
  static std::string pathOf(const char* name);

  FileService& files;
  JobRunner& jobs;
};

}  // namespace cyborg
