#include <algorithm>

#include "../../services/MailService.h"
#include "../../ui/Clipboard.h"
#include "../../web/Cookies.h"
#include "MailPages.h"

namespace cyborg {

namespace {

constexpr size_t textAtOnce = 6000;  // Bytes of a message that are laid out together.

std::string namesOf(const std::vector<mail::Address>& people) {
  std::string text;
  for (size_t index = 0; index < people.size(); ++index) {
    if (index == 6) return text + " and " + std::to_string(people.size() - index) + " more";
    text += (index > 0 ? ", " : "") + people[index].shown();
  }
  return text;
}

const char* iconOfPart(const mail::Part& part) {
  const FileKind kind = kindOfFile(part.fileName());
  return part.type == "message/rfc822" ? icons::mail : iconOf(kind);
}

// Whether a link claims to lead to another place than it does.
bool isMisleading(const mail::Link& link, const web::Url& target) {
  web::Url claimed;
  std::string text = link.text;
  if (text.find(' ') != std::string::npos || text.find('.') == std::string::npos) return false;
  if (text.find("://") == std::string::npos) text = "https://" + text;
  return web::parseUrl(text, claimed) && claimed.host.find('.') != std::string::npos && claimed.site() != target.site();
}

}  // namespace

void MailReadPage::build() {
  actions = {addAction(icons::undo, [this] { answer(mail::Answer::Sender); })};
  if (!isFile()) actions.push_back(addAction(icons::trash, [this] { remove(); }));
  actions.push_back(addAction(icons::more, [this] { showMenu(); }));
  list = ui::scrollColumn(content());
  every(300, [this] {
    if (!progress) return;
    const uint32_t total = std::max<uint32_t>(transfer->total, 1);
    progress->update(formatBytes(transfer->done) + " of " + formatBytes(total), static_cast<int>(std::min<uint64_t>(100, static_cast<uint64_t>(transfer->done) * 100 / total)));
  });
  load();
}

void MailReadPage::load() {
  for (lv_obj_t* action : actions) ui::setEnabled(action, false);
  lv_obj_t* busy = ui::busySpinner(content());
  lv_obj_align(busy, LV_ALIGN_CENTER, 0, -40);
  struct Outcome {
    std::string problem;
    std::shared_ptr<const mail::Message> message;
  };
  const auto outcome = std::make_shared<Outcome>();
  const auto done = whileAlive([this, busy, outcome] {
    lv_obj_delete(busy);
    if (!outcome->message) {
      ui::emptyState(list, icons::warning, "Cannot show this message", outcome->problem);
      return;
    }
    message = outcome->message;
    for (lv_obj_t* action : actions) ui::setEnabled(action, true);
    show();
  });
  const auto take = [outcome, done](const std::string& problem, std::shared_ptr<const mail::Message> loaded) {
    outcome->problem = problem;
    outcome->message = std::move(loaded);
    done();
  };
  isFile() ? system().mail.openFile(path, take) : system().mail.open(folder, uid, take);
}

std::string MailReadPage::whenText() const {
  if (message->summary.dateUtc == 0) return "an unknown day";
  const CivilTime then = system().time.localAt(message->summary.dateUtc);
  return TimeService::formatLongDate(then) + " " + std::to_string(then.year) + ", " + system().time.formatTime(then);
}

void MailReadPage::show() {
  const mail::Summary& summary = message->summary;
  ui::paragraph(list, summary.subject.empty() ? "(no subject)" : summary.subject, fonts::title, colors::text);
  // The address itself is always shown, because a name can be anything.
  ui::listRow(list, icons::users, summary.from.shown(), summary.from.name.empty() ? "" : summary.from.address, [this] { showDetails(); });
  ui::paragraph(list, whenText() + (summary.to.empty() ? "" : "\nTo " + namesOf(summary.to)), fonts::caption);

  const std::vector<const mail::Part*> files = message->attachments();
  for (size_t index = 0; index < files.size(); ++index) {
    ui::listRow(list, iconOfPart(*files[index]), files[index]->fileName(), formatBytes(files[index]->unpackedSize()), [this, index] { chooseAttachment(index); }, icons::download);
  }
  text = ui::column(list, 6);
  addText();
  if (message->body.text.empty()) ui::paragraph(text, "This message holds no text.", fonts::body);
}

// Long messages come in portions, each cut at the end of a line.
void MailReadPage::addText() {
  if (more) lv_obj_delete_async(more);
  more = nullptr;
  const std::string& whole = message->body.text;
  size_t end = std::min(whole.size(), shownBytes + textAtOnce);
  if (end < whole.size()) {
    const size_t line = whole.rfind('\n', end);
    if (line != std::string::npos && line > shownBytes) end = line;
    while (end > shownBytes && (static_cast<uint8_t>(whole[end]) & 0xC0) == 0x80) --end;
  }
  // What somebody else had written before is quieter.
  while (shownBytes < end) {
    const bool isQuote = whole[shownBytes] == '>';
    size_t stop = shownBytes;
    while (stop < end && (whole[stop] == '>') == isQuote) stop = std::min(end, std::min(whole.find('\n', stop), whole.size() - 1) + 1);
    std::string portion = whole.substr(shownBytes, stop - shownBytes);
    while (!portion.empty() && portion.back() == '\n') portion.pop_back();
    if (!portion.empty()) ui::paragraph(text, portion, isQuote ? fonts::caption : fonts::body, isQuote ? colors::faint : colors::text);
    shownBytes = stop;
  }
  if (shownBytes < whole.size()) {
    more = ui::button(list, "Show more", ui::ButtonLook::Secondary, [this] { addText(); });
    lv_obj_set_width(more, LV_PCT(100));
    return;
  }
  const mail::Body& body = message->body;
  if (body.isCut) ui::paragraph(list, "The rest is left out. The message is too long for the watch.", fonts::caption);
  if (body.hiddenPictures > 0) {
    ui::paragraph(list, std::to_string(body.hiddenPictures) + (body.hiddenPictures == 1 ? " picture was" : " pictures were") + " not fetched. Fetching them would tell the sender when and where you read this.", fonts::caption);
  }
  if (body.links.empty()) return;
  ui::sectionLabel(list, "Links");
  for (const mail::Link& link : body.links) {
    web::Url url;
    if (!web::parseUrl(link.address, url)) continue;
    ui::listRow(list, isMisleading(link, url) ? icons::warning : icons::link, link.text.empty() ? url.host + url.path : link.text, url.host, [this, link] { openLink(link); });
  }
}

void MailReadPage::openLink(const mail::Link& link) {
  web::Url url;
  if (!web::parseUrl(link.address, url)) return;
  const web::Url clean = web::withoutTracking(url);
  ui::dialogs::ChooseOptions options;
  if (isMisleading(link, url)) options.text = "Careful: the text names another site than the one this link leads to.\n\n";
  options.text += clean.text().substr(0, 300);
  if (clean.text() != url.text()) options.text += "\n\nMarks that tell the sender who you are were taken out.";
  ui::dialogs::choose(url.host, {{icons::browser, "Open in the browser", [this, clean] { system().apps.openOnTop("browser", {"", clean.text()}); }},
                                 {icons::copy, "Copy the address", [this, clean] {
                                    ui::clipboard() = clean.text();
                                    system().shell.toast("Copied");
                                  }}},
                      options);
}

void MailReadPage::showDetails() {
  const mail::Summary& summary = message->summary;
  ui::dialogs::ChooseOptions options;
  options.text = summary.from.address;
  if (!message->replyTo.empty() && !(message->replyTo.front() == summary.from)) options.text += "\nAnswers go to " + message->replyTo.front().address;
  if (!message->cc.empty()) options.text += "\nCopies to " + namesOf(message->cc);
  options.text += "\n" + formatBytes(summary.size);
  ui::dialogs::choose(summary.from.shown(), {{icons::edit, "Write to this address", [this] {
                                                mail::Outgoing mail;
                                                mail.to.push_back(message->summary.from);
                                                app().show<MailWritePage>(std::move(mail));
                                              }},
                                             {icons::copy, "Copy the address", [this] {
                                                ui::clipboard() = message->summary.from.address;
                                                system().shell.toast("Copied");
                                              }}},
                      options);
}

// ---- Attachments and saving ----

void MailReadPage::chooseAttachment(size_t index) {
  const std::vector<const mail::Part*> files = message->attachments();
  if (index >= files.size()) return;
  const mail::Part part = *files[index];
  std::vector<ui::dialogs::Choice> choices;
  if (FileAssociations::instance().appFor(part.fileName())) choices.push_back({icons::eye, "Save and open", [this, part] { saveAttachment(part, true); }});
  choices.push_back({icons::save, "Save", [this, part] { saveAttachment(part, false); }});
  ui::dialogs::ChooseOptions options;
  options.text = formatBytes(part.unpackedSize()) + ", " + part.type + "\nIt goes to the folder \"Downloads\".";
  ui::dialogs::choose(part.fileName(), std::move(choices), options);
}

void MailReadPage::saveAttachment(const mail::Part& part, bool opensIt) {
  const std::string target = paths::join(system().files.defaultFolder(), "Downloads");
  const std::string file = paths::join(target, system().files.unusedName(target, part.fileName()));
  transfer = std::make_shared<MailTransfer>();
  progress = std::make_unique<ui::dialogs::Progress>("Fetching " + part.fileName(), [shared = transfer] { shared->cancelled = true; });
  const auto trouble = std::make_shared<std::string>();
  const auto done = whileAlive([this, trouble, file, opensIt] {
    progress->close();
    progress.reset();
    if (!trouble->empty()) return system().shell.toast(*trouble);
    system().shell.toast("Saved " + paths::name(file));
    if (opensIt) system().apps.openFile(file);
  });
  system().mail.saveAttachment(folder, uid, path, part, file, transfer, [trouble, done](const std::string& problem) {
    *trouble = problem;
    done();
  });
}

void MailReadPage::save() {
  system().shell.toast("Saving...");
  system().mail.saveMessage(folder, message->summary, std::make_shared<MailTransfer>(), [&owner = system()](const std::string& problem, const std::string& file) {
    owner.shell.toast(problem.empty() ? "Saved as " + paths::name(file) : problem);
  });
}

// ---- What to do with it ----

void MailReadPage::answer(mail::Answer kind) {
  mail::Outgoing mail = mail::answerTo(*message, folder, kind, system().mail.details().owner, whenText(), system().mail.details().signature);
  if (isFile()) {
    mail.answeredUid = 0;
    for (mail::Outgoing::Attachment& item : mail.attachments) item.path = path;
  }
  app().show<MailWritePage>(std::move(mail));
}

void MailReadPage::remove() {
  const auto go = [this] {
    system().mail.remove(folder, uid, showProblem(system()));
    back();
  };
  if (!system().mail.isForGood(folder)) return go();
  ui::dialogs::confirm("Delete for good?", "The message cannot be brought back.", "Delete", true, go);
}

void MailReadPage::moveElsewhere() {
  std::vector<ui::dialogs::Choice> choices;
  for (const mail::Folder& target : system().mail.folders()) {
    if (!target.canBeOpened || target.name == folder) continue;
    choices.push_back({icons::folder, target.shown, [this, name = target.name, shown = target.shown] {
                         system().mail.move(folder, uid, name, showProblem(system(), "Moved to " + shown));
                         back();
                       }});
  }
  ui::dialogs::choose("Move to", std::move(choices));
}

void MailReadPage::showMenu() {
  std::vector<ui::dialogs::Choice> choices;
  const bool hasOthers = message->summary.to.size() + message->cc.size() > 1;
  if (hasOthers) choices.push_back({icons::replyAll, "Reply to all", [this] { answer(mail::Answer::Everyone); }});
  choices.push_back({icons::redo, "Forward", [this] { answer(mail::Answer::Forward); }});
  if (!isFile()) {
    choices.push_back({icons::save, "Save on the watch", [this] { save(); }});
    choices.push_back({icons::mail, "Mark as unread", [this] {
                         system().mail.setSeen(folder, uid, false);
                         back();
                       }});
    const bool isFlagged = message->summary.isFlagged;
    choices.push_back({icons::star, isFlagged ? "Remove the star" : "Star", [this, isFlagged] { system().mail.setFlagged(folder, uid, !isFlagged); }});
    choices.push_back({icons::move, "Move to a folder", [this] { system().loop.post(whileAlive([this] { moveElsewhere(); })); }});
  }
  choices.push_back({icons::copy, "Copy the text", [this] {
                       ui::clipboard() = message->body.text;
                       system().shell.toast("Copied");
                     }});
  ui::dialogs::choose("", std::move(choices));
}

}  // namespace cyborg
