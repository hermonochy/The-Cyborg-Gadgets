#include "SettingsService.h"

namespace cyborg {

namespace {

void write(link::ByteWriter& out, const Settings::Item& item) {
  out.text(item.key).u8(static_cast<uint8_t>(item.type)).text(item.value).u32(item.lowest).u32(item.highest);
}

}  // namespace

SettingsService::SettingsService(Settings& settings) : Service(link::ServiceId::Settings, 1, "Settings", "ranges"), settings(settings) {}

std::span<const Operation> SettingsService::operations() const {
  static constexpr Operation table[] = {
      {link::op::ListSettings, "LIST", link::Access::Gadget, calls<&SettingsService::list>},
      {link::op::GetSetting, "GET", link::Access::Gadget, calls<&SettingsService::get>},
      {link::op::SetSetting, "SET", link::Access::Owner, calls<&SettingsService::set>},
      {link::op::ResetSettings, "RESET", link::Access::Owner, calls<&SettingsService::reset>},
  };
  return table;
}

void SettingsService::list(Call& call) {
  const uint8_t start = call.in.remaining() > 0 ? call.in.u8() : 0;
  call.out.u8(0).u8(0);
  uint8_t count = 0;
  int index = start;
  for (; index < Settings::count() && call.out.remaining() > 128; ++index, ++count) write(call.out, settings.item(index));
  call.out.putU8(0, index < Settings::count() ? static_cast<uint8_t>(index) : 0);
  call.out.putU8(1, count);
}

void SettingsService::get(Call& call) {
  const std::string_view key = call.in.text();
  if (!call.isComplete()) return;
  const int index = settings.find(key);
  if (index < 0) return call.fail(link::Status::NotFound, "No such setting");
  write(call.out, settings.item(index));
}

void SettingsService::set(Call& call) {
  const std::string_view key = call.in.text(), value = call.in.text();
  if (!call.isComplete()) return;
  const link::Status status = settings.set(key, value);
  if (status == link::Status::Ok) return write(call.out, settings.item(settings.find(key)));
  call.fail(status, status == link::Status::NotFound ? "No such setting" : status == link::Status::InvalidRequest ? "Outside of what is allowed" : "");
}

void SettingsService::reset(Call& call) {
  settings.reset();
  call.out.u8(1);
}

}  // namespace cyborg
