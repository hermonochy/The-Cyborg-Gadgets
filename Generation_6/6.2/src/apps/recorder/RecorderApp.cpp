#include <algorithm>
#include <cmath>

#include "../../AppKit.h"
#include "../../services/DirectoryListing.h"
#include "../files/SaveAsPage.h"

namespace cyborg {

namespace {

constexpr size_t shownPeaks = 120;  // Six seconds.

std::string describeTimeLeft(int64_t seconds) {
  if (seconds < 0) return "";
  if (seconds >= 2 * 3600) return "about " + std::to_string(seconds / 3600) + " hours left";
  return "about " + std::to_string(seconds / 60) + " minutes left";
}

void rename(System& system, const std::string& path, std::function<void(const std::string&)> whenRenamed) {
  ui::dialogs::TextOptions options;
  options.initial = paths::stem(path);
  options.longest = 80;
  ui::dialogs::enterText("Name", options, [&system, path, whenRenamed = std::move(whenRenamed)](const std::string& entered) {
    if (entered.empty() || entered == paths::stem(path)) return;
    const std::string name = entered + "." + paths::extension(path);
    system.recorder.finishNow();  // The file may still be on its way to the card.
    const FileError error = system.files.rename(path, name);
    if (error != FileError::None) return ui::dialogs::message("Not renamed", describe(error));
    whenRenamed(paths::join(paths::parent(path), name));
  });
}

// The recordings of the chosen folder, newest first.
class RecordingsPage : public Page {
 public:
  std::string title() const override { return "Recordings"; }

  void build() override {
    addAction(icons::folder, [this] { openFolder(system().recorder.folder()); });
    list = std::make_unique<ui::VirtualList>(
        content(),
        [this](const ui::ListRow& row, size_t index) {
          const DirectoryListing::Entry& entry = (*listing)[index];
          ui::setText(row.icon, icons::waveform);
          ui::setText(row.title, paths::stem(listing->nameOf(index)));
          const std::string date = entry.modifiedUtc > 0 ? system().time.formatDate(system().time.localAt(entry.modifiedUtc)) + ", " : "";
          ui::setDetail(row, date + formatBytes(entry.size));
          ui::setText(row.trailing, icons::more);
        },
        [this](size_t index) { showMenu(paths::join(system().recorder.folder(), listing->nameOf(index))); });
  }

  void onShow() override { reload(); }
  void onEvent(const Event& event) override {
    if (event.type == EventType::FilesChanged || event.type == EventType::StorageChanged) reload();
  }

 private:
  void openFolder(const std::string& folder) {
    LaunchArguments arguments;
    arguments.path = folder;
    system().apps.openOnTop("files", arguments);
  }

  void reload() {
    const auto loaded = std::make_shared<DirectoryListing>();
    FileService& files = system().files;
    inBackground(
        system().fileJobs,
        [&files, loaded, folder = system().recorder.folder()] {
          DirectoryListing all;
          files.list(folder, all);
          all.sort(SortOrder::Modified, true);
          for (size_t index = 0; index < all.size(); ++index) {
            const std::string name = all.nameOf(index);
            if (!all[index].isFolder && paths::extension(name) == "wav") loaded->add(name.c_str(), false, all[index].size, all[index].modifiedUtc);
          }
        },
        [this, loaded] {
          listing = loaded;
          if (message) lv_obj_delete(message);
          message = listing->size() > 0 ? nullptr : ui::emptyState(content(), icons::microphone, "No recordings yet", "They appear here when you stop recording.");
          list->setCount(listing->size());
        });
  }

  void showMenu(const std::string& path) {
    ui::dialogs::choose(paths::stem(path), {{icons::play, "Play", [this, path] { system().apps.openFile(path); }},
                                            {icons::edit, "Rename", [this, path] { rename(system(), path, [this](const std::string&) { reload(); }); }},
                                            {icons::folder, "Show in Files", [this, path] { openFolder(paths::parent(path)); }},
                                            {icons::trash, "Delete", [this, path] {
                                               ui::dialogs::confirm("Delete recording?", paths::stem(path) + " cannot be brought back.", "Delete", true, [this, path] { remove(path); });
                                             }, true}});
  }

