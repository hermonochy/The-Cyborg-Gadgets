#include <algorithm>

#include "../../services/BuiltInFiles.h"
#include "../../services/DirectoryListing.h"
#include "ScriptPages.h"

namespace cyborg {

namespace {

constexpr const char* examplesFolder = "Scripts/Examples";

constexpr size_t largestScript = 256 * 1024;

struct ScriptEntry {
  std::string path;
  ScriptHeader header;
  bool isExample = false;
};

// The file of the system that belongs at this place.
const BuiltInFile* builtInAt(const std::string& path) {
  const std::string home = FileService::internalFolder() + "/";
  return path.starts_with(home) ? findBuiltInFile(path.substr(home.size())) : nullptr;
}

// ---- Commands ----

class CommandsPage : public Page {
 public:
  explicit CommandsPage(int shownGroup = -1) : group(shownGroup) {}
  std::string title() const override { return group < 0 ? "Commands" : CommandTable::groups()[static_cast<size_t>(group)].name; }

  void build() override {
    lv_obj_t* list = ui::scrollColumn(content());
    if (group < 0) {
      ui::paragraph(list, "Scripts are written in Python. These modules reach the watch, for example with: from watch import display", fonts::caption);
      const auto& groups = CommandTable::groups();
      for (size_t index = 0; index < groups.size(); ++index) {
        ui::listRow(list, groups[index].isModule ? icons::code : icons::puzzle, groups[index].name, groups[index].help, [this, index] { app().show<CommandsPage>(static_cast<int>(index)); });
      }
      return;
    }
    const CommandGroup& shown = CommandTable::groups()[static_cast<size_t>(group)];
    ui::paragraph(list, shown.help, fonts::caption);
    for (const Command& command : shown.commands) {
      lv_obj_t* card = ui::card(list);
      lv_obj_set_style_pad_row(card, 4, 0);
      ui::paragraph(card, std::string(shown.isModule ? shown.name : "") + "." + command.name + "(" + command.signature + ")", fonts::monoSmall, lv_color_to_u32(Theme::instance().accent()) & 0xFFFFFF);
      ui::paragraph(card, command.help, fonts::caption, colors::text);
    }
  }

 private:
  int group;
};

// ---- One script ----

class ScriptPage : public Page {
 public:
  explicit ScriptPage(std::string scriptPath) : path(std::move(scriptPath)) {}
  std::string title() const override { return paths::stem(path); }

  void build() override { list = ui::scrollColumn(content()); }
  void onShow() override {
    const auto start = std::make_shared<std::string>();
    const auto error = std::make_shared<FileError>();
    const auto isChanged = std::make_shared<bool>(false);
    FileService& files = system().files;
    inBackground(
        system().fileJobs,
        [&files, path = path, start, error, isChanged] {
          LargeVector<char> source;
          *error = files.read(path, source, largestScript);
          start->assign(source.begin(), source.begin() + static_cast<std::ptrdiff_t>(std::min<size_t>(source.size(), 4096)));
          if (const BuiltInFile* original = builtInAt(path)) *isChanged = !isUnchanged(files, *original);
        },
        [this, start, error, isChanged] { show(*start, *error, *isChanged); });
  }

 private:
  void show(const std::string& start, FileError error, bool isChanged) {
    lv_obj_clean(list);
    if (error != FileError::None) {
      ui::emptyState(list, icons::warning, "Cannot open this script", describe(error));
      if (isChanged) offerOriginal();
      return;
    }
    const ScriptHeader header = readScriptHeader(start, path);
    setTitle(header.name);
    lv_obj_t* card = ui::card(list);
    ui::paragraph(card, header.description.empty() ? "This script does not say what it does. Look at it before you run it if you did not write it yourself." : header.description, fonts::body, colors::text);
    ui::paragraph(card, path, fonts::caption);
    lv_obj_set_width(ui::button(list, "Run", ui::ButtonLook::Primary, [this] { app().show<RunPage>(path); }, icons::play), LV_PCT(100));
    lv_obj_set_width(ui::button(list, "Edit", ui::ButtonLook::Secondary, [this] {
                       LaunchArguments arguments;
                       arguments.path = path;
                       system().apps.openOnTop("notepad", arguments);
                     }, icons::edit), LV_PCT(100));
    if (paths::name(paths::parent(path)) != "Apps") {
      ui::listRow(list, icons::grid, "Add to the applications", "A copy goes into Scripts/Apps", [this] { addToApplications(); });
    }
    if (isChanged) offerOriginal();
    std::string allowed;
    for (int index = 0; index <= static_cast<int>(ScriptPermission::Background); ++index) {
      if (system().scripts->isGranted(path, static_cast<ScriptPermission>(index))) allowed += (allowed.empty() ? "" : "; ") + std::string(describe(static_cast<ScriptPermission>(index)));
    }
    ui::paragraph(list, allowed.empty() ? "It has to ask before it uses the internet, the microphones, Bluetooth or files outside the Scripts folder." : "It may, without asking: " + allowed + ".", fonts::caption);
  }

