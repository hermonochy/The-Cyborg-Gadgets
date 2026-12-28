#include "FileOperation.h"

#include "../../AppKit.h"

namespace cyborg {

// Outlives the operation object until the file task has noticed the cancellation.
struct FileOperation::Shared {
  FileProgress progress;
  Signal answered;
  ConflictAnswer answer;
  FileError result = FileError::None;
  bool isAbandoned = false;  // Only touched by the interface task.
  Done whenDone;

  void reply(ConflictChoice choice, bool applyToAll) {
    answer = {choice, applyToAll};
    answered.give();
  }
};

namespace {

const char* titleOf(FileAction action) {
  switch (action) {
    case FileAction::Copy:
      return "Copying";
    case FileAction::Move:
      return "Moving";
    case FileAction::Delete:
      return "Deleting";
  }
  return "";
}

}  // namespace

FileOperation::FileOperation(System& owner, FileAction action, std::vector<std::string> sources, std::string destination, Done whenDone)
    : system(owner), shared(std::make_shared<Shared>()), awake(owner.power.keepAwake(AwakeLock::System)) {
  shared->whenDone = std::move(whenDone);
  dialog = std::make_unique<ui::dialogs::Progress>(titleOf(action), [shared = shared] { shared->progress.cancelled = true; });
  timer = lv_timer_create([](lv_timer_t* fired) { static_cast<FileOperation*>(lv_timer_get_user_data(fired))->update(); }, 150, this);
  update();

  const auto askConflict = [shared = shared, &loop = owner.loop](const std::string& path) {
    loop.post([shared, path] { askAboutConflict(shared, path); });
    shared->answered.take();
    return shared->answer;
  };
  owner.fileJobs.submit(
      [shared = shared, &files = owner.files, action, sources = std::move(sources), destination = std::move(destination), askConflict] {
        shared->result = files.perform(action, sources, destination, shared->progress, askConflict);
      },
      [this, shared = shared] {
        if (shared->isAbandoned) return;
        dialog->close();
        // The handler normally destroys this object.
        const Done done = std::move(shared->whenDone);
        done(shared->result);
      });
}

FileOperation::~FileOperation() {
  lv_timer_delete(timer);
  shared->isAbandoned = true;
  shared->progress.cancelled = true;
  shared->reply(ConflictChoice::Cancel, true);  // In case the file task is waiting for an answer.
}

void FileOperation::askAboutConflict(const std::shared_ptr<Shared>& shared, const std::string& path) {
  if (shared->isAbandoned) return;
  const auto forAll = std::make_shared<bool>(false);
  const auto reply = [shared, forAll](ConflictChoice choice) { return [shared, forAll, choice] { shared->reply(choice, *forAll); }; };
  ui::dialogs::ChooseOptions options;
  options.text = paths::name(path) + " is already there.";
  options.toggleText = "Same for the rest";
  options.toggled = forAll;
  options.whenDismissed = reply(ConflictChoice::Cancel);
  ui::dialogs::choose("Already exists", {{icons::copy, "Keep both", reply(ConflictChoice::Rename)},
                                         {icons::next, "Skip it", reply(ConflictChoice::Skip)},
                                         {icons::swap, "Replace it", reply(ConflictChoice::Overwrite), true}},
                      options);
}

void FileOperation::update() {
  const uint64_t done = shared->progress.bytesDone, total = shared->progress.bytesTotal;
  const uint32_t items = shared->progress.itemsDone, allItems = shared->progress.itemsTotal;
  std::string text = allItems == 0 ? "Counting files..." : std::to_string(items) + " of " + std::to_string(allItems);
  if (total > 0) text += "\n" + formatBytes(done) + " of " + formatBytes(total);
  const int percent = total > 0 ? static_cast<int>(done * 100 / total) : allItems > 0 ? static_cast<int>(items * 100 / allItems) : 0;
  dialog->update(text, percent);
}

}  // namespace cyborg
