#include <algorithm>
#include <cstring>

#include "../../AppKit.h"
#include "../../ui/Clipboard.h"
#include "../files/SaveAsPage.h"
#include "NotepadPages.h"

namespace cyborg {

namespace {

constexpr size_t recentFiles = 8;
const lv_font_t* const textFonts[] = {fonts::monoSmall, fonts::mono, fonts::monoLarge};

}  // namespace

std::string EditorPage::title() const { return path.empty() ? "New note" : paths::name(path); }

void EditorPage::build() {
  lv_obj_t* play = isScript() ? addAction(icons::play, [this] { run(); }) : nullptr;
  readingActions = {addAction(icons::search, [this] { askForSearch(); }), addAction(icons::more, [this] { showMenu(); })};
  if (play) readingActions.push_back(play);
  typingActions = {addAction(icons::undo, [this] { editor->undo(); }), addAction(icons::redo, [this] { editor->redo(); }),
                   addAction(icons::paste, [this] { showEditMenu(); }), addAction(icons::check, [this] { setTyping(false); })};
  selectionActions = {addAction(icons::cut,
                                [this] {
                                  ui::clipboard() = editor->selectedText();
                                  editor->insert("");
                                }),
                      addAction(icons::copy,
                                [this] {
                                  ui::clipboard() = editor->selectedText();
                                  editor->clearSelection();
                                  system().shell.toast("Copied");
                                }),
                      addAction(icons::paste, [this] { showEditMenu(); }), addAction(icons::close, [this] { editor->clearSelection(); })};
  searchActions = {addAction(icons::arrowUp, [this] { find(true); }), addAction(icons::arrowDown, [this] { find(false); }), addAction(icons::close, [this] {
                     isSearching = false;
                     editor->clearSelection();
                   })};
  editorBox = ui::box(content());
  lv_obj_set_width(editorBox, LV_PCT(100));
  ui::fit(editorBox, [this] { arrange(); });
  editor = std::make_unique<TextEditor>(editorBox, document,
                                        TextEditor::Handlers{[this] { updateHeader(); }, [this] {
                                                               if (!isReadOnly && !isSearching) setTyping(true);
                                                             }});
  applyStyle();
  updateHeader();
  state.editor = this;
  if (!draft.empty()) {
    isRecovered = true;
    showLoaded(FileError::None, draft);
    draft = {};
    system().shell.toast("Unsaved text recovered");
  } else if (path.empty()) {
    setTyping(true);
  } else {
    load(0);
  }
  if (!path.empty()) lease = system().files.lease(path);
}

// ---- Loading ----

void EditorPage::load(uint32_t offset) {
  struct Loaded {
    LargeVector<char> content;
    uint32_t size = 0;
    FileError error = FileError::None;
  };
  const auto loaded = std::make_shared<Loaded>();
  FileService& files = system().files;
  busy = ui::busySpinner(content());
  lv_obj_align(busy, LV_ALIGN_CENTER, 0, -40);
  inBackground(
      system().fileJobs,
      [&files, loaded, path = path, offset] {
        OpenFile file = files.open(path);
        if (!file) {
          loaded->error = files.exists(path) ? FileError::Failed : FileError::NotFound;
          return;
        }
        loaded->size = file.size();
        loaded->content.resize(std::min<size_t>(editableBytes, file.size() - std::min(offset, file.size())));
        file.seek(offset);
        if (file.read(loaded->content.data(), loaded->content.size()) != loaded->content.size()) loaded->error = FileError::Failed;
      },
      [this, loaded, offset] {
        lv_obj_delete(busy);
        partOffset = offset;
        fileSize = loaded->size;
        isPartial = loaded->size > editableBytes;
        showLoaded(loaded->error, loaded->content);
      });
}

void EditorPage::showLoaded(FileError error, const LargeVector<char>& loaded) {
  if (error != FileError::None) {
    isReadOnly = true;
    ui::emptyState(content(), icons::warning, "Cannot open this file", describe(error));
    updateHeader();
    return;
  }
  // A null byte means that this is not text. It can be looked at, but editing would damage it.
  const bool isBinary = std::memchr(loaded.data(), 0, loaded.size()) != nullptr;
  isReadOnly = isPartial || isBinary;
  document.assign(loaded.data(), loaded.size());
  lineBreak = document.find("\r\n", 0) != TextDocument::npos ? "\r\n" : "\n";
  editor->setReadOnly(isReadOnly);
  editor->documentReplaced();
  editor->setCursor(0);
  if (wantedLine > 1) {
    size_t start = 0;
    for (int line = 1; line < wantedLine && start != TextDocument::npos; ++line) {
      start = document.find("\n", start);
      if (start != TextDocument::npos) ++start;
    }
    if (start != TextDocument::npos) editor->select(start, std::min(document.find("\n", start), document.size()));
  }
  if (isPartial) {
    const uint32_t end = std::min<uint32_t>(fileSize, partOffset + editableBytes);
    system().shell.toast("Read-only: " + formatBytes(partOffset) + " to " + formatBytes(end) + " of " + formatBytes(fileSize));
  } else if (isBinary) {
    system().shell.toast("Not a text file, shown read-only");
  }
  if (!path.empty() && !isRecovered) remember(path);
  updateHeader();
}

// ---- Interface ----

void EditorPage::applyStyle() {
  state.textSize = std::clamp(state.textSize, 0, 2);
  editor->setStyle(textFonts[state.textSize], state.wraps);
}

void EditorPage::updateHeader() {
  if (!editor) return;
  setTitle((hasUnsavedText() ? "• " : "") + title());
  const bool isSelected = editor->hasSelection() && !isSearching;
  const auto show = [](const std::vector<lv_obj_t*>& actions, bool visible) {
    for (lv_obj_t* action : actions) lv_obj_set_flag(action, LV_OBJ_FLAG_HIDDEN, !visible);
  };
  show(searchActions, isSearching);
  show(selectionActions, isSelected);
  if (isReadOnly) lv_obj_add_flag(selectionActions[0], LV_OBJ_FLAG_HIDDEN);
  if (isReadOnly) lv_obj_add_flag(selectionActions[2], LV_OBJ_FLAG_HIDDEN);
  show(typingActions, isTyping && !isSelected && !isSearching);
  show(readingActions, !isTyping && !isSelected && !isSearching);
  ui::setEnabled(typingActions[0], document.canUndo());
  ui::setEnabled(typingActions[1], document.canRedo());
}

void EditorPage::setTyping(bool typing) {
  if (typing == isTyping) return;
  isTyping = typing;
  editor->setCursorVisible(typing);
  if (typing) {
    keys = ui::keyboard(content(), [this](const ui::Key& key) {
      switch (key.type) {
        case ui::Key::Type::Text:
          return editor->insert(key.text);
        case ui::Key::Type::Backspace:
          return editor->backspace();
        case ui::Key::Type::Enter:
          return editor->insert(lineBreak + nextIndent());
        case ui::Key::Type::Left:
          return editor->moveCursor(-1);
        case ui::Key::Type::Right:
          return editor->moveCursor(1);
      }
    });
  } else {
    lv_obj_delete_async(keys);
    lv_obj_add_flag(keys, LV_OBJ_FLAG_HIDDEN);
    keys = nullptr;
  }
  arrange();
  editor->resized();
  updateHeader();
}

void EditorPage::arrange() { lv_obj_set_height(editorBox, layout::height - layout::contentTop - (keys ? ui::keyboardHeight() : 0)); }

void EditorPage::onTurn() { editor->rewrap(); }

void EditorPage::showMenu() {
  std::vector<ui::dialogs::Choice> choices;
  if (!isReadOnly) {
    choices.push_back({icons::save, "Save", [this] { save(); }});
    choices.push_back({icons::filePlus, "Save as", [this] { saveAs(); }});
  }
  if (isPartial && partOffset + editableBytes < fileSize) choices.push_back({icons::arrowDown, "Next part", [this] { load(partOffset + editableBytes); }});
  if (isPartial && partOffset > 0) choices.push_back({icons::arrowUp, "Previous part", [this] { load(partOffset - editableBytes); }});
  choices.push_back({icons::textSize, "Text size", [this] {
                       ui::dialogs::pick("Text size", {"Small", "Medium", "Large"}, state.textSize, [this](int size) {
                         state.textSize = size;
                         applyStyle();
                       });
                     }});
  choices.push_back({icons::wrap, state.wraps ? "Do not wrap lines" : "Wrap lines", [this] {
                       state.wraps = !state.wraps;
                       applyStyle();
                     }});
  choices.push_back({icons::selectAll, "Select all", [this] { editor->selectAll(); }});
  ui::dialogs::choose(title(), std::move(choices));
}

// Python depends on how far lines are indented, so a new line starts below the last one.
std::string EditorPage::nextIndent() const {
  if (!isScript()) return "";
  size_t start = editor->selectionStart();
  bool isBlock = false, isKnown = false;
  while (start > 0) {
    const size_t before = document.previous(start);
    const uint32_t character = document.characterAt(before);
    if (character == '\n') break;
    if (!isKnown && character != ' ') {
      isBlock = character == ':';
      isKnown = true;
    }
    start = before;
  }
  std::string indent;
  while (start < editor->selectionStart() && document.characterAt(start) == ' ') {
    indent += ' ';
    start = document.next(start);
  }
  return isBlock ? indent + "    " : indent;
}

void EditorPage::run() {
  const auto open = [this] {
    LaunchArguments arguments;
    arguments.path = path;
    arguments.text = "run";
    system().apps.openOnTop("scripts", arguments);
  };
  hasUnsavedText() ? save(open) : open();
}

void EditorPage::showEditMenu() {
  std::vector<ui::dialogs::Choice> choices;
  if (!ui::clipboard().empty()) choices.push_back({icons::paste, "Paste", [this] { editor->insert(ui::clipboard()); }});
  choices.push_back({icons::selectAll, "Select all", [this] { editor->selectAll(); }});
  choices.push_back({icons::search, "Find", [this] { askForSearch(); }});
  choices.push_back({icons::save, "Save", [this] { save(); }});
  ui::dialogs::choose("Edit", std::move(choices));
}

// ---- Search ----

void EditorPage::askForSearch() {
  ui::dialogs::TextOptions options;
  options.initial = searchText;
  options.longest = 60;
  ui::dialogs::enterText("Find", options, [this](const std::string& text) {
    if (text.empty()) return;
    searchText = text;
    setTyping(false);
    isSearching = true;
    find(false);
    updateHeader();
  });
}

void EditorPage::find(bool backwards) {
  // The current match is selected, so continue just past or before it.
  const size_t start = editor->selectionStart();
  size_t found = document.find(searchText, backwards ? start : editor->hasSelection() ? start + 1 : start, backwards);
  if (found == TextDocument::npos) {
    found = document.find(searchText, backwards ? document.size() : 0, backwards);
    system().shell.toast(found == TextDocument::npos ? "Not found" : backwards ? "Continued from the end" : "Continued from the start");
  }
  if (found != TextDocument::npos) editor->select(found, found + searchText.size());
}

// ---- Saving ----

void EditorPage::save(std::function<void()> whenSaved) {
  if (path.empty()) return saveAs(std::move(whenSaved));
  write(path, std::move(whenSaved));
}

void EditorPage::saveAs(std::function<void()> whenSaved) {
  setTyping(false);
  const std::string folder = path.empty() ? system().files.defaultFolder() : paths::parent(path);
  // An unnamed note is called after its first words.
  std::string name = path.empty() ? document.slice(0, std::min<size_t>(document.find("\n", 0), 24)) : paths::name(path);
  if (path.empty()) {
    name.erase(std::remove_if(name.begin(), name.end(), [](char c) { return static_cast<uint8_t>(c) < 0x20 || std::strchr("\\/:*?\"<>|", c); }), name.end());
    while (!name.empty() && (name.back() == ' ' || name.back() == '.')) name.pop_back();
    if (name.empty() || static_cast<uint8_t>(name.back()) >= 0x80) name = "Note";
    name += ".txt";
  }
  app().show<SaveAsPage>(folder, name, [this, whenSaved = std::move(whenSaved)](const std::string& target) {
    write(target, [this, target, whenSaved] {
      path = target;
      lease = system().files.lease(path);
      updateHeader();
      if (whenSaved) whenSaved();
    });
  });
}

void EditorPage::write(const std::string& target, std::function<void()> whenSaved) {
  const auto text = std::make_shared<LargeVector<char>>(document.content());
  const auto error = std::make_shared<FileError>(FileError::None);
  FileService& files = system().files;
  // Whatever is typed while the file is being written counts as unsaved again.
  document.markSaved();
  isRecovered = false;
  updateHeader();
  inBackground(system().fileJobs, [&files, target, text, error] { *error = files.replaceContent(target, text->data(), text->size()); },
               [this, target, error, whenSaved = std::move(whenSaved)] {
                 if (*error != FileError::None) {
                   isRecovered = true;  // Still unsaved.
                   updateHeader();
                   ui::dialogs::message("Not saved", describe(*error));
                   return;
                 }
                 remember(target);
                 system().shell.toast("Saved");
                 system().events.post({EventType::FilesChanged});
                 if (whenSaved) whenSaved();
               });
}

void EditorPage::remember(const std::string& used) {
  state.recent.erase(std::remove(state.recent.begin(), state.recent.end(), used), state.recent.end());
  state.recent.insert(state.recent.begin(), used);
  if (state.recent.size() > recentFiles) state.recent.resize(recentFiles);
}

bool EditorPage::onBack() {
  if (isSearching || isTyping) {
    isSearching = false;
    setTyping(false);
    editor->clearSelection();
    return true;
  }
  if (!hasUnsavedText()) return false;
  const auto leave = [this] {
    document.markSaved();
    isRecovered = false;
    back();
  };
  ui::dialogs::choose("Save changes?", {{icons::save, "Save", [this, leave] { save(leave); }}, {icons::trash, "Discard changes", leave, true}},
                      {title() + " has text that is not saved."});
  return true;
}

}  // namespace cyborg
