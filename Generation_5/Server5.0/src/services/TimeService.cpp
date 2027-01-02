#include "TimeService.h"

namespace cyborg {

namespace {

constexpr int64_t earliestUs = 1'735'689'600LL * 1'000'000;  // 2025. Anything before is a gadget without a clock.
constexpr int64_t latestUs = 4'102'444'800LL * 1'000'000;    // 2100.

}  // namespace

TimeService::TimeService(Desk& desk, ServerClock& clock) : Service(link::ServiceId::Time, 1, "Time", "utc microseconds round-trip error-estimate"), desk(desk), clock(clock) {}

std::span<const Operation> TimeService::operations() const {
  static constexpr Operation table[] = {
      {link::op::GetTime, "GET", link::Access::Visitor, calls<&TimeService::get>},
      {link::op::SetTime, "SET", link::Access::Owner, calls<&TimeService::set>},
      {link::op::SyncTime, "SYNC", link::Access::Gadget, calls<&TimeService::synchronise>},
  };
  return table;
}

void TimeService::get(Call& call) {
  const uint64_t echo = call.in.remaining() >= 8 ? call.in.u64() : 0;  // The gadget's own clock, for working out the delay.
  const bool isKnown = clock.state() != link::TimeState::Unknown;
  call.out.u64(echo)
      .i64(isKnown ? clock.nowUtcUs() : 0)
      .u8(static_cast<uint8_t>(clock.state()))
      .u8(static_cast<uint8_t>(clock.source()))
      .u32(clock.secondsSinceSync())
      .u32(clock.estimatedErrorMs());
}

void TimeService::set(Call& call) {
  const int64_t utcUs = call.in.i64();
  if (!call.isComplete()) return;
  if (utcUs < earliestUs || utcUs > latestUs) return call.fail(link::Status::TimeInvalid, "Outside of 2025 to 2100");
  clock.set(utcUs, link::TimeSource::Gadget);
}

void TimeService::synchronise(Call& call) {
  if (!synchroniseNow || !synchroniseNow()) call.fail(link::Status::WifiUnavailable, "No saved network");
}

void TimeService::announceChange() {
  desk.announce(link::ServiceId::Time, link::timeChanged, [this](link::ByteWriter& out) {
    out.i64(clock.nowUtcUs()).u8(static_cast<uint8_t>(clock.state())).u8(static_cast<uint8_t>(clock.source()));
  });
}

}  // namespace cyborg
