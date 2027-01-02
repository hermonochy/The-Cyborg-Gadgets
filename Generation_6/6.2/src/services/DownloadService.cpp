#include "DownloadService.h"

#include <algorithm>
#include <limits>

namespace cyborg {

namespace {
constexpr size_t mostListed = 40;
constexpr uint64_t reserveBytes = 512 * 1024;  // Internal storage also holds the settings.
std::string partOf(const std::string& path) { return path + ".part"; }
}  // namespace

std::shared_ptr<DownloadService::Transfer> DownloadService::find(uint32_t id) const {
  for (const auto& transfer : transfers) {
    if (transfer->item.id == id) return transfer;
  }
  return nullptr;
}

uint32_t DownloadService::start(HttpRequest request, const std::string& path, bool replaces) {
  auto transfer = std::make_shared<Transfer>();
  transfer->item.id = ++lastId;
  transfer->item.address = request.url;
  transfer->item.path = path;
  transfer->item.replaces = replaces;
  transfer->request = std::move(request);
  transfer->request.followsRedirections = true;
  transfer->request.isBackground = true;
  transfer->request.acceptsPacked = false;
  transfer->request.longestMs = 0;
  transfer->request.timeoutMs = 20000;
  transfer->request.largestBody = std::numeric_limits<size_t>::max() / 2;
  transfers.push_back(transfer);
  if (transfers.size() > mostListed) {
    const auto finished = std::find_if(transfers.begin(), transfers.end(), [](const auto& old) { return old->item.state >= State::Done; });
    if (finished != transfers.end()) transfers.erase(finished);
  }
  begin(transfer);
  return transfer->item.id;
}

void DownloadService::begin(const std::shared_ptr<Transfer>& transfer) {
  transfer->item.state = State::Waiting;
  transfer->item.problem.clear();
  transfer->received = 0;
  transfer->total = -1;
  transfer->fault = FileError::None;
  WebStream receiver;
  Transfer* target = transfer.get();  // Kept alive by the handler below, which outlives the stream.
  const auto link = std::make_shared<int>(0);
  transfer->link = link;
  receiver.onHeaders = [this, target, link](const HttpHeaders& headers) {
    if (headers.status < 200 || headers.status >= 300) return true;
    target->total = headers.length;
    const std::string& path = target->item.path;
    const VolumeSpace space = files.spaceOf(path);
    if (headers.length > 0 && space.totalBytes - space.usedBytes < static_cast<uint64_t>(headers.length) + reserveBytes) {
      target->fault = FileError::NoSpace;
      return false;
    }
    target->file = files.open(partOf(path), true);
    if (!target->file) target->fault = files.isAvailable(path) ? FileError::Failed : FileError::NoVolume;
    return static_cast<bool>(target->file);
  };
  receiver.onData = [target](const uint8_t* data, size_t length) {
    if (!target->file) return true;  // The words of an error page.
    if (!target->file.write(data, length)) {
      target->fault = FileError::NoSpace;
      return false;
    }
    target->received += length;
    return true;
  };
  transfer->ticket = web.stream(transfer->request, std::move(receiver), [this, transfer](const WebResponse& response) {
    transfer->file.close();
    const FileError fault = transfer->fault;
    if (fault != FileError::None) return finish(transfer, State::Failed, describe(fault));
    if (response.error == WebError::HttpStatus) return finish(transfer, State::Failed, "The server answered with error " + std::to_string(response.status) + ".");
    if (response.error != WebError::None) return finish(transfer, State::Failed, describe(response.error));
    const auto outcome = std::make_shared<FileError>(FileError::Failed);
    jobs.submit(
        [this, outcome, path = transfer->item.path, replaces = transfer->item.replaces] {
          const std::string part = partOf(path);
          if (!files.exists(part)) files.createFile(paths::parent(part), paths::name(part));  // An empty download.
          FileProgress progress;
          if (replaces && files.exists(path)) files.perform(FileAction::Delete, {path}, "", progress, nullptr);
          *outcome = files.rename(part, paths::name(path));
        },
        [this, transfer, outcome] { finish(transfer, *outcome == FileError::None ? State::Done : State::Failed, *outcome == FileError::None ? "" : describe(*outcome)); });
  });
  events.post({EventType::DownloadsChanged});
}

void DownloadService::finish(const std::shared_ptr<Transfer>& transfer, State state, const std::string& problem) {
  if (transfer->item.state >= State::Done) return;
  transfer->item.state = state;
  transfer->item.problem = problem;
  if (state != State::Done) {
    jobs.submit([this, part = partOf(transfer->item.path)] {
      FileProgress progress;
      if (files.exists(part)) files.perform(FileAction::Delete, {part}, "", progress, nullptr);
    });
  }
  events.post({EventType::DownloadsChanged});
  if (state == State::Done) events.post({EventType::FilesChanged});
  if (whenDone && state != State::Cancelled) whenDone(transfer->item);
}

void DownloadService::cancel(uint32_t id) {
  const auto transfer = find(id);
  if (!transfer || transfer->item.state >= State::Done) return;
  transfer->ticket.cancel();
  // The web task may be writing at this moment. It lets go of the file within one block.
  transfer->item.state = State::Cancelled;
  transfer->item.problem = "Cancelled";
  jobs.submit([this, transfer] {
    for (int tries = 0; tries < 60 && !transfer->link.expired(); ++tries) sleepMs(50);
    transfer->file.close();
    const std::string part = partOf(transfer->item.path);
    FileProgress progress;
    if (files.exists(part)) files.perform(FileAction::Delete, {part}, "", progress, nullptr);
  });
  events.post({EventType::DownloadsChanged});
}

void DownloadService::retry(uint32_t id) {
  const auto transfer = find(id);
  if (transfer && (transfer->item.state == State::Failed || transfer->item.state == State::Cancelled)) begin(transfer);
}

void DownloadService::remove(uint32_t id) {
  cancel(id);
  std::erase_if(transfers, [id](const auto& transfer) { return transfer->item.id == id; });
  events.post({EventType::DownloadsChanged});
}

void DownloadService::clearFinished() {
  std::erase_if(transfers, [](const auto& transfer) { return transfer->item.state >= State::Done; });
  events.post({EventType::DownloadsChanged});
}

std::vector<DownloadService::Item> DownloadService::items() const {
  std::vector<Item> result;
  for (auto transfer = transfers.rbegin(); transfer != transfers.rend(); ++transfer) {
    Item item = (*transfer)->item;
    item.received = (*transfer)->received;
    item.total = (*transfer)->total;
    if (item.state == State::Waiting && (item.received > 0 || item.total >= 0)) item.state = State::Running;
    result.push_back(std::move(item));
  }
  return result;
}

bool DownloadService::isBusy() const {
  return std::any_of(transfers.begin(), transfers.end(), [](const auto& transfer) { return transfer->item.state < State::Done; });
}

bool DownloadService::isTaken(const std::string& path) const {
  return std::any_of(transfers.begin(), transfers.end(), [&](const auto& transfer) { return transfer->item.state < State::Done && transfer->item.path == path; });
}

}  // namespace cyborg
