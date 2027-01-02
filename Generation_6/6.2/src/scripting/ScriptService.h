#pragma once

#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "ScriptSession.h"

namespace cyborg {

// A script that has a place among the applications: its file lies in Scripts/Apps.
struct ScriptApp {
  std::string path;
  std::string name;
  const char* icon;
};

struct ScriptHeader {
  std::string name, description;
  std::string icon;
};
// Reads "# name: …", "# icon: …" and the first words of a script's own description.
ScriptHeader readScriptHeader(const std::string& source, const std::string& path);
const char* iconForScript(const std::string& name);

// Runs one script at a time, remembers what each of them may do, and makes sure that they can always be stopped.
class ScriptService {
 public:
  static constexpr int smallestMemoryKb = 128, largestMemoryKb = 3072;

  explicit ScriptService(System& owner) : system(owner) {}
  void begin();
  void supervise();  // Called on every pass of the main loop.

  // Ends whatever runs and starts something else. The result is null when there is not enough memory.
  void start(ScriptProgram program, std::function<void(ScriptSession*)> whenStarted);
  ScriptSession* session() const { return current.get(); }
  bool isRunning() const { return current && isActive; }
  void stop();
  void leave();  // The page of the script has been closed: stops it unless it may go on in the background.

  ScriptLimits limits;
  void saveOptions() const;
  bool isGranted(const std::string& path, ScriptPermission permission) const;
  void grant(const std::string& path, ScriptPermission permission);
  void revokeAll();
  // Scripts among the applications start without a further question once they have been run in the same version.
  bool isApproved(const std::string& path, uint32_t version) const;
  void approve(const std::string& path, uint32_t version);

  const std::vector<ScriptApp>& apps() const { return launchable; }
  void findApps();   // Looks through the folder again in the background.

 private:
  void launch();

  System& system;
  std::shared_ptr<ScriptSession> current;
  bool isActive = false;
  std::unique_ptr<ScriptProgram> next;
  std::function<void(ScriptSession*)> whenNextStarted;
  std::map<std::string, std::set<int>> grants;   // By path: what the user has allowed for good.
  std::map<std::string, uint32_t> approved;      // By path: the version that was run last.
  std::set<int> allowedNow;                      // For the running script, until it ends.
  std::vector<ScriptApp> launchable;
  EventBus::Subscription subscription;
};

}  // namespace cyborg