  void offerOriginal() {
    ui::listRow(list, icons::restart, "Restore the example", "As it came with the watch", [this] {
      ui::dialogs::confirm("Restore the example?", "Your changes to this file are lost.", "Restore", true, [this] {
        FileService& files = system().files;
        inBackground(system().fileJobs, [&files, original = builtInAt(path)] { restoreBuiltInFile(files, *original); }, [this] { onShow(); });
      });
    });
  }

  void addToApplications() {
    const auto error = std::make_shared<FileError>();
    FileService& files = system().files;
    inBackground(
        system().fileJobs,
        [&files, from = path, error] {
          const std::string folder = paths::join(ScriptSession::scriptsFolder(files), "Apps");
          LargeVector<char> source;
          *error = files.read(from, source, largestScript);
          if (*error != FileError::None) return;
          files.createFolders(folder);
          const std::string to = paths::join(folder, paths::name(from));
          *error = files.exists(to) ? FileError::AlreadyExists : files.replaceContent(to, source.data(), source.size());
        },
        [this, error] {
          if (*error != FileError::None) return ui::dialogs::message("Not added", describe(*error));
          system().events.post({EventType::FilesChanged});
          system().shell.toast("Added to the applications");
        });
  }

  std::string path;
  lv_obj_t* list = nullptr;
};

// ---- Settings ----

class ScriptSettingsPage : public Page {
 public:
  std::string title() const override { return "Script settings"; }
  void build() override {
    lv_obj_t* list = ui::scrollColumn(content());
    memory = ui::listRow(list, icons::cpu, "Memory for a script", "", [this] {
      static constexpr int sizes[] = {128, 256, 512, 1024, 2048, 3072};
      std::vector<std::string> names;
      int chosen = -1;
      for (int index = 0; index < 6; ++index) {
        names.push_back(formatBytes(static_cast<uint64_t>(sizes[index]) * 1024));
        if (sizes[index] == static_cast<int>(system().scripts->limits.memoryKb)) chosen = index;
      }
      ui::dialogs::pick("Memory", names, chosen, [this](int index) {
        system().scripts->limits.memoryKb = static_cast<size_t>(sizes[index]);
        changed();
      });
    });
    seconds = ui::listRow(list, icons::hourglass, "Longest computation", "", [this] {
      static constexpr int limits[] = {5, 15, 60, 300, 1800, 0};
      std::vector<std::string> names;
      int chosen = -1;
      for (int index = 0; index < 6; ++index) {
        names.push_back(describe(limits[index]));
        if (limits[index] == system().scripts->limits.longestSeconds) chosen = index;
      }
      ui::dialogs::pick("Longest computation", names, chosen, [this](int index) {
        system().scripts->limits.longestSeconds = limits[index];
        changed();
      });
    });
    ui::paragraph(list, "A script that computes for longer than this without a pause is stopped. Waiting, for example in time.sleep(), does not count.", fonts::caption);
    ui::listRow(list, icons::shieldLock, "Take back permissions", "Every script asks again", [this] {
      system().scripts->revokeAll();
      system().shell.toast("Scripts will ask again");
    });
    ui::paragraph(list, "Scripts cannot read the passwords of networks or the settings of the watch, and they reach its hardware only through the listed commands. That guards against mistakes and curiosity. It has not been examined as protection against a determined attacker, so run only scripts you trust.", fonts::caption);
    update();
  }

 private:
  static std::string describe(int limit) { return limit == 0 ? "No limit" : limit < 60 ? std::to_string(limit) + " seconds" : counted(static_cast<size_t>(limit / 60), "minute", "minutes"); }
  void changed() {
    system().scripts->saveOptions();
    update();
  }
  void update() {
    ui::setDetail(memory, formatBytes(system().scripts->limits.memoryKb * 1024) + ", from the next start");
    ui::setDetail(seconds, describe(system().scripts->limits.longestSeconds));
  }
  ui::ListRow memory, seconds;
};

// ---- Start ----

constexpr const char* emptyTemplate = "# name: %s\n# icon: script\n\"\"\"What it does.\"\"\"\n\nprint(\"Hello from the watch\")\n";
constexpr const char* drawingTemplate = R"(# name: %s
# icon: palette
"""Draws a picture and follows the finger."""
import time
from watch import display, touch

while True:
    display.clear("black")
    display.text("Touch me", display.width() // 2, 20, "white", "large", "center")
    x, y = touch.position()
    display.fill_circle(x, y, 40 if touch.is_down() else 15, "accent")
    display.show()
    time.sleep_ms(20)
)";
constexpr const char* buttonsTemplate = R"(# name: %s
# icon: star
"""Counts how often a button is pressed."""
from watch import app, ui

count = app.load("count", 0)

def press():
    global count
    count += 1
    label.text(count)
    app.save("count", count)

ui.title("Counter")
label = ui.label(count, "digits")
ui.button("Press", press, "plus")
app.run()
)";

class ScriptsPage : public Page {
 public:
  std::string title() const override { return "Scripts"; }

