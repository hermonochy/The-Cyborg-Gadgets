#pragma once

#include <string>

#include "Volume.h"

namespace cyborg {

// Puts a finished file in place of another so that a power cut at any moment leaves either the old or the new one.
//
// FAT cannot do that by itself. While it moves an entry there is a moment in which two entries own the same contents;
// deleting either then would destroy both. So the plan is written down first, and after a power cut recover() carries it
// through. Every step can be repeated.
class SafeReplace {
 public:
  explicit SafeReplace(Volume& volume) : volume(volume) {}

  link::Status move(const std::string& from, const std::string& to);  // Replaces a file at to, if there is one.
  link::Status recover();

 private:
  link::Status carryOut(const std::string& from, const std::string& to);
  link::Status separate(const std::string& kept, const std::string& surplus);

  Volume& volume;
};

}  // namespace cyborg
