#pragma once

#include <memory>
#include <string>
#include <vector>

#include "../../core/App.h"
#include "../../services/FileService.h"
#include "../../ui/Widgets.h"
#include "TextEditor.h"

namespace cyborg {

class EditorPage;

struct NotepadState {
  int textSize = 1;  // 0 to 2
  bool wraps = true;
  std::vector<std::string> recent;  // Paths, latest first.
  const EditorPage* editor = nullptr;  // The open one, if any.
};

// Files up to this size can be edited. Larger ones are shown in parts of this size, read-only.
inline constexpr size_t editableBytes = 512 * 1024;

// Text that was not saved when the notepad had to close.
struct NotepadDraft {
  std::string path;  // Empty for a note that never had a file.
  LargeVector<char> text;
};

class EditorPage : public Page {
 public:
  EditorPage(NotepadState& shared, std::string filePath) : state(shared), path(std::move(filePath)) {}
  EditorPage(NotepadState& shared, NotepadDraft recovered) : state(shared), path(std::move(recovered.path)), draft(std::move(recovered.text)) {}

  ~EditorPage() override { state.editor = nullptr; }
  std::string title() const override;
  void build() override;
  bool onBack() override;

  bool hasUnsavedText() const { return document.isModified() || isRecovered; }
  const std::string& filePath() const { return path; }
  LargeVector<char> text() const { return document.content(); }

 private:
  void load(uint32_t offset);
  void showLoaded(FileError error, const LargeVector<char>& content);
  void applyStyle();
  void updateHeader();
  void setTyping(bool typing);
  void showMenu();
  void showEditMenu();
  void find(bool backwards);
  void askForSearch();
  void save(std::function<void()> whenSaved = nullptr);
  void saveAs(std::function<void()> whenSaved = nullptr);
  void write(const std::string& target, std::function<void()> whenSaved);
  void remember(const std::string& used);

  NotepadState& state;
  std::string path;
  LargeVector<char> draft;
  FileService::Lease lease;
  TextDocument document;
  std::unique_ptr<TextEditor> editor;
  lv_obj_t* editorBox = nullptr;
  lv_obj_t* keys = nullptr;
  lv_obj_t* busy = nullptr;
  std::vector<lv_obj_t*> readingActions, typingActions, selectionActions, searchActions;
  std::string searchText;
  std::string lineBreak = "\n";
  uint32_t partOffset = 0;
  uint32_t fileSize = 0;
  bool isPartial = false;
  bool isReadOnly = false;
  bool isRecovered = false;
  bool isTyping = false;
  bool isSearching = false;
};

// Asks for a name and a folder.
class SaveAsPage : public Page {
 public:
  SaveAsPage(std::string startFolder, std::string fileName, std::function<void(const std::string&)> chosen)
      : folder(std::move(startFolder)), name(std::move(fileName)), whenChosen(std::move(chosen)) {}
  std::string title() const override { return "Save as"; }
  void build() override;

 private:
  void submit();
  void showFolders();
  void loadFolders();

  std::string folder;
  std::string name;
  std::function<void(const std::string&)> whenChosen;
  ui::ListRow nameRow;
  ui::ListRow folderRow;
  lv_obj_t* folders = nullptr;
};

}  // namespace cyborg
