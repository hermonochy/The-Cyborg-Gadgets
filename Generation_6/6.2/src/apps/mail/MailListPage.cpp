#include <algorithm>

#include "../../services/MailService.h"
#include "MailPages.h"

namespace cyborg {

using mail::FolderRole;

namespace {

constexpr int64_t freshForSeconds = 60;

const char* iconFor(FolderRole role) {
  switch (role) {
    case FolderRole::Inbox:
      return icons::inbox;
    case FolderRole::Sent:
      return icons::send;
    case FolderRole::Drafts:
      return icons::edit;
    case FolderRole::Trash:
      return icons::trash;
    case FolderRole::Junk:
      return icons::ban;
    case FolderRole::Archive:
      return icons::archive;
    case FolderRole::None:
      break;
  }
  return icons::folder;
}

void fillMessageRow(System& system, const ui::ListRow& row, const mail::Summary& item, bool showsRecipient) {
  ui::setText(row.icon, item.isFlagged ? icons::star : item.isSeen ? icons::mailOpen : icons::mail);
  lv_obj_set_style_opa(row.icon, item.isSeen && !item.isFlagged ? LV_OPA_40 : LV_OPA_COVER, 0);
  const std::string person = showsRecipient ? (item.to.empty() ? "Nobody" : "To " + item.to.front().shown()) : item.from.shown();
  ui::setText(row.title, person.empty() ? "Unknown sender" : person);
  ui::setColor(row.title, item.isSeen ? colors::muted : colors::text);
  ui::setDetail(row, (item.isAnswered ? std::string(icons::undo) + " " : "") + (item.hasAttachments ? std::string(icons::attachment) + " " : "") + (item.subject.empty() ? "(no subject)" : item.subject));
  ui::setText(row.trailing, shortMoment(system, item.dateUtc));
  lv_obj_set_style_text_font(row.trailing, fonts::caption, 0);
}

}  // namespace

std::string shortMoment(System& system, int64_t utcSeconds) {
  if (utcSeconds == 0) return "";
  const CivilTime then = system.time.localAt(utcSeconds), now = system.time.now();
  if (then.year == now.year && then.month == now.month && then.day == now.day) return system.time.formatTime(then);
  const std::string date = std::to_string(then.day) + " " + std::string(TimeService::monthName(then.month)).substr(0, 3);
  return then.year == now.year ? date : date + " " + std::to_string(then.year);
}

MailService::Done showProblem(System& system, const std::string& success) {
  return [&system, success](const std::string& problem) {
    if (!problem.empty() || !success.empty()) system.shell.toast(problem.empty() ? success : problem);
  };
}

// ---- One folder ----

std::string MailListPage::title() const {
  const uint32_t unread = isInbox() ? system().mail.unread() : 0;
  return unread > 0 ? shown + " (" + std::to_string(unread) + ")" : shown;
}

void MailListPage::build() {
  addAction(icons::edit, [this] { app().show<MailWritePage>(mail::Outgoing{}); });
  addAction(icons::more, [this] { showMenu(); });
  list = std::make_unique<ui::VirtualList>(content(), [this](const ui::ListRow& row, size_t index) { fillRow(row, index); }, [this](size_t index) { tap(index); }, [this](size_t index) { hold(index); });
}

void MailListPage::onShow() {
  MailService& mail = system().mail;
  mail.setWatched(true);
  update();
  const MailList* known = mail.list(folder);
  if (!known || system().time.nowUtc() - known->loadedAtUtc > freshForSeconds) refresh();
}

void MailListPage::onHide() { system().mail.setWatched(false); }

void MailListPage::onEvent(const Event& event) {
  if (event.type != EventType::MailChanged) return;
  update();
  if (event.value == 1) system().shell.toast("Sent");
  if (event.value == 2) system().shell.toast("Not sent. See the outbox.");
}

void MailListPage::refresh() {
  if (isLoading) return;
  isLoading = true;
  update();
  const auto trouble = std::make_shared<std::string>();
  const auto done = whileAlive([this, trouble] {
    isLoading = false;
    problem = *trouble;
    if (!problem.empty() && system().mail.list(folder)) system().shell.toast(problem);
    update();
  });
  system().mail.refresh(folder, [trouble, done](const std::string& found) {
    *trouble = found;
    done();
  });
}

void MailListPage::loadOlder() {
  if (isLoadingOlder) return;
  isLoadingOlder = true;
  list->refresh();
  const auto trouble = std::make_shared<std::string>();
  const auto done = whileAlive([this, trouble] {
    isLoadingOlder = false;
    if (!trouble->empty()) system().shell.toast(*trouble);
    update();
  });
  system().mail.loadOlder(folder, [trouble, done](const std::string& found) {
    *trouble = found;
    done();
  });
}

void MailListPage::update() {
  setTitle(title());
  for (lv_obj_t** part : {&message, &busy}) {
    if (*part) lv_obj_delete(*part);
    *part = nullptr;
  }
  const MailList* known = system().mail.list(folder);
  list->setCount(known ? known->messages.size() + (known->messages.size() < known->total ? 1 : 0) : 0);
  if (isLoading) {
    busy = ui::busySpinner(content(), known ? 34 : 56);
    lv_obj_align(busy, known ? LV_ALIGN_BOTTOM_MID : LV_ALIGN_CENTER, 0, known ? -10 : -40);
  } else if (!known && !problem.empty()) {
    message = ui::column(content(), 14);
    lv_obj_set_style_pad_hor(message, 18, 0);
    ui::emptyState(message, icons::warning, "No mail to show", problem);
    lv_obj_set_width(ui::button(message, "Try again", ui::ButtonLook::Primary, [this] { system().loop.post(whileAlive([this] { refresh(); })); }), LV_PCT(100));
  } else if (known && known->messages.empty()) {
    message = ui::emptyState(content(), icons::inbox, "Nothing here", "");
  }
}

void MailListPage::fillRow(const ui::ListRow& row, size_t index) {
  const MailList* known = system().mail.list(folder);
  if (!known) return;
  if (index < known->messages.size()) {
    const mail::Folder* sent = system().mail.folderFor(FolderRole::Sent);
    return fillMessageRow(system(), row, known->messages[index], sent && sent->name == folder);
  }
  ui::setText(row.icon, icons::history);
  lv_obj_set_style_opa(row.icon, LV_OPA_COVER, 0);
  ui::setText(row.title, isLoadingOlder ? "Loading..." : "Older messages");
  ui::setColor(row.title, colors::text);
  ui::setDetail(row, std::to_string(known->total - known->messages.size()) + " more on the server");
  ui::setText(row.trailing, "");
}

void MailListPage::tap(size_t index) {
  const MailList* known = system().mail.list(folder);
  if (!known) return;
  if (index >= known->messages.size()) return loadOlder();
  app().show<MailReadPage>(folder, known->messages[index].uid);
}

void MailListPage::hold(size_t index) {
  const MailList* known = system().mail.list(folder);
  if (!known || index >= known->messages.size()) return;
  const mail::Summary item = known->messages[index];
  ui::dialogs::choose(item.subject.empty() ? "Message" : item.subject.substr(0, 60),
                      {{item.isSeen ? icons::mail : icons::mailOpen, item.isSeen ? "Mark as unread" : "Mark as read", [this, item] { system().mail.setSeen(folder, item.uid, !item.isSeen); }},
                       {icons::star, item.isFlagged ? "Remove the star" : "Star", [this, item] { system().mail.setFlagged(folder, item.uid, !item.isFlagged); }},
                       {icons::trash, system().mail.isForGood(folder) ? "Delete for good" : "Delete", [this, item] {
                          const auto remove = [this, item] { system().mail.remove(folder, item.uid, showProblem(system())); };
                          if (!system().mail.isForGood(folder)) return remove();
                          ui::dialogs::confirm("Delete for good?", "The message cannot be brought back.", "Delete", true, remove);
                        }, true}});
}

void MailListPage::showMenu() {
  ui::dialogs::choose("", {{icons::refresh, "Refresh", [this] { refresh(); }},
                           {icons::search, "Search", [this] {
                              ui::dialogs::TextOptions options;
                              options.placeholder = "Name or subject";
                              ui::dialogs::enterText("Search in " + shown, options, [this](const std::string& words) {
                                if (!words.empty()) app().show<MailSearchPage>(folder, words);
                              });
                            }},
                           {icons::folder, "Folders", [this] { app().show<MailFoldersPage>(); }},
                           {icons::settings, "Mail settings", [this] { app().show<MailSettingsPage>(); }}});
}

// ---- Folders ----

void MailFoldersPage::onShow() {
  rebuild();
  system().mail.refreshFolders([done = whileAlive([this] { rebuild(); })](const std::string&) { done(); });
}

void MailFoldersPage::onEvent(const Event& event) {
  if (event.type == EventType::MailChanged) rebuild();
}

void MailFoldersPage::rebuild() {
  const int position = lv_obj_get_scroll_y(list);
  lv_obj_clean(list);
  MailService& mail = system().mail;
  ui::sectionLabel(list, "On this watch");
  ui::listRow(list, icons::save, "Saved mail", "Readable without a connection", [this] { app().show<SavedMailPage>(); });
  ui::listRow(list, icons::edit, "Drafts", mail.drafts().empty() ? "" : std::to_string(mail.drafts().size()), [this] { app().show<UnsentMailPage>(true); });
  ui::listRow(list, icons::send, "Outbox", mail.outbox().empty() ? "" : std::to_string(mail.outbox().size()) + " waiting", [this] { app().show<UnsentMailPage>(false); });
  ui::sectionLabel(list, "On the server");
  for (const mail::Folder& folder : mail.folders()) {
    const ui::ListRow row = ui::listRow(list, iconFor(folder.role), std::string(folder.depth * 2u, ' ') + folder.shown, "", folder.canBeOpened ? ui::Action([this, name = folder.name, shown = folder.shown] {
                                                                                                                       app().show<MailListPage>(name, shown);
                                                                                                                     })
                                                                                                                                                 : nullptr);
    if (!folder.canBeOpened) ui::setColor(row.title, colors::muted);
  }
  if (mail.folders().empty()) ui::paragraph(list, "Not known yet.", fonts::caption);
  lv_obj_update_layout(list);
  lv_obj_scroll_to_y(list, position, LV_ANIM_OFF);
}

// ---- Search ----

void MailSearchPage::build() {
  list = std::make_unique<ui::VirtualList>(content(), [this](const ui::ListRow& row, size_t index) { fillMessageRow(system(), row, found[index], false); },
                                           [this](size_t index) { app().show<MailReadPage>(folder, found[index].uid); });
  lv_obj_t* busy = ui::busySpinner(content());
  lv_obj_align(busy, LV_ALIGN_CENTER, 0, -40);
  struct Outcome {
    std::string problem;
    std::vector<mail::Summary> found;
  };
  const auto outcome = std::make_shared<Outcome>();
  const auto done = whileAlive([this, busy, outcome] {
    lv_obj_delete(busy);
    found = std::move(outcome->found);
    list->setCount(found.size());
    if (!outcome->problem.empty()) {
      ui::emptyState(content(), icons::warning, "Search failed", outcome->problem);
    } else if (found.empty()) {
      ui::emptyState(content(), icons::search, "Nothing found", "The server looked at names, addresses and subjects.");
    }
  });
  system().mail.search(folder, wanted, [outcome, done](const std::string& problem, std::vector<mail::Summary> messages) {
    outcome->problem = problem;
    outcome->found = std::move(messages);
    done();
  });
}

// ---- What lies on the watch ----

void SavedMailPage::rebuild() {
  lv_obj_clean(list);
  const auto listing = std::make_shared<DirectoryListing>();
  const std::string folder = system().mail.mailFolder();
  inBackground(system().fileJobs, [&files = system().files, listing, folder] {
    if (files.exists(folder) && files.list(folder, *listing) == FileError::None) listing->sort(SortOrder::Name, true);  // Names start with the date.
  }, [this, listing, folder] {
    int count = 0;
    for (size_t index = 0; index < listing->size() && count < 200; ++index) {
      const std::string name = listing->nameOf(index);
      if (paths::extension(name) != "eml") continue;
      ++count;
      const std::string stem = paths::stem(name), subject = stem.size() > 11 ? stem.substr(11) : stem, date = stem.size() > 11 ? stem.substr(0, 10) : "";
      ui::listRow(list, icons::mailOpen, subject, date + "   " + formatBytes((*listing)[index].size), [this, path = paths::join(folder, name)] {
        ui::dialogs::choose(paths::name(path), {{icons::mailOpen, "Open", [this, path] { app().show<MailReadPage>(path); }},
                                                {icons::trash, "Delete", [this, path] {
                                                   ui::dialogs::confirm("Delete this file?", "The message on the server is not touched.", "Delete", true, [this, path] {
                                                     inBackground(system().fileJobs, [&files = system().files, path] { files.remove(path); }, [this] { rebuild(); });
                                                   });
                                                 }, true}});
      });
    }
    if (count == 0) ui::emptyState(list, icons::save, "Nothing saved", "Choose \"Save\" while reading a message. It then lies in the folder \"Mail\" and can be read without a connection.");
  });
}

void UnsentMailPage::rebuild() {
  lv_obj_clean(list);
  MailService& mail = system().mail;
  const auto describePeople = [](const mail::Outgoing& item) { return item.to.empty() ? std::string("No recipient") : "To " + item.to.front().shown() + (item.to.size() > 1 ? " and others" : ""); };
  if (drafts) {
    for (const mail::Outgoing& item : mail.drafts()) {
      ui::listRow(list, icons::edit, item.subject.empty() ? "(no subject)" : item.subject, describePeople(item), [this, item] {
        ui::dialogs::choose(item.subject.empty() ? "Draft" : item.subject.substr(0, 60), {{icons::edit, "Go on writing", [this, item] { app().show<MailWritePage>(item); }},
                                                                                        {icons::trash, "Delete", [this, id = item.id] { system().mail.removeDraft(id); }, true}});
      });
    }
    if (mail.drafts().empty()) ui::emptyState(list, icons::edit, "No drafts", "What you start and do not send can be kept here.");
    return;
  }
  for (const Unsent& item : mail.outbox()) {
    const std::string state = item.state == SendState::Sending ? "Being sent" : item.problem.empty() ? "Waits for a connection" : item.problem;
    ui::listRow(list, item.state == SendState::Refused ? icons::warning : icons::send, item.mail.subject.empty() ? "(no subject)" : item.mail.subject, state, [this, id = item.mail.id, state] {
      ui::dialogs::ChooseOptions options;
      options.text = state;
      ui::dialogs::choose("Not sent yet", {{icons::send, "Send now", [this, id] { system().mail.sendNow(id); }},
                                           {icons::edit, "Change", [this, id] {
                                              mail::Outgoing mail;
                                              if (system().mail.takeBack(id, mail)) app().show<MailWritePage>(std::move(mail));
                                            }},
                                           {icons::trash, "Delete", [this, id] {
                                              mail::Outgoing mail;
                                              system().mail.takeBack(id, mail);
                                            }, true}},
                          options);
    });
  }
  if (mail.outbox().empty()) ui::emptyState(list, icons::send, "Nothing waits", "Mail that cannot be sent at once stays here and goes out with the next connection.");
}

}  // namespace cyborg
