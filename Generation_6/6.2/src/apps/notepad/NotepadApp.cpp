#include "../../AppKit.h"
#include "NotepadPages.h"

namespace cyborg {

namespace {

constexpr const char* storeName = "notepad";
constexpr const char* draftStore = "draft";
constexpr const char* draftText = "/flash/system/draft.txt";

class NotesPage : public Page {
 public:
  explicit NotesPage(NotepadState& shared) : state(shared) {}
  std::string title() const override { return "Notepad"; }
  void build() override { list = ui::scrollColumn(content()); }

  void onShow() override {
    lv_obj_clean(list);
    lv_obj_set_width(ui::button(list, "New note", ui::ButtonLook::Primary, [this] { app().show<EditorPage>(state, std::string()); }, icons::plus), LV_PCT(100));
    ui::listRow(list, icons::folder, "Open a file", "In the file explorer", [this] { system().apps.openOnTop("files"); });
    if (state.recent.empty()) return;
    ui::sectionLabel(list, "Recent");
    for (const std::string& path : state.recent) {
      ui::listRow(list, icons::fileText, paths::name(path), paths::parent(path), [this, path] { app().show<EditorPage>(state, path); });
    }
  }

 private:
  NotepadState& state;
  lv_obj_t* list = nullptr;
};

class NotepadApp : public App {
 public:
  void onOpen(const LaunchArguments& arguments) override {
    load();
    if (!arguments.path.empty()) {
      show<EditorPage>(state, arguments.path).goToLine(std::atoi(arguments.text.c_str()));
      return;
    }
    show<NotesPage>(state);
    recoverDraft();
  }

  void onSuspend() override {
    JsonDocument document(LargeJsonAllocator::instance());
    document["size"] = state.textSize;
    document["wraps"] = state.wraps;
    document["recent"].to<JsonArray>();
    for (const std::string& path : state.recent) document["recent"].add(path);
    system().store.save(storeName, document);
  }

  // Closing the notepad from its own pages asks about unsaved text. This catches every other way out:
  // the home button, deep sleep and restarts.
  void saveState(JsonObject) const override {
    const EditorPage* editor = state.editor;
    if (!editor || !editor->hasUnsavedText()) return;
    JsonDocument document(LargeJsonAllocator::instance());
    document["path"] = editor->filePath();
    document["pending"] = true;
    const auto text = std::make_shared<LargeVector<char>>(editor->text());
    FileService& files = system().files;
    system().fileJobs.submit([&files, text] { files.replaceContent(draftText, text->data(), text->size()); });
    system().store.save(draftStore, document);
  }

 private:
  void load() {
    JsonDocument document(LargeJsonAllocator::instance());
    if (!system().store.load(storeName, document)) return;
    state.textSize = document["size"] | state.textSize;
    state.wraps = document["wraps"] | state.wraps;
    for (const JsonVariantConst path : document["recent"].as<JsonArrayConst>()) state.recent.push_back(path | "");
  }

  void recoverDraft() {
    JsonDocument document(LargeJsonAllocator::instance());
    if (!system().store.load(draftStore, document) || !(document["pending"] | false)) return;
    NotepadDraft draft;
    draft.path = document["path"] | "";
    document["pending"] = false;
    system().store.save(draftStore, document);
    if (system().files.read(draftText, draft.text, editableBytes * 2) == FileError::None && !draft.text.empty()) show<EditorPage>(state, std::move(draft));
  }

  NotepadState state;
};

const AppRegistration registration({"notepad", "Notepad", icons::notes, 110, [] { return std::make_unique<NotepadApp>(); },
                                    {{"txt", FileKind::Text}, {"md", FileKind::Text}, {"csv", FileKind::Text}, {"json", FileKind::Text}, {"log", FileKind::Text},
                                     {"ini", FileKind::Text}, {"cfg", FileKind::Text}, {"conf", FileKind::Text}, {"yaml", FileKind::Text}, {"yml", FileKind::Text},
                                     {"xml", FileKind::Text}, {"html", FileKind::Text}, {"css", FileKind::Text}, {"js", FileKind::Text},
                                     {"c", FileKind::Text}, {"cpp", FileKind::Text}, {"h", FileKind::Text}, {"ino", FileKind::Text}},
                                    {"py"},
                                    [](System& system) {
                                      JsonDocument document(LargeJsonAllocator::instance());
                                      if (!system.store.load(storeName, document)) return;
                                      document.remove("recent");
                                      system.store.save(storeName, document);
                                    }});

}  // namespace

}  // namespace cyborg
