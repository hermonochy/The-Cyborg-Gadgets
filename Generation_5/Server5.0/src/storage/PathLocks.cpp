#include "PathLocks.h"

#include <algorithm>
#include <utility>

#include "Paths.h"

namespace cyborg {

bool PathLocks::isFree(const std::string& path, Kind kind) const {
  const std::string wanted = paths::folded(path);
  return std::none_of(held.begin(), held.end(), [&](const Held& item) {
    if (kind == Kind::Shared && item.kind == Kind::Shared) return false;
    return paths::isSameOrInside(wanted, item.path) || paths::isSameOrInside(item.path, wanted);
  });
}

PathLock& PathLock::operator=(PathLock&& other) noexcept {
  if (this != &other) {
    release();
    locks = std::exchange(other.locks, nullptr);
    id = std::exchange(other.id, 0);
  }
  return *this;
}

bool PathLock::acquire(PathLocks& from, const std::string& path, PathLocks::Kind kind) {
  release();
  if (!from.isFree(path, kind)) return false;
  locks = &from;
  id = ++from.lastId;
  from.held.push_back({id, paths::folded(path), kind});
  return true;
}

void PathLock::release() {
  if (locks) std::erase_if(locks->held, [this](const PathLocks::Held& item) { return item.id == id; });
  locks = nullptr;
}

}  // namespace cyborg
