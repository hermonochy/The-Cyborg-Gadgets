#include "Volume.h"

#include <algorithm>
#include <new>

#include "../core/Log.h"
#include "../core/Platform.h"
#include "Paths.h"
#include "SafeReplace.h"

namespace cyborg {

namespace {

constexpr uint32_t firstRetryMs = 2'000, longestRetryMs = 60'000;
int openFiles = 0;

// Days since 1970 of a date in the Gregorian calendar.
int64_t daysFromCivil(int year, unsigned month, unsigned day) {
  year -= month <= 2;
  const int era = year / 400;
  const unsigned yearOfEra = static_cast<unsigned>(year - era * 400);
  const unsigned dayOfYear = (153 * (month > 2 ? month - 3 : month + 9) + 2) / 5 + day - 1;
  const unsigned dayOfEra = yearOfEra * 365 + yearOfEra / 4 - yearOfEra / 100 + dayOfYear;
  return static_cast<int64_t>(era) * 146097 + dayOfEra - 719468;
}

uint32_t toUtc(WORD date, WORD time) {
  const int year = 1980 + (date >> 9);
  const unsigned month = (date >> 5) & 15, day = date & 31;
  if (year < 2025 || month < 1 || month > 12 || day < 1) return 0;  // Written before the clock was set.
  const int64_t seconds = daysFromCivil(year, month, day) * 86400 + (time >> 11) * 3600 + ((time >> 5) & 63) * 60 + (time & 31) * 2;
  return static_cast<uint32_t>(std::min<int64_t>(seconds, UINT32_MAX));
}

}  // namespace

// ---- The card ----

void Volume::change(link::StorageState state) {
  if (current == state) return;
  current = state;
  if (stateChanged) stateChanged(state);
}

link::Status Volume::mount() {
  if (isReady()) {
    verify();
    if (isReady()) return Status::Ok;
  }
  triedAtMs = uptimeMs();
  ++mountCount;
  const SdCard::Result result = card.on();
  if (result != SdCard::Result::Ready) {
    retryAfterMs = std::clamp(retryAfterMs * 2, firstRetryMs, longestRetryMs);
    if (current != link::StorageState::Unreadable || result == SdCard::Result::NoCard) {
      logWarning("card", result == SdCard::Result::NoCard ? "no card answers" : "the card has no FAT file system; it is left as it is");
    }
    change(result == SdCard::Result::NoCard ? link::StorageState::Missing : link::StorageState::Unreadable);
    return Status::StorageUnavailable;
  }
  retryAfterMs = 0;
  usedAtMs = uptimeMs();
  current = link::StorageState::Ready;  // Told to others only after the recovery below.
  if (SafeReplace(*this).recover() != Status::Ok) logWarning("card", "an interrupted replacement could not be finished");
  if (isReady()) {
    logInfo("card", "ready");
    if (stateChanged) stateChanged(current);
  }
  return isReady() ? Status::Ok : Status::StorageUnavailable;
}

link::Status Volume::prepare() {
  constexpr uint32_t trustedForMs = 5'000;
  if (isReady()) {
    if (uptimeMs() - usedAtMs > trustedForMs) verify();
    usedAtMs = uptimeMs();
    if (isReady()) return Status::Ok;
  }
  if (retryAfterMs > 0 && uptimeMs() - triedAtMs < retryAfterMs) return Status::StorageUnavailable;
  return mount();
}

void Volume::verify() {
  if (!isReady() || card.answers()) return;
  logWarning("card", "gone");
  card.off();
  ++mountCount;
  change(link::StorageState::Missing);
}

void Volume::unmount() {
  if (card.isOn()) card.off();
  ++mountCount;
  current = link::StorageState::Missing;  // No news for anybody.
}

link::Status Volume::translate(FRESULT result) {
  switch (result) {
    case FR_OK:
      return Status::Ok;
    case FR_NO_FILE:
    case FR_NO_PATH:
      return Status::NotFound;
    case FR_INVALID_NAME:
    case FR_INVALID_DRIVE:
      return Status::InvalidPath;
    case FR_EXIST:
      return Status::AlreadyExists;
    case FR_DENIED:
    case FR_WRITE_PROTECTED:
      return Status::PermissionDenied;
    case FR_NOT_ENOUGH_CORE:
    case FR_TOO_MANY_OPEN_FILES:
      return Status::Busy;
    case FR_LOCKED:
    case FR_TIMEOUT:
      return Status::InUse;
    case FR_INVALID_OBJECT:
    case FR_NOT_READY:
    case FR_NOT_ENABLED:
    case FR_NO_FILESYSTEM:
      verify();
      return Status::StorageUnavailable;
    default:
      logError("card", "FAT error %d", static_cast<int>(result));
      verify();
      return Status::StorageError;
  }
}

std::string Volume::native(const std::string& path) const {
  std::string result(1, static_cast<char>('0' + std::max(card.driveNumber(), 0)));
  return result.append(":").append(path);
}

Entry Volume::toEntry(const FILINFO& info) {
  Entry entry;
  if (info.fname[0] == '\0') return entry;
  entry.type = info.fattrib & AM_DIR ? link::EntryType::Folder : link::EntryType::File;
  entry.name = info.fname;
  entry.size = entry.type == link::EntryType::File ? static_cast<uint32_t>(info.fsize) : 0;
  entry.modifiedUtc = toUtc(info.fdate, info.ftime);
  entry.attributes = info.fattrib & (AM_RDO | AM_HID | AM_SYS);
  return entry;
}

link::Status Volume::stat(const std::string& path, Entry& entry) {
  if (const Status status = prepare(); status != Status::Ok) return status;
  if (paths::isRoot(path)) {
    entry = {link::EntryType::Folder, "/", 0, 0, 0};
    return Status::Ok;
  }
  // FAT also finds files by a second, short name such as LONGNA~1.TXT. Only the real one counts, or the same file could
  // be locked under one name and changed under the other.
  for (size_t tilde = path.find('~'); tilde != std::string::npos;) {
    const size_t end = std::min(path.find('/', tilde), path.size());
    FILINFO info;
    const std::string part = path.substr(0, end);
    if (const FRESULT result = f_stat(native(part).c_str(), &info); result != FR_OK) return translate(result);
    if (paths::folded(info.fname) != paths::folded(paths::nameOf(part))) return Status::NotFound;
    tilde = path.find('~', end);
  }
  FILINFO info;
  const Status status = translate(f_stat(native(path).c_str(), &info));
  if (status == Status::Ok) entry = toEntry(info);
  return status;
}

bool Volume::isShortName(const std::string& path) {
  if (path.find('~') == std::string::npos) return false;
  for (size_t end = 1; end < path.size();) {
    end = std::min(path.find('/', end + 1), path.size());
    const std::string part = path.substr(0, end), name = paths::folded(paths::nameOf(part));
    if (name.find('~') == std::string::npos || !exists(part)) continue;
    // Only the folder itself tells the real names.
    CardFolder folder(*this);
    if (folder.open(paths::parentOf(part)) != Status::Ok) return false;
    Entry entry;
    while (folder.next(entry) == Status::Ok && entry.type != link::EntryType::None && paths::folded(entry.name) != name) {
    }
    if (entry.type == link::EntryType::None) return true;
  }
  return false;
}

bool Volume::exists(const std::string& path) {
  Entry entry;
  return stat(path, entry) == Status::Ok;
}

link::Status Volume::makeFolder(const std::string& path, bool withParents) {
  Entry entry;
  const Status found = stat(path, entry);
  if (found == Status::Ok) return withParents && entry.type == link::EntryType::Folder ? Status::Ok : Status::AlreadyExists;
  if (found != Status::NotFound) return found;
  if (withParents) {
    if (const Status status = makeFolder(paths::parentOf(path), true); status != Status::Ok) return status == Status::AlreadyExists ? Status::NotADirectory : status;
  }
  const FRESULT result = f_mkdir(native(path).c_str());
  return result == FR_DENIED ? Status::StorageFull : translate(result);
}

link::Status Volume::removeFile(const std::string& path) {
  Entry entry;
  if (const Status status = stat(path, entry); status != Status::Ok) return status;
  return entry.type == link::EntryType::Folder ? Status::IsADirectory : translate(f_unlink(native(path).c_str()));
}

link::Status Volume::removeEmptyFolder(const std::string& path) {
  Entry entry;
  if (paths::isRoot(path)) return Status::PermissionDenied;
  if (const Status status = stat(path, entry); status != Status::Ok) return status;
  if (entry.type != link::EntryType::Folder) return Status::NotADirectory;
  const FRESULT result = f_unlink(native(path).c_str());
  return result == FR_DENIED && !(entry.attributes & AM_RDO) ? Status::NotEmpty : translate(result);
}

link::Status Volume::rename(const std::string& from, const std::string& to) {
  if (const Status status = prepare(); status != Status::Ok) return status;
  const FRESULT result = f_rename(native(from).c_str(), native(to).c_str());
  return result == FR_DENIED ? Status::StorageFull : translate(result);
}

link::Status Volume::space(uint64_t& total, uint64_t& free) {
  total = free = 0;
  if (const Status status = prepare(); status != Status::Ok) return status;
  FATFS* system = nullptr;
  DWORD freeClusters = 0;
  if (const Status status = translate(f_getfree(native("/").c_str(), &freeClusters, &system)); status != Status::Ok) return status;
  const uint64_t clusterBytes = static_cast<uint64_t>(system->csize) * system->ssize;
  total = (system->n_fatent - 2) * clusterBytes;
  free = freeClusters * clusterBytes;
  return Status::Ok;
}

link::Status Volume::hide(const std::string& path) { return translate(f_chmod(native(path).c_str(), AM_HID | AM_SYS, AM_HID | AM_SYS)); }

// ---- A file ----

int CardFile::openCount() { return openFiles; }

link::Status CardFile::open(const std::string& path, Mode mode) {
  close();
  if (const link::Status status = volume.prepare(); status != link::Status::Ok) return status;
  if (openFiles >= Volume::mostOpenFiles) return link::Status::Busy;
  std::unique_ptr<FIL> fresh(new (std::nothrow) FIL);
  if (!fresh) return link::Status::Busy;
  const BYTE flags = mode == Mode::Read ? FA_READ : mode == Mode::Create ? FA_WRITE | FA_CREATE_ALWAYS : mode == Mode::Append ? FA_WRITE | FA_OPEN_APPEND : FA_READ | FA_WRITE;
  const FRESULT result = f_open(fresh.get(), volume.native(path).c_str(), flags);
  if (result == FR_DENIED && mode != Mode::Read) {
    // The FAT library says the same for a full card, a folder and a write-protected file.
    Entry entry;
    const link::Status found = volume.stat(path, entry);
    if (found == link::Status::NotFound) return link::Status::StorageFull;
    if (found == link::Status::Ok && entry.type == link::EntryType::Folder) return link::Status::IsADirectory;
  }
  if (result != FR_OK) return volume.translate(result);
  file = std::move(fresh);
  generation = volume.generation();
  ++openFiles;
  return link::Status::Ok;
}

link::Status CardFile::read(void* target, size_t length, size_t& got) {
  got = 0;
  if (!file || generation != volume.generation()) return link::Status::StorageUnavailable;
  UINT count = 0;
  const link::Status status = volume.translate(f_read(file.get(), target, static_cast<UINT>(length), &count));
  got = count;
  return status;
}

link::Status CardFile::write(const void* data, size_t length) {
  if (!file || generation != volume.generation()) return link::Status::StorageUnavailable;
  UINT count = 0;
  const link::Status status = volume.translate(f_write(file.get(), data, static_cast<UINT>(length), &count));
  return status == link::Status::Ok && count < length ? link::Status::StorageFull : status;
}

link::Status CardFile::seek(uint32_t position) {
  if (!file || generation != volume.generation()) return link::Status::StorageUnavailable;
  if (position == this->position()) return link::Status::Ok;
  return volume.translate(f_lseek(file.get(), position));
}

link::Status CardFile::flush() {
  if (!file || generation != volume.generation()) return link::Status::StorageUnavailable;
  return volume.translate(f_sync(file.get()));
}

link::Status CardFile::close() {
  if (!file) return link::Status::Ok;
  const FRESULT result = generation == volume.generation() ? f_close(file.get()) : FR_NOT_READY;
  file.reset();
  --openFiles;
  return result == FR_NOT_READY ? link::Status::StorageUnavailable : volume.translate(result);
}

link::Status CardFile::detachContents() {
  if (!file || generation != volume.generation()) return link::Status::StorageUnavailable;
  constexpr BYTE modified = 0x40;  // FA_MODIFIED, which the library keeps to itself: the entry has to be written.
  file->obj.sclust = 0;
  file->obj.objsize = 0;
  file->flag |= modified;
  return flush();
}

// ---- A folder ----

link::Status CardFolder::open(const std::string& path) {
  close();
  Entry entry;
  if (const link::Status status = volume.stat(path, entry); status != link::Status::Ok) return status;
  if (entry.type != link::EntryType::Folder) return link::Status::NotADirectory;
  const link::Status status = volume.translate(f_opendir(&folder, volume.native(path).c_str()));
  isValid = status == link::Status::Ok;
  generation = volume.generation();
  return status;
}

link::Status CardFolder::next(Entry& entry) {
  if (!isOpen()) return link::Status::StorageUnavailable;
  FILINFO info;
  const link::Status status = volume.translate(f_readdir(&folder, &info));
  entry = status == link::Status::Ok ? Volume::toEntry(info) : Entry();
  return status;
}

void CardFolder::close() {
  if (isOpen()) f_closedir(&folder);
  isValid = false;
}

}  // namespace cyborg
