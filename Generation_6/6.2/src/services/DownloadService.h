#pragma once

#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "FileService.h"
#include "WebService.h"

namespace cyborg {

// Saves files from the internet while the reader does something else. A file appears under its name only when it is
// complete, and never replaces another one by itself.
class DownloadService {
 public:
  enum class State : uint8_t { Waiting, Running, Done, Failed, Cancelled };
  struct Item {
    uint32_t id = 0;
    std::string address;
    std::string path;
    State state = State::Waiting;
    uint64_t received = 0;
    int64_t total = -1;       // Unknown for some servers.
    std::string problem;
    bool replaces = false;
  };

  DownloadService(EventBus& eventBus, JobRunner& jobRunner, FileService& fileService, WebService& webService)
      : events(eventBus), jobs(jobRunner), files(fileService), web(webService) {}

  // The request may carry cookies and form data. An existing file is only replaced when the user has said so.
  uint32_t start(HttpRequest request, const std::string& path, bool replaces = false);
  void cancel(uint32_t id);
  void retry(uint32_t id);
  void remove(uint32_t id);   // From the list. The file stays.
  void clearFinished();
  std::vector<Item> items() const;  // Latest first.
  bool isBusy() const;
  bool isTaken(const std::string& path) const;  // By a download that is not finished.

  std::function<void(const Item&)> whenDone;    // For a word to the user. Runs on the interface task.

 private:
  struct Transfer {
    Item item;
    HttpRequest request;
    WebService::Ticket ticket;
    std::atomic<uint64_t> received{0};
    std::atomic<int64_t> total{-1};
    OpenFile file;            // Belongs to the web task for as long as the link holds.
    std::weak_ptr<int> link;
    std::atomic<FileError> fault{FileError::None};
  };

  void begin(const std::shared_ptr<Transfer>& transfer);
  void finish(const std::shared_ptr<Transfer>& transfer, State state, const std::string& problem);
  std::shared_ptr<Transfer> find(uint32_t id) const;

  EventBus& events;
  JobRunner& jobs;
  FileService& files;
  WebService& web;
  std::vector<std::shared_ptr<Transfer>> transfers;  // Oldest first.
  uint32_t lastId = 0;
};

}  // namespace cyborg
