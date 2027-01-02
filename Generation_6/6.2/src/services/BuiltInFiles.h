#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace cyborg {

class FileService;
class JsonStore;

// The files that come with the system: levels of the games and example scripts. Their source is the folder data/files of
// the project, which tools/pack_data.py puts into the firmware. They are written to internal storage once, where the
// player can look at them and change them.
struct BuiltInFile {
  const char* path;      // Below the folder for files on internal storage.
  const uint8_t* content;
  uint32_t size;
  uint32_t checksum;
};

const std::vector<BuiltInFile>& builtInFiles();
const BuiltInFile* findBuiltInFile(const std::string& path);

// Both run on a task that may wait for storage. Nothing the user has changed is written over.
void installBuiltInFiles(FileService& files, JsonStore& store);           // Only what is new with this firmware. Files that were deleted stay away.
int restoreBuiltInFiles(FileService& files);                                // Whatever is missing. Returns how many files were written, or -1 after an error.
bool restoreBuiltInFile(FileService& files, const BuiltInFile& file);     // This one, over any changes.
bool isUnchanged(FileService& files, const BuiltInFile& file);

}  // namespace cyborg