  void remove(const std::string& path) {
    const auto error = std::make_shared<FileError>(FileError::None);
    FileService& files = system().files;
    inBackground(
        system().fileJobs,
        [&files, path, error] {
          FileProgress progress;
          *error = files.perform(FileAction::Delete, {path}, "", progress, nullptr);
        },
        [this, error] {
          if (*error != FileError::None) ui::dialogs::message("Not deleted", describe(*error));
          reload();
        });
  }

  std::shared_ptr<DirectoryListing> listing = std::make_shared<DirectoryListing>();
  std::unique_ptr<ui::VirtualList> list;
  lv_obj_t* message = nullptr;
};

class RecorderSettingsPage : public Page {
 public:
  std::string title() const override { return "Recording"; }

  void build() override {
    lv_obj_t* list = ui::scrollColumn(content());
    ui::sectionLabel(list, "Quality");
    for (int index = 0; index < recordingQualityCount; ++index) {
      const RecordingFormat& format = formatOf(static_cast<RecordingQuality>(index));
      const std::string size = formatBytes(static_cast<uint64_t>(format.bytesPerSecond()) * 60) + " a minute";
      rows.push_back(ui::listRow(list, icons::unchecked, format.name, std::string(format.description) + ", " + size, [this, index] {
        system().recorder.setQuality(static_cast<RecordingQuality>(index));
        update();
      }));
      lv_obj_set_height(rows.back().root, 100);
      lv_label_set_long_mode(rows.back().detail, LV_LABEL_LONG_MODE_WRAP);
      lv_obj_set_height(rows.back().detail, LV_SIZE_CONTENT);
    }
    ui::sectionLabel(list, "Folder");
    folder = ui::listRow(list, icons::folder, "Save to", system().recorder.folder(), [this] {
      app().show<SaveAsPage>(system().files.defaultFolder(), [this](const std::string& chosen) {
        system().recorder.setFolder(chosen);
        update();
      });
    });
    update();
  }

 private:
  void update() {
    for (size_t index = 0; index < rows.size(); ++index) {
      ui::setText(rows[index].icon, static_cast<int>(system().recorder.quality()) == static_cast<int>(index) ? icons::check : "");
    }
    ui::setDetail(folder, system().recorder.folder());
  }

  std::vector<ui::ListRow> rows;
  ui::ListRow folder;
};

class RecorderPage : public Page {
 public:
  std::string title() const override { return "Recorder"; }

