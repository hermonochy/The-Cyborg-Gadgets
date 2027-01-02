#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace cyborg {

// Which files and folders are being read or changed at the moment. A lock on a folder covers everything in it.
class PathLocks {
 public:
  enum class Kind : uint8_t { Shared, Exclusive };

  bool isFree(const std::string& path, Kind kind) const;
  bool isEmpty() const { return held.empty(); }

 private:
  friend class PathLock;
  struct Held {
    int id;
    std::string path;  // Folded.
    Kind kind;
  };
  std::vector<Held> held;
  int lastId = 0;
};

class PathLock {
 public:
  PathLock() = default;
  PathLock(PathLock&& other) noexcept { *this = std::move(other); }
  PathLock& operator=(PathLock&& other) noexcept;
  ~PathLock() { release(); }

  bool acquire(PathLocks& locks, const std::string& path, PathLocks::Kind kind);
  void release();

 private:
  PathLocks* locks = nullptr;
  int id = 0;
};

}  // namespace cyborg
