#include <algorithm>

#include "../../services/MailService.h"
#include "../../ui/Clipboard.h"
#include "../files/PickFilePage.h"
#include "MailPages.h"

namespace cyborg {

namespace {

constexpr size_t mostRecipients = 50, longestPreview = 700;
constexpr uint64_t largestMail = 24 * 1024 * 1024;  // Most services refuse more.

std::string namesOf(const std::vector<mail::Address>& people) {
  std::string text;
  for (const mail::Address& person : people) text += (text.empty() ? "" : ", ") + person.shown();
  return text;
}

}  // namespace

// ---- The message ----

void MailWritePage::build() {
  addAction(icons::send, [this] { send(); });
  list = ui::scrollColumn(content());
  showsCopies = !mail.cc.empty() || !mail.bcc.empty();
  const std::string& signature = system().mail.details().signature;
  if (mail.id == 0 && mail.text.empty() && !signature.empty()) mail.text = "\n\n-- \n" + signature;
}

void MailWritePage::rebuild() {
  const int position = lv_obj_get_scroll_y(list);
  lv_obj_clean(list);
  const auto people = [this](const char* caption, std::vector<mail::Address> mail::Outgoing::*field) {
    ui::listRow(list, icons::users, caption, (mail.*field).empty() ? "Nobody yet" : namesOf(mail.*field), [this, caption, field] { choosePeople(caption, field); });
  };
  people("To", &mail::Outgoing::to);
  if (showsCopies) {
    people("Copy (Cc)", &mail::Outgoing::cc);
    people("Hidden copy (Bcc)", &mail::Outgoing::bcc);
  }
  ui::listRow(list, icons::edit, mail.subject.empty() ? "Subject" : mail.subject, mail.subject.empty() ? "None yet" : "Subject", [this] {
    ui::dialogs::TextOptions options;
    options.initial = mail.subject;
    options.longest = 200;
    ui::dialogs::enterText("Subject", options, [this](const std::string& text) {
      if (text == mail.subject) return;
      mail.subject = text;
      changed();
      rebuild();
    });
  });
  lv_obj_t* card = ui::card(list);
  const bool isEmpty = mail::trimmed(mail.text).empty();
  std::string preview = mail.text.substr(0, longestPreview);
  while (preview.size() == longestPreview && !preview.empty() && (static_cast<uint8_t>(preview.back()) & 0xC0) == 0x80) preview.pop_back();
  preview.erase(0, std::min(preview.find_first_not_of('\n'), preview.size()));
  ui::paragraph(card, isEmpty ? "Tap to write" : preview + (mail.text.size() > longestPreview ? " ..." : ""), fonts::body, isEmpty ? colors::faint : colors::text);
  lv_obj_set_style_min_height(card, 130, 0);
  ui::onClick(card, [this] {
    app().show<MailTextPage>(mail.text, [this](const std::string& text) {
      if (text == mail.text) return;
      mail.text = text;
      changed();
      rebuild();
    });
  });
  for (size_t index = 0; index < mail.attachments.size(); ++index) {
    const mail::Outgoing::Attachment& item = mail.attachments[index];
    ui::listRow(list, icons::attachment, item.name, formatBytes(item.bytes), [this, index] {
      if (index >= mail.attachments.size()) return;
      ui::dialogs::confirm(mail.attachments[index].name, "Leave this file out?", "Leave out", false, [this, index] {
        mail.attachments.erase(mail.attachments.begin() + static_cast<std::ptrdiff_t>(index));
        changed();
        rebuild();
      });
    }, icons::close);
  }
  ui::listRow(list, icons::attachment, "Attach a file", "", [this] { attach(); });
  if (!showsCopies) {
    ui::listRow(list, icons::userPlus, "Copies", "Cc and Bcc", [this] {
      showsCopies = true;
      system().loop.post(whileAlive([this] { rebuild(); }));
    });
  }
  lv_obj_set_width(ui::button(list, "Send", ui::ButtonLook::Primary, [this] { send(); }, icons::send), LV_PCT(100));
  lv_obj_update_layout(list);
  lv_obj_scroll_to_y(list, position, LV_ANIM_OFF);
}

void MailWritePage::choosePeople(const char* caption, std::vector<mail::Address> mail::Outgoing::*field) {
  app().show<MailPeoplePage>(caption, mail.*field, [this] { changed(); });
}

void MailWritePage::attach() {
  const auto chosen = std::make_shared<std::string>();
  const auto take = whileAlive([this, chosen] {
    const std::string& path = *chosen;
    FileInfo info;
    if (system().files.info(path, info) != FileError::None) return system().shell.toast("This file cannot be read");
    mail::Outgoing::Attachment item;
    item.path = path;
    item.bytes = static_cast<uint32_t>(info.size);
    item.name = paths::name(path);
    mail.attachments.push_back(std::move(item));
    if (mail.travellingBytes() > largestMail) {
      mail.attachments.pop_back();
      return system().shell.toast("Together that is more than mail services accept");
    }
    changed();
    rebuild();
  });
  app().show<PickFilePage>(system().files.defaultFolder(), [chosen, take](const std::string& path) {
    *chosen = path;
    take();
  });
}

void MailWritePage::send() {
  if (!system().mail.hasAccount()) return system().shell.toast("Set up a mail account first");
  if (!mail.hasRecipients()) return system().shell.toast("Nobody would receive it. Choose a recipient.");
  const auto go = [this] {
    isChanged = false;
    system().mail.send(std::move(mail));
    mail = {};
    system().shell.toast(system().wifi.isEnabled() ? "Sending..." : "It goes out when Wi-Fi is on");
    back();
  };
  if (!mail.subject.empty()) return go();
  ui::dialogs::confirm("No subject", "Send it without one?", "Send", false, go);
}

void MailWritePage::keepDraft() {
  if (!isChanged || mail.isEmpty()) return;
  mail.id = system().mail.saveDraft(mail);
  isChanged = false;
}

bool MailWritePage::onBack() {
  if (!isChanged || mail.isEmpty()) return false;
  ui::dialogs::choose("This message was not sent", {{icons::save, "Keep it as a draft", [this] {
                                                       keepDraft();
                                                       system().shell.toast("Kept in Drafts");
                                                       back();
                                                     }},
                                                    {icons::trash, "Throw it away", [this] {
                                                       isChanged = false;
                                                       back();
                                                     }, true},
                                                    {icons::edit, "Go on writing", [] {}}});
  return true;
}

// ---- Recipients ----

void MailPeoplePage::rebuild() {
  lv_obj_clean(list);
  for (size_t index = 0; index < chosen.size(); ++index) {
    ui::listRow(list, icons::users, chosen[index].shown(), chosen[index].name.empty() ? "" : chosen[index].address, [this, index] {
      if (index >= chosen.size()) return;
      chosen.erase(chosen.begin() + static_cast<std::ptrdiff_t>(index));
      handler();
      system().loop.post(whileAlive([this] { rebuild(); }));
    }, icons::close);
  }
  ui::listRow(list, icons::plus, "Enter an address", "", [this] { enter(); });
  std::vector<mail::Address> known;
  for (const mail::Address& person : system().mail.people()) {
    if (std::find(chosen.begin(), chosen.end(), person) == chosen.end()) known.push_back(person);
  }
  if (!known.empty()) ui::sectionLabel(list, "Written to before");
  for (const mail::Address& person : known) {
    ui::listRow(list, icons::userPlus, person.shown(), person.name.empty() ? "" : person.address, [this, person] { add(person); }, icons::plus);
  }
  if (chosen.empty() && known.empty() && !hasAsked) {
    hasAsked = true;
    enter();
  }
}

void MailPeoplePage::enter() {
  ui::dialogs::TextOptions options;
  options.placeholder = "name@example.org";
  options.longest = 254;
  ui::dialogs::enterText("Address", options, [this](const std::string& text) {
    if (text.empty()) return;
    const std::vector<mail::Address> people = mail::parseAddresses(text);
    if (people.empty()) return ui::dialogs::message("Not an address", "\"" + text + "\" does not look like name@example.org.");
    for (const mail::Address& person : people) add(person);
  });
}

void MailPeoplePage::add(const mail::Address& person) {
  if (chosen.size() >= mostRecipients) return system().shell.toast("No more than " + std::to_string(mostRecipients));
  if (std::find(chosen.begin(), chosen.end(), person) == chosen.end()) chosen.push_back(person);
  handler();
  system().loop.post(whileAlive([this] { rebuild(); }));
}

// ---- Text ----

void MailTextPage::build() {
  addAction(icons::undo, [this] { editor->undo(); });
  addAction(icons::paste, [this] {
    if (ui::clipboard().empty()) return system().shell.toast("Nothing was copied");
    editor->insert(ui::clipboard());
  });
  addAction(icons::check, [this] { back(); });
  box = ui::box(content());
  lv_obj_set_width(box, LV_PCT(100));
  document.assign(initial.data(), initial.size());
  editor = std::make_unique<TextEditor>(box, document, TextEditor::Handlers{[] {}, [] {}});
  keys = ui::keyboard(content(), [this](const ui::Key& key) {
    switch (key.type) {
      case ui::Key::Type::Text:
        return editor->insert(key.text);
      case ui::Key::Type::Backspace:
        return editor->backspace();
      case ui::Key::Type::Enter:
        return editor->insert("\n");
      case ui::Key::Type::Left:
        return editor->moveCursor(-1);
      case ui::Key::Type::Right:
        return editor->moveCursor(1);
    }
  });
  ui::fit(box, [this] { lv_obj_set_height(box, layout::height - layout::contentTop - ui::keyboardHeight()); });
  editor->setStyle(fonts::mono, true);
  editor->documentReplaced();
  editor->setCursorVisible(true);
  editor->setCursor(0);
  editor->resized();
}

void MailTextPage::handOver() {
  const LargeVector<char> content = document.content();
  handler(std::string(content.begin(), content.end()));
}

bool MailTextPage::onBack() {
  handOver();
  return false;
}

}  // namespace cyborg
