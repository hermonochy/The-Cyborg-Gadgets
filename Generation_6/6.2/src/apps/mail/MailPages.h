#pragma once

#include <memory>
#include <string>
#include <vector>

#include "../../AppKit.h"
#include "../notepad/TextEditor.h"

namespace cyborg {

// The messages of one folder.
class MailListPage : public Page {
 public:
  explicit MailListPage(std::string folderName, std::string shownName) : folder(std::move(folderName)), shown(std::move(shownName)) {}
  std::string title() const override;
  void build() override;
  void onShow() override;
  void onHide() override;
  void onEvent(const Event& event) override;

 private:
  void refresh();
  void loadOlder();
  void update();
  void fillRow(const ui::ListRow& row, size_t index);
  void tap(size_t index);
  void hold(size_t index);
  void showMenu();
  bool isInbox() const { return mail::isSameText(folder, "INBOX"); }

  std::string folder, shown;
  std::unique_ptr<ui::VirtualList> list;
  lv_obj_t *message = nullptr, *busy = nullptr;
  std::string problem;
  bool isLoading = false, isLoadingOlder = false;
};

class MailFoldersPage : public Page {
 public:
  std::string title() const override { return "Mail"; }
  void build() override { list = ui::scrollColumn(content()); }
  void onShow() override;
  void onEvent(const Event& event) override;

 private:
  void rebuild();
  lv_obj_t* list = nullptr;
};

class MailSearchPage : public Page {
 public:
  MailSearchPage(std::string folderName, std::string words) : folder(std::move(folderName)), wanted(std::move(words)) {}
  std::string title() const override { return wanted; }
  void build() override;

 private:
  std::string folder, wanted;
  std::vector<mail::Summary> found;
  std::unique_ptr<ui::VirtualList> list;
};

// Saved messages, drafts and mail that is waiting to be sent: what lies on the watch.
class SavedMailPage : public Page {
 public:
  std::string title() const override { return "Saved mail"; }
  void build() override { list = ui::scrollColumn(content()); }
  void onShow() override { rebuild(); }

 private:
  void rebuild();
  lv_obj_t* list = nullptr;
};

class UnsentMailPage : public Page {
 public:
  explicit UnsentMailPage(bool showsDrafts) : drafts(showsDrafts) {}
  std::string title() const override { return drafts ? "Drafts" : "Outbox"; }
  void build() override { list = ui::scrollColumn(content()); }
  void onShow() override { rebuild(); }
  void onEvent(const Event& event) override {
    if (event.type == EventType::MailChanged) rebuild();
  }

 private:
  void rebuild();
  bool drafts;
  lv_obj_t* list = nullptr;
};

class MailReadPage : public Page {
 public:
  MailReadPage(std::string folderName, uint32_t number) : folder(std::move(folderName)), uid(number) {}
  explicit MailReadPage(std::string file) : path(std::move(file)) {}
  std::string title() const override { return "Message"; }
  void build() override;
  void onShow() override { system().mail.setWatched(true); }
  void onHide() override { system().mail.setWatched(false); }

 private:
  void load();
  void show();
  void addText();
  void answer(mail::Answer kind);
  void showMenu();
  void showDetails();
  void openLink(const mail::Link& link);
  void chooseAttachment(size_t index);
  void saveAttachment(const mail::Part& part, bool opensIt);
  void save();
  void remove();
  void moveElsewhere();
  bool isFile() const { return !path.empty(); }
  std::string whenText() const;

  std::string folder;
  uint32_t uid = 0;
  std::string path;
  std::shared_ptr<const mail::Message> message;
  lv_obj_t *list = nullptr, *text = nullptr, *more = nullptr;
  std::vector<lv_obj_t*> actions;
  std::shared_ptr<MailTransfer> transfer;  // Of an attachment.
  std::unique_ptr<ui::dialogs::Progress> progress;
  size_t shownBytes = 0;
};

class MailWritePage : public Page {
 public:
  explicit MailWritePage(mail::Outgoing start) : mail(std::move(start)) { current = this; }
  ~MailWritePage() override { current = nullptr; }
  std::string title() const override { return "New message"; }
  void build() override;
  void onShow() override { rebuild(); }
  bool onBack() override;
  void keepDraft();
  static inline MailWritePage* current = nullptr;  // For when the application is closed in another way.

 private:
  void rebuild();
  void choosePeople(const char* caption, std::vector<mail::Address> mail::Outgoing::*list);
  void attach();
  void send();
  void changed() { isChanged = true; }

  mail::Outgoing mail;
  bool isChanged = false;
  bool showsCopies = false;
  lv_obj_t* list = nullptr;
};

class MailPeoplePage : public Page {
 public:
  MailPeoplePage(std::string caption, std::vector<mail::Address>& people, std::function<void()> whenChanged) : name(std::move(caption)), chosen(people), handler(std::move(whenChanged)) {}
  std::string title() const override { return name; }
  void build() override { list = ui::scrollColumn(content()); }
  void onShow() override { rebuild(); }

 private:
  void rebuild();
  void enter();
  void add(const mail::Address& person);

  std::string name;
  std::vector<mail::Address>& chosen;
  std::function<void()> handler;
  lv_obj_t* list = nullptr;
  bool hasAsked = false;
};

// A full page of text with the keyboard.
class MailTextPage : public Page {
 public:
  MailTextPage(std::string start, std::function<void(const std::string&)> whenDone) : initial(std::move(start)), handler(std::move(whenDone)) { current = this; }
  ~MailTextPage() override { current = nullptr; }
  std::string title() const override { return "Text"; }
  void build() override;
  bool onBack() override;
  void onTurn() override { editor->rewrap(); }
  void handOver();
  static inline MailTextPage* current = nullptr;

 private:
  std::string initial;
  std::function<void(const std::string&)> handler;
  TextDocument document;
  std::unique_ptr<TextEditor> editor;
  lv_obj_t *box = nullptr, *keys = nullptr;
};

class MailSetupPage : public Page {
 public:
  std::string title() const override { return "Mail account"; }
  void build() override;

 private:
  void rebuild();
  void chooseService();
  void enterAddress();
  void check();

  MailAccount account;
  std::string password, service;
  bool isOther = false, isChecking = false;
  lv_obj_t* list = nullptr;
};

class MailSettingsPage : public Page {
 public:
  std::string title() const override { return "Mail settings"; }
  void build() override { list = ui::scrollColumn(content()); }
  void onShow() override { rebuild(); }

 private:
  void rebuild();
  lv_obj_t* list = nullptr;
};

// "14:05" for today, "28 Dec" for this year, otherwise the year as well.
std::string shortMoment(System& system, int64_t utcSeconds);
// Shows how something ended, even when the page that began it has gone.
MailService::Done showProblem(System& system, const std::string& success = "");

}  // namespace cyborg