  void build() override {
    addAction(icons::list, [this] { app().show<RecordingsPage>(); });
    settingsButton = addAction(icons::tune, [this] { app().show<RecorderSettingsPage>(); });
    reading = ui::label(content(), "", fonts::numberLarge);
    detail = ui::label(content(), "", fonts::caption, colors::muted);
    lv_obj_set_style_text_align(detail, LV_TEXT_ALIGN_CENTER, 0);
    wave = ui::box(content());
    ui::on(wave, LV_EVENT_DRAW_MAIN, [this](lv_event_t* event) { drawWave(event); });
    controls = ui::row(content(), 26);
    lv_obj_set_flex_align(controls, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    ui::fit(controls, [this] {
      const bool isWide = layout::isLandscape();
      lv_obj_align(reading, LV_ALIGN_TOP_MID, 0, isWide ? 0 : 8);
      lv_obj_align(detail, LV_ALIGN_TOP_MID, 0, isWide ? 68 : 82);
      lv_obj_set_size(wave, isWide ? 440 : 362, isWide ? 92 : 128);
      lv_obj_align(wave, LV_ALIGN_TOP_MID, 0, isWide ? 98 : 120);
      lv_obj_set_width(controls, 320);
      lv_obj_align(controls, LV_ALIGN_TOP_MID, 0, isWide ? 200 : 270);
    });
    rebuildControls();
    every(50, [this] { tick(); });
  }

  void onShow() override {
    system().recorder.measureSpace();
    tick();
  }

  void onEvent(const Event& event) override {
    if (event.type == EventType::StorageChanged) system().recorder.measureSpace();
    if (event.type != EventType::RecorderChanged) return;
    if (system().recorder.state() != shownState) rebuildControls();
    tick();
  }

 private:
  RecorderService& recorder() const { return system().recorder; }

  void rebuildControls() {
    shownState = recorder().state();
    lv_obj_clean(controls);
    ui::setEnabled(settingsButton, shownState == RecorderState::Idle);  // The running file cannot change its format.
    if (shownState == RecorderState::Idle) {
      lv_obj_t* record = ui::iconButton(controls, icons::record, ui::ButtonLook::Danger, [this] {
        if (!recorder().start()) ui::dialogs::message("Cannot record", recorder().problem());
      }, 92);
      lv_obj_set_ext_click_area(record, 10);
      return;
    }
    const bool isPaused = shownState == RecorderState::Paused;
    ui::iconButton(controls, isPaused ? icons::record : icons::pause, isPaused ? ui::ButtonLook::Danger : ui::ButtonLook::Secondary,
                   [this, isPaused] { isPaused ? recorder().resume() : recorder().pause(); }, 84);
    ui::iconButton(controls, icons::stop, ui::ButtonLook::Primary, [this] { finish(); }, 84);
  }

  void finish() {
    recorder().stop();
    showSaved(recorder().path());
  }

  void showSaved(const std::string& path) {
    ui::dialogs::ChooseOptions options;
    options.text = "Saved to " + paths::parent(path);
    ui::dialogs::choose(paths::stem(path), {{icons::check, "Done", [] {}},
                                            {icons::edit, "Rename", [this, path] { rename(system(), path, [this](const std::string& renamed) { showSaved(renamed); }); }},
                                            {icons::play, "Play", [this, path] {
                                               recorder().finishNow();
                                               system().apps.openFile(path);
                                             }}},
                        options);
  }

  void tick() {
    const uint32_t elapsed = recorder().elapsedMs();
    ui::setText(reading, formatDuration(elapsed, true));
    const RecorderState state = recorder().state();
    const std::string left = describeTimeLeft(recorder().secondsLeft());
    std::string text = formatOf(recorder().quality()).name;
    if (state == RecorderState::Paused) text = "Paused";
    ui::setText(detail, left.empty() ? text : text + ", " + left);
    if (state == RecorderState::Recording) lv_obj_invalidate(wave);
  }

  // Loudness scrolls in from the right. Quiet sounds are stretched so that speech is visible.
  void drawWave(lv_event_t* event) const {
    lv_area_t area;
    lv_obj_get_coords(wave, &area);
    lv_draw_rect_dsc_t shape;
    lv_draw_rect_dsc_init(&shape);
    shape.radius = 1;
    const std::vector<uint8_t> peaks = recorder().recentPeaks(shownPeaks);
    const int width = lv_area_get_width(&area), middle = (area.y1 + area.y2) / 2, half = lv_area_get_height(&area) / 2;
    const bool isRunning = recorder().state() == RecorderState::Recording;
    for (size_t bar = 0; bar < shownPeaks; ++bar) {
      const size_t missing = shownPeaks - peaks.size();
      const int loudness = bar < missing ? 0 : peaks[bar - missing];
      const int reach = std::max(1, static_cast<int>(std::sqrt(loudness / 255.0f) * half));
      shape.bg_color = bar < missing ? color(colors::outline) : isRunning ? Theme::instance().accent() : color(colors::muted);
      const int x = area.x1 + static_cast<int>(bar) * width / static_cast<int>(shownPeaks);
      const lv_area_t line = {x, middle - reach, x + 1, middle + reach};
      lv_draw_rect(lv_event_get_layer(event), &shape, &line);
    }
  }

  RecorderState shownState = RecorderState::Idle;
  lv_obj_t *reading = nullptr, *detail = nullptr, *wave = nullptr, *controls = nullptr, *settingsButton = nullptr;
};

class RecorderApp : public App {
 public:
  void onOpen(const LaunchArguments&) override { show<RecorderPage>(); }
};

const AppRegistration registration({"recorder", "Recorder", icons::microphone, 125, [] { return std::make_unique<RecorderApp>(); }});

}  // namespace

}  // namespace cyborg
