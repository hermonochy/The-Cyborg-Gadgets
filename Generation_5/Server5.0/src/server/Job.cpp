#include "Job.h"

#include <algorithm>

namespace cyborg {

void JobList::step() {
  if (jobs.empty()) return;
  turn = (turn + 1) % jobs.size();
  Job* job = jobs[turn].get();
  // A step may add jobs, so the place is looked up again.
  if (job->step()) std::erase_if(jobs, [job](const std::unique_ptr<Job>& item) { return item.get() == job; });
}

bool JobList::stop(const Ticket& ticket) {
  const auto found = std::find_if(jobs.begin(), jobs.end(), [&](const std::unique_ptr<Job>& job) { return job->ticket.session == ticket.session && job->ticket.id == ticket.id; });
  if (found == jobs.end()) return false;
  (*found)->stop();
  jobs.erase(found);
  return true;
}

void JobList::stopAllOf(uint32_t session) {
  std::erase_if(jobs, [session](const std::unique_ptr<Job>& job) {
    if (job->ticket.session != session) return false;
    job->stop();
    return true;
  });
}

bool JobList::has(const Ticket& ticket) const {
  return std::any_of(jobs.begin(), jobs.end(), [&](const std::unique_ptr<Job>& job) { return job->ticket == ticket; });
}

}  // namespace cyborg
