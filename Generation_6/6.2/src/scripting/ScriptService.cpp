#include "ScriptService.h"

#include <algorithm>

#include "../services/DirectoryListing.h"
#include "../ui/Dialogs.h"

namespace cyborg {

namespace {
constexpr const char* storeName = "scripts";
constexpr const char* appsFolder = "Apps";

std::string trimmedText(std::string text) {
  while (!text.empty() && (text.front() == ' ' || text.front() == '#')) text.erase(text.begin());
  while (!text.empty() && (text.back() == ' ' || text.back() == '\r')) text.pop_back();
  return text;
}
}  // namespace

const char* iconForScript(const std::string& name) {
  static constexpr struct {
    const char* name;
    const char* icon;
  } known[] = {{"dice", icons::dice}, {"game", icons::gamepad}, {"clock", icons::clock}, {"timer", icons::hourglass}, {"music", icons::music}, {"star", icons::star}, {"heart", icons::heart}, {"compass", icons::compass}, {"level", icons::ruler},
               {"chart", icons::graph}, {"list", icons::list}, {"cloud", icons::cloud}, {"sun", icons::sun}, {"moon", icons::moon}, {"flame", icons::flame}, {"rocket", icons::rocket}, {"book", icons::book}, {"bolt", icons::bolt},
               {"target", icons::target}, {"palette", icons::palette}, {"microphone", icons::microphone}, {"wifi", icons::wifi}, {"calculator", icons::calculator}, {"flask", icons::flask}, {"puzzle", icons::puzzle}, {"worm", icons::worm}};
  for (const auto& entry : known) {
    if (name == entry.name) return entry.icon;
  }
  return icons::script;
}

ScriptHeader readScriptHeader(const std::string& source, const std::string& path) {
  ScriptHeader header;
  header.name = paths::stem(path);
  std::string comment;
  size_t at = 0;
  for (int line = 0; line < 15 && at < source.size(); ++line) {
    const size_t end = std::min(source.find('\n', at), source.size());
    const std::string text = source.substr(at, end - at);
    at = end + 1;
    if (text.rfind("\"\"\"", 0) == 0 && header.description.empty()) {
      header.description = trimmedText(text.substr(3, std::min(text.find("\"\"\"", 3), text.size()) - 3));
      continue;
    }
    if (text.empty()) continue;
    if (text[0] != '#') break;
    const std::string words = trimmedText(text);
    if (words.rfind("name:", 0) == 0) {
      header.name = trimmedText(words.substr(5)).substr(0, 40);
    } else if (words.rfind("icon:", 0) == 0) {
      header.icon = trimmedText(words.substr(5));
    } else if (comment.empty()) {
      comment = words;
    }
  }
  if (header.description.empty()) header.description = comment;
  return header;
}

void ScriptService::begin() {
  JsonDocument document(LargeJsonAllocator::instance());
  if (system.store.load(storeName, document)) {
    limits.memoryKb = static_cast<size_t>(std::clamp(document["memory"] | 512, smallestMemoryKb, largestMemoryKb));
    limits.longestSeconds = std::clamp(document["seconds"] | 60, 0, 3600);
    for (const JsonPairConst entry : document["grants"].as<JsonObjectConst>()) {
      for (const JsonVariantConst permission : entry.value().as<JsonArrayConst>()) grants[entry.key().c_str()].insert(permission | 0);
    }
    for (const JsonPairConst entry : document["approved"].as<JsonObjectConst>()) approved[entry.key().c_str()] = entry.value() | 0u;
  }
  subscription = system.events.subscribe([this](const Event& event) {
    if (event.type == EventType::StorageChanged || event.type == EventType::FilesChanged) findApps();
  });
  findApps();
}

void ScriptService::saveOptions() const {
  JsonDocument document(LargeJsonAllocator::instance());
  document["memory"] = limits.memoryKb;
  document["seconds"] = limits.longestSeconds;
  const JsonObject all = document["grants"].to<JsonObject>();
  for (const auto& [path, permissions] : grants) {
    const JsonArray list = all[path].to<JsonArray>();
    for (const int permission : permissions) list.add(permission);
  }
  const JsonObject versions = document["approved"].to<JsonObject>();
  for (const auto& [path, version] : approved) versions[path] = version;
  system.store.save(storeName, document);
}

bool ScriptService::isApproved(const std::string& path, uint32_t version) const {
  const auto known = approved.find(path);
  return known != approved.end() && known->second == version;
}

void ScriptService::approve(const std::string& path, uint32_t version) {
  if (isApproved(path, version)) return;
  if (approved.size() > 60) approved.erase(approved.begin());
  approved[path] = version;
  saveOptions();
}

bool ScriptService::isGranted(const std::string& path, ScriptPermission permission) const {
  const auto known = grants.find(path);
  return known != grants.end() && known->second.count(static_cast<int>(permission)) > 0;
}

void ScriptService::grant(const std::string& path, ScriptPermission permission) {
  grants[path].insert(static_cast<int>(permission));
  saveOptions();
}

void ScriptService::revokeAll() {
  grants.clear();
  saveOptions();
}

void ScriptService::supervise() {
  if (current && isActive && !current->supervise()) {
    isActive = false;
    allowedNow.clear();
  }
  if (next && !isActive) launch();
}

void ScriptService::start(ScriptProgram program, std::function<void(ScriptSession*)> whenStarted) {
  next = std::make_unique<ScriptProgram>(std::move(program));
  whenNextStarted = std::move(whenStarted);
  if (isActive) current->stop();
  system.loop.wake();
}

void ScriptService::launch() {
  current.reset();
  allowedNow.clear();
  const std::string owner = next->path.empty() ? "shell" : next->path;
  const std::string name = next->name;
  current = std::make_shared<ScriptSession>(system, std::move(*next), limits, [this] { system.events.post({EventType::ScriptChanged}); });
  next.reset();
  current->isAllowed = [this, owner](ScriptPermission permission) { return allowedNow.count(static_cast<int>(permission)) > 0 || isGranted(owner, permission); };
  current->askUser = [this, owner, name](ScriptPermission permission, const std::string& detail, std::function<void(bool)> answer) {
    ui::dialogs::ChooseOptions options;
    options.text = name + " wants to " + describe(permission) + "." + (detail.empty() ? "" : "\n" + detail.substr(0, 160));
    options.whenDismissed = [answer] { answer(false); };
    ui::dialogs::choose("Allow this?", {{icons::check, "Allow now", [this, permission, answer] {
                                           allowedNow.insert(static_cast<int>(permission));
                                           answer(true);
                                         }},
                                        {icons::shieldLock, "Always for this script", [this, owner, permission, answer] {
                                           grant(owner, permission);
                                           answer(true);
                                         }},
                                        {icons::ban, "Do not allow", [answer] { answer(false); }}},
                        options);
  };
  isActive = current->start();
  if (!isActive) current.reset();
  const auto started = std::move(whenNextStarted);
  whenNextStarted = nullptr;
  if (started) started(current.get());
}

void ScriptService::stop() {
  if (isRunning()) current->stop();
}

void ScriptService::leave() {
  if (!current) return;
  current->attach(nullptr);
  if (!isActive) return;
  if (!current->mayRunInBackground || current->program.isShell) return current->stop();
  current->askUser = nullptr;  // Nobody is looking any more.
}

void ScriptService::findApps() {
  const auto found = std::make_shared<std::vector<ScriptApp>>();
  const std::vector<std::string> homes = ScriptSession::scriptsFolders(system.files);
  FileService& files = system.files;
  system.fileJobs.submit(
      [&files, homes, found] {
        for (const std::string& home : homes) {
          const std::string folder = paths::join(home, appsFolder);
          DirectoryListing listing;
          if (!files.exists(folder) || files.list(folder, listing) != FileError::None) continue;
          for (size_t index = 0; index < listing.size() && found->size() < 24; ++index) {
            const std::string path = paths::join(folder, listing.nameOf(index));
            if (paths::extension(path) != "py") continue;
            OpenFile file = files.open(path);
            std::string start(1024, '\0');
            start.resize(file ? file.read(start.data(), start.size()) : 0);
            const ScriptHeader header = readScriptHeader(start, path);
            found->push_back({path, header.name, iconForScript(header.icon)});
          }
        }
        std::sort(found->begin(), found->end(), [](const ScriptApp& a, const ScriptApp& b) { return a.name < b.name; });
      },
      [this, found] {
        const bool isSame = found->size() == launchable.size() && std::equal(found->begin(), found->end(), launchable.begin(), [](const ScriptApp& a, const ScriptApp& b) { return a.path == b.path && a.name == b.name && a.icon == b.icon; });
        if (!isSame) launchable = std::move(*found);
      });
}

}  // namespace cyborg
