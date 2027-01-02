#include "FirmwareUpdater.h"

#include <cstring>

#include "../config/Version.h"
#include "../core/Log.h"
#include "../core/Platform.h"

namespace cyborg {

namespace {

constexpr uint32_t smallestImage = 64 * 1024;
constexpr uint8_t imageMagic = 0xE9;
constexpr uint8_t chipEsp32C3 = 5;  // In the image header, bytes 12 and 13.

}  // namespace

link::Status FirmwareUpdater::begin(uint32_t size, const Digest& expected, uint32_t& position) {
  using link::Status;
  position = 0;
  if (slot.isOpen() && size == total && expected == wanted) {
    position = received;
    touchedAtMs = uptimeMs();
    return Status::Ok;
  }
  abandon();
  if (size > slot.capacity()) return Status::TooLarge;
  if (size < smallestImage) return Status::FirmwareRejected;
  if (!slot.begin(size)) return Status::InternalError;
  total = size;
  wanted = expected;
  received = 0;
  sha = Sha256();
  hasMark = false;
  markMatched = 0;
  touchedAtMs = uptimeMs();
  logInfo("update", "receiving %lu bytes", static_cast<unsigned long>(size));
  return Status::Ok;
}

// The mark may lie across two pieces, so the search goes on where the last piece ended.
void FirmwareUpdater::lookForMark(const uint8_t* data, size_t length) {
  const size_t markLength = std::strlen(firmwareMark);
  for (size_t index = 0; index < length && !hasMark; ++index) {
    const char character = static_cast<char>(data[index]);
    if (character == firmwareMark[markMatched]) {
      ++markMatched;
    } else {
      markMatched = character == firmwareMark[0] ? 1 : 0;
    }
    hasMark = markMatched == markLength;
  }
}

link::Status FirmwareUpdater::add(uint32_t offset, const uint8_t* data, size_t length) {
  using link::Status;
  if (!slot.isOpen()) return Status::InvalidHandle;
  if (offset != received || length > total - received) return Status::InvalidRequest;
  if (received == 0 && (length < 16 || data[0] != imageMagic || data[12] != chipEsp32C3 || data[13] != 0)) {
    abandon();
    return Status::FirmwareRejected;
  }
  lookForMark(data, length);
  sha.add(data, length);
  if (!slot.write(data, length)) {
    abandon();
    return Status::InternalError;
  }
  received += static_cast<uint32_t>(length);
  touchedAtMs = uptimeMs();
  return Status::Ok;
}

link::Status FirmwareUpdater::finish(std::string& problem) {
  using link::Status;
  if (!slot.isOpen()) return Status::InvalidHandle;
  if (received != total) return Status::TransferInterrupted;
  Status status = Status::Ok;
  if (!isSame(sha.finish(), wanted)) {
    status = Status::ChecksumMismatch;
  } else if (!hasMark) {
    problem = "Not a firmware for Server 5.0";
    status = Status::FirmwareRejected;
  } else if (!slot.finish(problem)) {
    status = Status::FirmwareRejected;
  }
  if (status != Status::Ok) {
    logError("update", "rejected: %s", problem.empty() ? link::textOf(status) : problem.c_str());
    abandon();
  }
  total = received = 0;
  return status;
}

void FirmwareUpdater::abandon() {
  slot.abandon();
  total = received = 0;
}

}  // namespace cyborg