  void build() override {
    addAction(icons::help, [this] { app().show<CommandsPage>(); });
    addAction(icons::settings, [this] { app().show<ScriptSettingsPage>(); });
    list = ui::scrollColumn(content());
  }
  void onShow() override { reload(); }
  void onEvent(const Event& event) override {
    if (event.type == EventType::StorageChanged) reload();
  }

 private:
  void reload() {
    const auto found = std::make_shared<std::vector<ScriptEntry>>();
    FileService& files = system().files;
    inBackground(
        system().fileJobs,
        [&files, found] {
          std::vector<std::string> places;
          for (const std::string& home : ScriptSession::scriptsFolders(files)) places.insert(places.end(), {home, paths::join(home, "Apps")});
          const std::string examples = paths::join(FileService::internalFolder(), examplesFolder);
          places.push_back(examples);
          for (const std::string& place : places) {
            DirectoryListing listing;
            if (!files.exists(place) || files.list(place, listing) != FileError::None) continue;
            for (size_t index = 0; index < listing.size() && found->size() < 100; ++index) {
              const std::string path = paths::join(place, listing.nameOf(index));
              if (listing[index].isFolder || paths::extension(path) != "py") continue;
              OpenFile file = files.open(path);
              std::string start(1024, '\0');
              start.resize(file ? file.read(start.data(), start.size()) : 0);
              found->push_back({path, readScriptHeader(start, path), place == examples});
            }
          }
          std::sort(found->begin(), found->end(), [](const ScriptEntry& a, const ScriptEntry& b) { return a.isExample != b.isExample ? b.isExample : a.header.name < b.header.name; });
        },
        [this, found] { show(*found); });
  }

  void show(const std::vector<ScriptEntry>& scripts) {
    const int position = lv_obj_get_scroll_y(list);
    lv_obj_clean(list);
    lv_obj_t* row = ui::row(list, 8);
    ui::grow(ui::button(row, "Shell", ui::ButtonLook::Primary, [this] { app().show<ShellPage>(); }, icons::terminal));
    ui::grow(ui::button(row, "New", ui::ButtonLook::Secondary, [this] { create(); }, icons::filePlus));
    if (scripts.empty() || scripts.front().isExample) ui::paragraph(list, "Write a script here or copy .py files into the folder \"Scripts\". Those in \"Scripts/Apps\" also appear among the applications.", fonts::caption);
    const ScriptEntry* last = nullptr;
    for (const ScriptEntry& script : scripts) {
      if (!last || last->isExample != script.isExample) ui::sectionLabel(list, script.isExample ? "Examples, ready to run and to change" : "Your scripts");
      ui::listRow(list, iconForScript(script.header.icon), script.header.name, script.header.description, [this, path = script.path] { app().show<ScriptPage>(path); });
      last = &script;
    }
    lv_obj_update_layout(list);
    lv_obj_scroll_to_y(list, position, LV_ANIM_OFF);
  }

  void create() {
    const auto ask = [this](const char* text) {
      ui::dialogs::TextOptions options;
      options.placeholder = "Name";
      options.longest = 40;
      ui::dialogs::enterText("New script", options, [this, text](const std::string& name) { write(name, text); });
    };
    ui::dialogs::choose("New script", {{icons::file, "Empty", [ask] { ask(emptyTemplate); }}, {icons::palette, "With a picture", [ask] { ask(drawingTemplate); }}, {icons::list, "With buttons", [ask] { ask(buttonsTemplate); }}});
  }

  void write(const std::string& name, const char* text) {
    if (paths::validateName(name) != FileError::None) return ui::dialogs::message("Not possible", describe(paths::validateName(name)));
    std::string source(text);
    source.replace(source.find("%s"), 2, name);
    const std::string folder = ScriptSession::scriptsFolder(system().files);
    const auto path = std::make_shared<std::string>();
    const auto error = std::make_shared<FileError>();
    FileService& files = system().files;
    inBackground(
        system().fileJobs,
        [&files, folder, name, source, path, error] {
          files.createFolders(folder);
          *path = paths::join(folder, files.unusedName(folder, name + ".py"));
          *error = files.replaceContent(*path, source.data(), source.size());
        },
        [this, path, error] {
          if (*error != FileError::None) return ui::dialogs::message("Not created", describe(*error));
          LaunchArguments arguments;
          arguments.path = *path;
          system().apps.openOnTop("notepad", arguments);
        });
  }

  lv_obj_t* list = nullptr;
};

// A path alone shows the script. Only "run" as text, which comes from a Run button elsewhere, starts it.
class ScriptsApp : public App {
 public:
  void onOpen(const LaunchArguments& arguments) override {
    if (arguments.path.empty()) {
      show<ScriptsPage>();
    } else if (arguments.text == "run") {
      show<RunPage>(arguments.path);
    } else if (arguments.text == "app") {
      show<RunPage>(arguments.path, false);
    } else {
      show<ScriptPage>(arguments.path);
    }
  }
};

const AppRegistration registration({"scripts", "Scripts", icons::terminal, 118, [] { return std::make_unique<ScriptsApp>(); }, {{"py", FileKind::Text}}});

}  // namespace

}  // namespace cyborg
