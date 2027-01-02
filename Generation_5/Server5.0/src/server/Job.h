#pragma once

#include <cstdint>
#include <memory>
#include <vector>

#include "Service.h"

namespace cyborg {

// Work that takes longer than one turn of the main loop: copying, checking, clearing folders. It is done in slices, so
// that other gadgets, the button and the radio are served in between.
class Job {
 public:
  explicit Job(Ticket ticket) : ticket(ticket) {}
  virtual ~Job() = default;

  // Works for a few milliseconds. True when done, and then the request has been answered.
  virtual bool step() = 0;
  // Leaves everything tidy. No step() follows.
  virtual void stop() {}

  const Ticket ticket;
};

class JobList {
 public:
  void add(std::unique_ptr<Job> job) { jobs.push_back(std::move(job)); }
  bool isEmpty() const { return jobs.empty(); }
  void step();  // One slice of the job whose turn it is.
  bool stop(const Ticket& ticket);
  void stopAllOf(uint32_t session);
  bool has(const Ticket& ticket) const;

 private:
  std::vector<std::unique_ptr<Job>> jobs;
  size_t turn = 0;
};

}  // namespace cyborg
