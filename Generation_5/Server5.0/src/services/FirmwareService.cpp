#include "FirmwareService.h"

#include <algorithm>

#include "../config/Version.h"
#include "../storage/Paths.h"
#include "FileJobs.h"

namespace cyborg {

namespace {

using link::Access;
using link::Status;

constexpr uint32_t forgottenAfterMs = 5 * 60'000;

Digest readDigest(link::ByteReader& in) {
  Digest digest{};
  if (const uint8_t* bytes = in.take(digest.size())) std::copy_n(bytes, digest.size(), digest.begin());
  return digest;
}

class InstallJob : public FileJob {
 public:
  InstallJob(Ticket ticket, Desk& desk, Volume& volume, FirmwareUpdater& updater, std::string path, const Digest& digest, PathLock lock, std::function<void()> whenDone)
      : FileJob(ticket, desk, volume), updater(updater), file(volume), path(std::move(path)), digest(digest), lock(std::move(lock)), whenDone(std::move(whenDone)) {}

  bool step() override {
    if (!takeBuffer()) return fail(Status::Busy);
    if (!file.isOpen()) {
      uint32_t position = 0;
      updater.abandon();
      Status status = file.open(path, CardFile::Mode::Read);
      if (status == Status::Ok) status = updater.begin(file.size(), digest, position);
      return status == Status::Ok ? false : fail(status);
    }
    size_t got = 0;
    Status status = file.read(buffer.get(), bufferSize, got);
    if (status == Status::Ok && got > 0) status = updater.add(updater.position(), buffer.get(), got);
    if (status != Status::Ok) return fail(status);
    report(updater.position(), file.size());
    if (updater.position() < file.size()) return false;
    std::string problem;
    status = updater.finish(problem);
    if (status != Status::Ok) {
      desk.fail(ticket, status, problem);
      return true;
    }
    end(Status::Ok);
    whenDone();
    return true;
  }
  void stop() override { updater.abandon(); }

 private:
  bool fail(Status status) {
    updater.abandon();
    return end(status);
  }

  FirmwareUpdater& updater;
  CardFile file;
  std::string path;
  Digest digest;
  PathLock lock;
  std::function<void()> whenDone;
};

}  // namespace

FirmwareService::FirmwareService(Desk& desk, Volume& volume, PathLocks& locks, const Settings& settings)
    : Service(link::ServiceId::Firmware, 1, "Firmware", "sha256 resume rollback from-card"), desk(desk), volume(volume), locks(locks), settings(settings) {}

std::span<const Operation> FirmwareService::operations() const {
  static constexpr Operation table[] = {
      {link::op::FirmwareInfo, "INFO", Access::Gadget, calls<&FirmwareService::info>},
      {link::op::Begin, "BEGIN", Access::Owner, calls<&FirmwareService::begin>},
      {link::op::PushFirmware, "PUSH", Access::Owner, calls<&FirmwareService::push>},
      {link::op::Finish, "FINISH", Access::Owner, calls<&FirmwareService::finish>},
      {link::op::Abandon, "ABANDON", Access::Owner, calls<&FirmwareService::abandon>},
      {link::op::InstallFile, "INSTALL", Access::Owner, calls<&FirmwareService::install>},
  };
  return table;
}

bool FirmwareService::isAllowed(Call& call) {
  if (!settings.get().updatesAllowed) return call.fail(Status::FirmwareLocked, "Updates are switched off in the settings"), false;
  if (settings.get().updatesNeedButton && !(isMaintenance && isMaintenance())) return call.fail(Status::FirmwareLocked, "Hold the server's button for two seconds first"), false;
  return true;
}

void FirmwareService::info(Call& call) {
  call.out.text(firmwareVersion).text(FirmwareSlot::runningSlot()).u8(FirmwareSlot::isOnTrial()).u32(updater.capacity()).u8(updater.isActive()).u32(updater.position()).u32(updater.size());
}

void FirmwareService::begin(Call& call) {
  const uint32_t size = call.in.u32();
  const Digest digest = readDigest(call.in);
  if (!call.isComplete() || !isAllowed(call)) return;
  uint32_t position = 0;
  if (call.succeeds(updater.begin(size, digest, position))) call.out.u32(position);
}

void FirmwareService::push(Call& call) {
  const uint32_t offset = call.in.u32();
  if (!call.isComplete()) return;
  if (call.succeeds(updater.add(offset, call.in.position(), call.in.remaining()))) call.out.u32(updater.position());
}

void FirmwareService::finish(Call& call) {
  std::string problem;
  const Status status = updater.finish(problem);
  if (status != Status::Ok) return call.fail(status, problem);
  if (restartSoon) restartSoon();
}

void FirmwareService::abandon(Call& /*call*/) { updater.abandon(); }

void FirmwareService::install(Call& call) {
  std::string path;
  const std::string_view wanted = call.in.text();
  const Digest digest = readDigest(call.in);
  if (!call.isComplete() || !isAllowed(call) || !call.succeeds(paths::check(wanted, call.session.access, paths::Purpose::Look, path))) return;
  Entry entry;
  if (!call.succeeds(volume.stat(path, entry))) return;
  if (entry.type != link::EntryType::File) return call.fail(Status::IsADirectory);
  PathLock lock;
  if (!lock.acquire(locks, path, PathLocks::Kind::Shared)) return call.fail(Status::InUse);
  desk.jobs.add(std::make_unique<InstallJob>(call.later(), desk, volume, updater, path, digest, std::move(lock), restartSoon));
}

// A connection may break during an update, so the received part is kept for a while.
void FirmwareService::abandonIfForgotten() {
  if (updater.isActive() && desk.jobs.isEmpty() && uptimeMs() - updater.lastPieceMs() > forgottenAfterMs) updater.abandon();
}

bool FirmwareService::isAtWork() const { return updater.isActive(); }

}  // namespace cyborg
