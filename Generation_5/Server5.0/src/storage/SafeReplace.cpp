#include "SafeReplace.h"

#include "../core/Log.h"
#include "Paths.h"

namespace cyborg {

namespace {

const std::string planPath = "/CYBORG.SYS/REPLACE.TXT", oldPath = "/CYBORG.SYS/REPLACED.OLD";
constexpr char planEnd = '\x04';  // A plan without it was cut off while being written, and nothing has happened yet.

}  // namespace

link::Status SafeReplace::move(const std::string& from, const std::string& to) {
  using link::Status;
  if (const Status status = volume.makeFolder(std::string(paths::systemFolder), true); status != Status::Ok) return status;
  CardFile plan(volume);
  const std::string text = from + "\n" + to + "\n" + planEnd;
  if (const Status status = plan.open(planPath, CardFile::Mode::Create); status != Status::Ok) return status;
  const Status written = plan.write(text.data(), text.size());
  const Status closed = plan.close();
  if (written != Status::Ok || closed != Status::Ok) {
    volume.removeFile(planPath);
    return written != Status::Ok ? written : closed;
  }
  const Status status = carryOut(from, to);
  // If something went wrong the plan stays only when there is a half-done step to finish.
  if (status == Status::Ok || (volume.isReady() && !volume.exists(oldPath))) volume.removeFile(planPath);
  return status;
}

link::Status SafeReplace::recover() {
  using link::Status;
  CardFile plan(volume);
  const Status opened = plan.open(planPath, CardFile::Mode::Read);
  if (opened == Status::NotFound) return Status::Ok;
  if (opened != Status::Ok) return opened;
  std::string text(2 * paths::longestPath + 8, '\0');
  size_t length = 0;
  if (const Status status = plan.read(text.data(), text.size(), length); status != Status::Ok) return status;
  plan.close();
  text.resize(length);
  const size_t first = text.find('\n'), second = text.find('\n', first + 1);
  Status status = Status::Ok;
  if (second != std::string::npos && text.size() == second + 2 && text.back() == planEnd) {
    const std::string from = text.substr(0, first), to = text.substr(first + 1, second - first - 1);
    logInfo("card", "finishing what a power cut interrupted");
    status = carryOut(from, to);
    if (status != Status::Ok) return status;
  }
  return volume.removeFile(planPath);
}

link::Status SafeReplace::carryOut(const std::string& from, const std::string& to) {
  using link::Status;
  // After a power cut, two of the names may own the same contents. The later one of each step is kept.
  if (const Status status = separate(oldPath, to); status != Status::Ok) return status;
  if (const Status status = separate(to, from); status != Status::Ok) return status;

  Entry entry;
  const Status source = volume.stat(from, entry);
  if (source == Status::Ok) {
    const Status target = volume.stat(to, entry);
    if (target == Status::Ok) {
      if (entry.type == link::EntryType::Folder) return Status::IsADirectory;
      const Status cleared = volume.removeFile(oldPath);
      if (cleared != Status::Ok && cleared != Status::NotFound) return cleared;
      if (const Status status = volume.rename(to, oldPath); status != Status::Ok) return status;
    } else if (target != Status::NotFound) {
      return target;
    }
    if (const Status status = volume.rename(from, to); status != Status::Ok) {
      volume.rename(oldPath, to);  // Back to how it was.
      return status;
    }
  } else if (source != Status::NotFound) {
    return source;
  } else if (!volume.exists(to)) {
    // The new file is gone, whatever happened. The old one is better than none.
    return volume.exists(oldPath) ? volume.rename(oldPath, to) : Status::NotFound;
  }
  const Status removed = volume.removeFile(oldPath);
  return removed == Status::NotFound ? Status::Ok : removed;
}

link::Status SafeReplace::separate(const std::string& kept, const std::string& surplus) {
  using link::Status;
  Entry entry;
  if (volume.stat(kept, entry) != Status::Ok || entry.type != link::EntryType::File) return Status::Ok;
  if (volume.stat(surplus, entry) != Status::Ok || entry.type != link::EntryType::File) return Status::Ok;
  CardFile file(volume);
  if (const Status status = file.open(kept, CardFile::Mode::Read); status != Status::Ok) return status;
  const uint32_t cluster = file.firstCluster();
  if (const Status status = file.open(surplus, CardFile::Mode::Rewrite); status != Status::Ok) return status;
  if (cluster == 0 || file.firstCluster() != cluster) return Status::Ok;
  logInfo("card", "two names for the same contents: %s keeps them", kept.c_str());
  if (const Status status = file.detachContents(); status != Status::Ok) return status;
  file.close();
  return volume.removeFile(surplus);
}

}  // namespace cyborg
