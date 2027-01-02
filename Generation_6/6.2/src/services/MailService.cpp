#include "MailService.h"

#include <Preferences.h>

#include <algorithm>
#include <utility>

#include "../config/Icons.h"
#include "../core/Log.h"
#include "../hardware/SystemInfo.h"
#include "NotificationService.h"
#include "TimeService.h"

namespace cyborg {

using mail::FolderRole;
using mail::ImapClient;

namespace {

constexpr TaskConfig mailTask{"mail", 49152, 2, Core::System, true};  // Formatted messages nest deeply.
constexpr const char* storageNamespace = "mail";
constexpr const char *writingStore = "mail-writing", *peopleStore = "mail-people", *progressStore = "mail-progress";
constexpr uint32_t connectionWaitMs = 25000;
constexpr uint32_t restAfterMs = 3000, watchedRestAfterMs = 60000;
constexpr uint32_t messagesAtOnce = 25, mostRefreshed = 100;
constexpr uint32_t pieceBytes = 24 * 1024;
constexpr size_t mostOpened = 8, mostPeople = 60, mostDrafts = 20, mostAnnounced = 3;
constexpr size_t leastPlainText = 20;          // Some senders only write there that the message is formatted.
constexpr int64_t firstCheckAfterMs = 45000;
constexpr int64_t retryCheckAfterMs = 10 * 60000;
constexpr uint32_t spareSpace = 256 * 1024;

std::string keyOf(const std::string& folder, uint32_t uid) { return std::to_string(uid) + " " + folder; }

std::string randomName() {
  uint8_t bytes[16];
  systeminfo::fillRandom(bytes, sizeof(bytes));
  std::string name;
  for (const uint8_t byte : bytes) name += {"0123456789abcdef"[byte >> 4], "0123456789abcdef"[byte & 15]};
  return name;
}

// ---- Keeping mail that is being written ----

void store(JsonArray target, const std::vector<mail::Address>& people) {
  for (const mail::Address& person : people) {
    const JsonObject item = target.add<JsonObject>();
    item["n"] = person.name;
    item["a"] = person.address;
  }
}

std::vector<mail::Address> readPeople(JsonArrayConst source) {
  std::vector<mail::Address> people;
  for (const JsonObjectConst item : source) people.push_back({item["n"] | "", item["a"] | ""});
  return people;
}

void store(JsonObject target, const mail::Outgoing& mail) {
  target["id"] = mail.id;
  store(target["to"].to<JsonArray>(), mail.to);
  store(target["cc"].to<JsonArray>(), mail.cc);
  store(target["bcc"].to<JsonArray>(), mail.bcc);
  target["subject"] = mail.subject;
  target["text"] = mail.text;
  target["reply"] = mail.inReplyTo;
  target["refs"] = mail.references;
  target["folder"] = mail.answeredFolder;
  target["uid"] = mail.answeredUid;
  for (const mail::Outgoing::Attachment& attachment : mail.attachments) {
    const JsonObject item = target["files"].add<JsonObject>();
    item["path"] = attachment.path;
    item["folder"] = attachment.folder;
    item["uid"] = attachment.uid;
    item["bytes"] = attachment.bytes;
    item["name"] = attachment.name;
    if (attachment.isWholeFile()) continue;
    item["section"] = attachment.part.section;
    item["type"] = attachment.part.type;
    item["charset"] = attachment.part.charset;
    item["partName"] = attachment.part.name;
    item["encoding"] = static_cast<int>(attachment.part.encoding);
    item["size"] = attachment.part.size;
    item["offset"] = attachment.part.offset;
  }
}

mail::Outgoing readMail(JsonObjectConst source) {
  mail::Outgoing mail;
  mail.id = source["id"] | 0u;
  mail.to = readPeople(source["to"]);
  mail.cc = readPeople(source["cc"]);
  mail.bcc = readPeople(source["bcc"]);
  mail.subject = source["subject"] | "";
  mail.text = source["text"] | "";
  mail.inReplyTo = source["reply"] | "";
  mail.references = source["refs"] | "";
  mail.answeredFolder = source["folder"] | "";
  mail.answeredUid = source["uid"] | 0u;
  for (const JsonObjectConst item : source["files"].as<JsonArrayConst>()) {
    mail::Outgoing::Attachment attachment;
    attachment.path = item["path"] | "";
    attachment.folder = item["folder"] | "";
    attachment.uid = item["uid"] | 0u;
    attachment.bytes = item["bytes"] | 0u;
    attachment.name = item["name"] | "";
    attachment.part.section = item["section"] | "";
    attachment.part.type = item["type"] | "";
    attachment.part.charset = item["charset"] | "";
    attachment.part.name = item["partName"] | "";
    attachment.part.encoding = static_cast<mail::Encoding>(std::clamp(item["encoding"] | 0, 0, 2));
    attachment.part.size = item["size"] | 0u;
    attachment.part.offset = item["offset"] | 0u;
    mail.attachments.push_back(std::move(attachment));
  }
  return mail;
}

}  // namespace

MailService::MailService(MainLoop& mainLoop, EventBus& eventBus, Scheduler& deadlineScheduler, SettingsService& settingsService, TimeService& timeService, JsonStore& jsonStore, FileService& fileService,
                         WifiService& wifiService, PowerService& powerService, NotificationService& notificationService)
    : loop(mainLoop), events(eventBus), scheduler(deadlineScheduler), settings(settingsService), time(timeService), store(jsonStore), files(fileService), wifi(wifiService), power(powerService),
      notifications(notificationService), jobs(mainLoop, mailTask) {}

void MailService::begin() {
  loadAccount();
  loadWriting();
  subscription = events.subscribe([this](const Event& event) {
    if (event.type == EventType::WifiChanged || event.type == EventType::TimeChanged) advance();
    if (event.type == EventType::WifiChanged && wifi.isConnected() && !waiting.empty()) sendNext();
    if (event.type == EventType::SettingsChanged) scheduler.invalidate();
  });
  nextCheckMs = time.nowUtcMs() + firstCheckAfterMs;
  scheduler.add(
      [this](int64_t nowMs) {
        const int64_t minutes = settings.get().mailCheckMinutes;
        if (!hasAccount() || !refused.empty() || minutes == 0 || !settings.get().wifiEnabled || isChecking) return noDeadline;
        return std::min(nextCheckMs, nowMs + minutes * 60000);  // A clock that was set back must not put it off for long.
      },
      [this](int64_t nowMs) {
        nextCheckMs = nowMs + settings.get().mailCheckMinutes * 60000;
        check([this](const std::string& problem) {
          if (!problem.empty()) nextCheckMs = std::min(nextCheckMs, time.nowUtcMs() + retryCheckAfterMs);
        });
      },
      Scheduler::Wakes::LightSleep);
  scheduler.add(
      [this](int64_t nowMs) {
        if (!queue.empty()) return nowMs + 1000;
        return active == 0 && radio ? nowMs + std::max<int32_t>(0, static_cast<int32_t>(lastActiveMs + (watchers > 0 ? watchedRestAfterMs : restAfterMs) - uptimeMs())) : noDeadline;
      },
      [this](int64_t) { queue.empty() ? rest() : advance(); }, false);
}

// ---- Work ----

void MailService::submit(Work work, Done whenDone) {
  if (!awake) awake = power.keepAwake(AwakeLock::System);
  if (!radio) radio = wifi.use();
  queue.push_back({std::move(work), std::move(whenDone), uptimeMs()});
  scheduler.invalidate();
  loop.post([this] { advance(); });  // Never answers before the caller has gone on.
}

void MailService::finishTask(const Task& task, const std::string& problem) {
  lastActiveMs = uptimeMs();
  scheduler.invalidate();
  if (loginWasRefused.exchange(false)) refused = problem;
  if (task.whenDone) task.whenDone(problem);
  if (active == 0 && queue.empty()) awake.release();
}

void MailService::advance() {
  while (!queue.empty()) {
    const uint32_t waitedMs = uptimeMs() - queue.front().sinceMs;
    if (!wifi.isConnected()) {
      if (wifi.isEnabled() && wifi.problem().empty() && waitedMs < connectionWaitMs) return;  // WifiChanged brings us back.
      const Task task = std::move(queue.front());
      queue.pop_front();
      finishTask(task, wifi.isEnabled() ? describe(WebError::Offline) : "Wi-Fi is switched off.");
      continue;
    }
    // Certificates carry dates, so a clock that was never set would reject every server. It is being set right now.
    if (!time.isTrusted() && time.syncState() == TimeSyncState::Running && waitedMs < connectionWaitMs) return;
    const auto task = std::make_shared<Task>(std::move(queue.front()));
    const auto problem = std::make_shared<std::string>("There is not enough memory.");
    queue.pop_front();
    ++active;
    jobs.submit([task, problem] { *problem = task->work(); }, [this, task, problem] {
      --active;
      finishTask(*task, *problem);
    });
  }
}

void MailService::rest() {
  if (active > 0 || !queue.empty()) return;
  jobs.submit([this] { imap.close(); });
  radio.reset();
  awake.release();
}

void MailService::setWatched(bool isWatched) {
  watchers = std::max(0, watchers + (isWatched ? 1 : -1));
  scheduler.invalidate();
}

std::string MailService::inFolder(const std::string& folder, const std::function<bool(ImapClient&)>& action) {
  mail::Login login;
  {
    LockGuard guard(loginLock);
    login = imapLogin;
  }
  if (login.host.empty()) return "There is no mail account.";
  for (bool isFresh = !imap.isOpen();; isFresh = true) {
    if (!imap.isOpen() && !imap.open(login)) {
      loginWasRefused = imap.wasRefused();
      return imap.problem();
    }
    mail::FolderState state;
    if ((folder.empty() || imap.selected() == folder || imap.select(folder, state)) && action(imap)) return "";
    if (isFresh || imap.isOpen() || hasEnded) return imap.problem().empty() ? "The server did not answer as expected." : imap.problem();
  }
}

// ---- Account ----

void MailService::loadAccount() {
  Preferences preferences;
  if (!preferences.begin(storageNamespace, true)) return;
  if (preferences.isKey("imapHost")) account.imapHost = preferences.getString("imapHost").c_str();
  if (hasAccount()) {
    account.owner = {preferences.getString("name").c_str(), preferences.getString("address").c_str()};
    account.userName = preferences.getString("user").c_str();
    account.smtpHost = preferences.getString("smtpHost").c_str();
    account.imapPort = preferences.getUShort("imapPort");
    account.smtpPort = preferences.getUShort("smtpPort");
    account.signature = preferences.getString("signature").c_str();
    account.keepsSent = preferences.getUShort("keepsSent") != 0;
    const std::string password = preferences.getString("password").c_str();
    LockGuard guard(loginLock);
    imapLogin = {account.imapHost, account.imapPort, account.userName, password};
    smtpLogin = {account.smtpHost, account.smtpPort, account.userName, password};
  }
  preferences.end();
}

void MailService::saveAccount(const std::string& password) {
  Preferences preferences;
  if (!preferences.begin(storageNamespace, false)) return;
  preferences.putString("name", account.owner.name.c_str());
  preferences.putString("address", account.owner.address.c_str());
  preferences.putString("user", account.userName.c_str());
  preferences.putString("imapHost", account.imapHost.c_str());
  preferences.putString("smtpHost", account.smtpHost.c_str());
  preferences.putUShort("imapPort", static_cast<uint16_t>(account.imapPort));
  preferences.putUShort("smtpPort", static_cast<uint16_t>(account.smtpPort));
  preferences.putString("signature", account.signature.c_str());
  preferences.putUShort("keepsSent", account.keepsSent ? 1 : 0);
  if (!password.empty()) preferences.putString("password", password.c_str());
  preferences.end();
}

void MailService::setUp(const MailAccount& wanted, const std::string& password, Done whenDone) {
  const mail::Login reading{wanted.imapHost, wanted.imapPort, wanted.userName, password}, sending{wanted.smtpHost, wanted.smtpPort, wanted.userName, password};
  submit(
      [this, reading, sending]() -> std::string {
        ImapClient incoming(hasEnded);
        if (!incoming.open(reading)) return "Reading mail: " + incoming.problem();
        incoming.close();
        mail::SmtpClient outgoing(hasEnded);
        return outgoing.open(sending) ? "" : "Sending mail: " + outgoing.problem();
      },
      [this, wanted, password, reading, sending, whenDone = std::move(whenDone)](const std::string& problem) {
        if (problem.empty()) {
          const bool isSame = account.owner == wanted.owner && account.imapHost == wanted.imapHost;
          if (!isSame) {
            lists.clear();
            opened.clear();
            known.clear();
            seenValidity = seenNextUid = unreadMessages = 0;
            saveProgress();
          }
          account = wanted;
          refused.clear();
          {
            LockGuard guard(loginLock);
            imapLogin = reading;
            smtpLogin = sending;
          }
          jobs.submit([this] { imap.close(); });
          saveAccount(password);
          nextCheckMs = time.nowUtcMs() + firstCheckAfterMs;
          scheduler.invalidate();
          changed();
        }
        whenDone(problem);
      });
}

void MailService::changeDetails(const std::string& ownerName, const std::string& signature, bool keepsSent) {
  account.owner.name = ownerName;
  account.signature = signature;
  account.keepsSent = keepsSent;
  saveAccount("");
  changed();
}

void MailService::removeAccount() {
  Preferences preferences;
  if (preferences.begin(storageNamespace, false)) preferences.clear();
  preferences.end();
  account = {};
  {
    LockGuard guard(loginLock);
    imapLogin = smtpLogin = {};
  }
  jobs.submit([this] { imap.close(); });
  refused.clear();
  known.clear();
  waiting.clear();
  unfinished.clear();
  unreadMessages = seenValidity = seenNextUid = 0;
  lastCheckUtc = 0;
  forgetTraces();
  for (const char* name : {writingStore, progressStore}) store.erase(name);
  scheduler.invalidate();
  changed();
}

// ---- Lists ----

const mail::Folder* MailService::folderFor(FolderRole role) const {
  const auto found = std::find_if(known.begin(), known.end(), [role](const mail::Folder& folder) { return folder.role == role; });
  return found == known.end() ? nullptr : &*found;
}

const MailList* MailService::list(const std::string& folder) const {
  const auto found = lists.find(folder);
  return found == lists.end() ? nullptr : &found->second;
}

mail::Summary* MailService::find(const std::string& folder, uint32_t uid) {
  const auto place = lists.find(folder);
  if (place == lists.end()) return nullptr;
  const auto found = std::find_if(place->second.messages.begin(), place->second.messages.end(), [uid](const mail::Summary& item) { return item.uid == uid; });
  return found == place->second.messages.end() ? nullptr : &*found;
}

void MailService::refreshFolders(Done whenDone) {
  const auto found = std::make_shared<std::vector<mail::Folder>>();
  submit([this, found] { return inFolder("", [found](ImapClient& client) { return client.folders(*found); }); },
         [this, found, whenDone = std::move(whenDone)](const std::string& problem) {
           if (problem.empty()) {
             known = std::move(*found);
             changed();
           }
           whenDone(problem);
         });
}

void MailService::refresh(const std::string& folder, Done whenDone) {
  const MailList* before = list(folder);
  const uint32_t wanted = std::clamp<uint32_t>(before ? static_cast<uint32_t>(before->messages.size()) : 0, messagesAtOnce, mostRefreshed);
  const auto news = std::make_shared<News>();
  const auto places = std::make_shared<std::vector<mail::Folder>>();
  const bool isInbox = mail::isSameText(folder, "INBOX"), needsFolders = known.empty();
  submit(
      [this, folder, wanted, news, places, isInbox, needsFolders] {
        return inFolder("", [&](ImapClient& client) {
          if (needsFolders && !client.folders(*places)) return false;
          if (!client.select(folder, news->state)) return false;
          const uint32_t last = news->state.messages;
          return client.summaries(last > wanted ? last - wanted + 1 : 1, last, news->fresh) && (!isInbox || client.unreadCount(news->unread));
        });
      },
      [this, folder, news, places, isInbox, whenDone = std::move(whenDone)](const std::string& problem) {
        if (!places->empty()) known = std::move(*places);
        if (problem.empty()) {
          if (isInbox) {
            lastCheckUtc = time.nowUtc();
            noteFresh(*news);  // Seen by the user now, so there is nothing to announce.
          }
          MailList& target = lists[folder];
          target.messages = std::move(news->fresh);
          target.total = news->state.messages;
          target.validity = news->state.validity;
          target.loadedAtUtc = time.nowUtc();
          changed();
        }
        whenDone(problem);
      });
}

void MailService::loadOlder(const std::string& folder, Done whenDone) {
  const MailList* before = list(folder);
  if (!before) return refresh(folder, std::move(whenDone));
  const uint32_t loaded = static_cast<uint32_t>(before->messages.size());
  const auto state = std::make_shared<mail::FolderState>();
  const auto older = std::make_shared<std::vector<mail::Summary>>();
  submit(
      [this, folder, loaded, state, older] {
        return inFolder("", [&](ImapClient& client) {
          if (!client.select(folder, *state)) return false;
          if (state->messages <= loaded) return true;
          const uint32_t last = state->messages - loaded;
          return client.summaries(last > messagesAtOnce ? last - messagesAtOnce + 1 : 1, last, *older);
        });
      },
      [this, folder, state, older, whenDone = std::move(whenDone)](const std::string& problem) {
        const auto place = lists.find(folder);
        if (problem.empty() && place != lists.end() && place->second.validity == state->validity) {
          // Mail that came in the meantime has moved the places, so some of these may be known already.
          for (mail::Summary& item : *older) {
            if (!find(folder, item.uid)) place->second.messages.push_back(std::move(item));
          }
          std::sort(place->second.messages.begin(), place->second.messages.end(), [](const mail::Summary& a, const mail::Summary& b) { return a.uid > b.uid; });
          place->second.total = state->messages;
          changed();
        }
        whenDone(problem);
      });
}

void MailService::search(const std::string& folder, const std::string& words, std::function<void(const std::string&, std::vector<mail::Summary>)> whenDone) {
  const auto found = std::make_shared<std::vector<mail::Summary>>();
  submit(
      [this, folder, words, found] {
        return inFolder(folder, [&](ImapClient& client) {
          std::vector<uint32_t> uids;
          if (!client.search(words, uids)) return false;
          if (uids.size() > messagesAtOnce * 2) uids.resize(messagesAtOnce * 2);
          return client.summariesOf(uids, *found);
        });
      },
      [found, whenDone = std::move(whenDone)](const std::string& problem) { whenDone(problem, std::move(*found)); });
}

// ---- One message ----

std::string MailService::copyPart(const std::string& folder, uint32_t uid, const std::string& section, const std::shared_ptr<MailTransfer>& transfer, const mail::Sink& sink) {
  uint32_t offset = 0;
  std::string problem;
  for (;;) {
    if (transfer && transfer->cancelled) return describe(WebError::Cancelled);
    std::string piece;
    problem = inFolder(folder, [&](ImapClient& client) { return client.fetch(uid, section, offset, pieceBytes, piece); });
    if (!problem.empty()) return problem;
    offset += static_cast<uint32_t>(piece.size());
    if (transfer) transfer->done = offset;
    if (!piece.empty() && !sink(piece)) return "There is no room for it.";
    if (piece.size() < pieceBytes) return "";
  }
}

std::string MailService::copyFromFile(const std::string& path, uint32_t offset, uint32_t length, const std::shared_ptr<MailTransfer>& transfer, const mail::Sink& sink) {
  OpenFile file = files.open(path);
  if (!file) return paths::name(path) + " cannot be read.";
  if (length == 0) length = file.size() - std::min(offset, file.size());
  if (offset > 0 && !file.seek(offset)) return paths::name(path) + " cannot be read.";
  const HeapArray<char> buffer = allocateLarge<char>(pieceBytes);
  if (!buffer) return describe(WebError::NoMemory);
  for (uint32_t left = length; left > 0;) {
    if (transfer && transfer->cancelled) return describe(WebError::Cancelled);
    const size_t count = file.read(buffer.get(), std::min(left, pieceBytes));
    if (count == 0) return paths::name(path) + " cannot be read.";
    left -= static_cast<uint32_t>(count);
    if (transfer) transfer->done = length - left;
    if (!sink({buffer.get(), count})) return "There is no room for it.";
  }
  return "";
}

namespace {

// Picks the text to show. fetch brings a part as it travels, up to a limit.
std::string readBody(mail::Message& message, const std::function<std::string(const mail::Part& part, std::string& travelled, bool& isCut)>& fetch) {
  const mail::Part* chosen = message.textPart();
  if (!chosen) return "";
  std::string travelled;
  bool isCut = false;
  std::string problem = fetch(*chosen, travelled, isCut);
  if (!problem.empty()) return problem;
  message.body = mail::bodyFrom(*chosen, travelled, isCut);
  if (chosen->type != "text/plain" || message.body.text.size() >= leastPlainText) return "";
  for (const mail::Part& part : message.parts) {
    if (part.isAttachment || part.type != "text/html") continue;
    travelled.clear();
    problem = fetch(part, travelled, isCut);
    if (problem.empty()) message.body = mail::bodyFrom(part, travelled, isCut);
    return problem;
  }
  return "";
}

}  // namespace

std::string MailService::readMessage(const std::string& folder, uint32_t uid, mail::Message& message) {
  std::string problem = inFolder(folder, [&](ImapClient& client) { return client.describe(uid, message); });
  if (!problem.empty()) return problem;
  problem = readBody(message, [&](const mail::Part& part, std::string& travelled, bool& isCut) {
    isCut = part.size > mail::largestText;
    while (travelled.size() < std::min<size_t>(part.size, mail::largestText)) {
      std::string piece;
      const auto offset = static_cast<uint32_t>(travelled.size());
      const std::string trouble = inFolder(folder, [&](ImapClient& client) { return client.fetch(uid, part.section, offset, pieceBytes, piece); });
      if (!trouble.empty()) return trouble;
      travelled += piece;
      if (piece.size() < pieceBytes) break;
    }
    return std::string();
  });
  if (problem.empty() && !message.summary.isSeen) {
    // Failing to say so is no reason to withhold the message.
    message.summary.isSeen = inFolder(folder, [&](ImapClient& client) { return client.setFlag(uid, "\\Seen", true); }).empty();
  }
  return problem;
}

void MailService::open(const std::string& folder, uint32_t uid, MessageDone whenDone) {
  const std::string key = keyOf(folder, uid);
  const auto found = std::find_if(opened.begin(), opened.end(), [&key](const auto& item) { return item.first == key; });
  if (found != opened.end()) {
    loop.post([message = found->second, whenDone = std::move(whenDone)] { whenDone("", message); });
    return;
  }
  const auto message = std::make_shared<mail::Message>();
  submit([this, folder, uid, message] { return readMessage(folder, uid, *message); }, [this, folder, uid, key, message, whenDone = std::move(whenDone)](const std::string& problem) {
    if (problem.empty()) {
      opened.emplace_front(key, message);
      if (opened.size() > mostOpened) opened.pop_back();
      mail::Summary* item = find(folder, uid);
      if (item && !item->isSeen && message->summary.isSeen) {
        item->isSeen = true;
        if (mail::isSameText(folder, "INBOX") && unreadMessages > 0) --unreadMessages;
        changed();
      }
    }
    whenDone(problem, problem.empty() ? message : nullptr);
  });
}

void MailService::openFile(const std::string& path, MessageDone whenDone) {
  const auto message = std::make_shared<mail::Message>();
  const auto problem = std::make_shared<std::string>("There is not enough memory.");
  jobs.submit(
      [this, path, message, problem] {
        mail::PartFinder finder;
        *problem = copyFromFile(path, 0, 0, nullptr, [&finder](std::string_view piece) { return finder.feed(piece), true; });
        if (!problem->empty()) return;
        finder.finish();
        FileInfo info;
        if (files.info(path, info) == FileError::None) message->summary.size = static_cast<uint32_t>(info.size);
        message->summary.isSeen = true;
        mail::fillFromHeaders(*message, mail::Headers(finder.headerBlock()));
        message->parts = finder.parts();
        if (message->summary.from.shown().empty() && message->summary.subject.empty() && message->summary.dateUtc == 0) {
          *problem = "This file does not hold a mail message.";
          return;
        }
        *problem = readBody(*message, [&](const mail::Part& part, std::string& travelled, bool& isCut) {
          isCut = part.size > mail::largestText;
          const uint32_t length = std::min<uint32_t>(part.size, mail::largestText);
          return length == 0 ? std::string() : copyFromFile(path, part.offset, length, nullptr, [&travelled](std::string_view piece) { return travelled += piece, true; });
        });
      },
      [message, problem, whenDone = std::move(whenDone)] { whenDone(*problem, problem->empty() ? message : nullptr); });
}

// ---- Changing ----

void MailService::forgetMessage(const std::string& folder, uint32_t uid) {
  const auto place = lists.find(folder);
  if (place != lists.end()) {
    MailList& items = place->second;
    if (const mail::Summary* item = find(folder, uid); item && !item->isSeen && mail::isSameText(folder, "INBOX") && unreadMessages > 0) --unreadMessages;
    const size_t before = items.messages.size();
    std::erase_if(items.messages, [uid](const mail::Summary& item) { return item.uid == uid; });
    if (items.messages.size() < before && items.total > 0) --items.total;
  }
  const std::string key = keyOf(folder, uid);
  std::erase_if(opened, [&key](const auto& item) { return item.first == key; });
}

void MailService::setFlag(const std::string& folder, uint32_t uid, const char* flag, bool isSet) {
  submit([this, folder, uid, flag, isSet] { return inFolder(folder, [&](ImapClient& client) { return client.setFlag(uid, flag, isSet); }); }, nullptr);
  changed();
}

void MailService::setSeen(const std::string& folder, uint32_t uid, bool isSeen) {
  mail::Summary* item = find(folder, uid);
  if (item && item->isSeen != isSeen) {
    item->isSeen = isSeen;
    if (mail::isSameText(folder, "INBOX")) unreadMessages += isSeen ? (unreadMessages > 0 ? -1 : 0) : 1;
  }
  const std::string key = keyOf(folder, uid);
  if (!isSeen) std::erase_if(opened, [&key](const auto& entry) { return entry.first == key; });  // Opening it again has to mark it again.
  setFlag(folder, uid, "\\Seen", isSeen);
}

void MailService::setFlagged(const std::string& folder, uint32_t uid, bool isFlagged) {
  if (mail::Summary* item = find(folder, uid)) item->isFlagged = isFlagged;
  setFlag(folder, uid, "\\Flagged", isFlagged);
}

void MailService::move(const std::string& folder, uint32_t uid, const std::string& target, Done whenDone) {
  submit([this, folder, uid, target] { return inFolder(folder, [&](ImapClient& client) { return client.moveTo(uid, target); }); },
         [this, folder, uid, target, whenDone = std::move(whenDone)](const std::string& problem) {
           if (problem.empty()) {
             forgetMessage(folder, uid);
             lists.erase(target);  // Has to be asked for again.
             changed();
           }
           whenDone(problem);
         });
}

bool MailService::isForGood(const std::string& folder) const {
  const mail::Folder* trash = folderFor(FolderRole::Trash);
  return !trash || trash->name == folder;
}

void MailService::remove(const std::string& folder, uint32_t uid, Done whenDone) {
  if (!isForGood(folder)) return move(folder, uid, folderFor(FolderRole::Trash)->name, std::move(whenDone));
  submit([this, folder, uid] { return inFolder(folder, [&](ImapClient& client) { return client.erase(uid); }); },
         [this, folder, uid, whenDone = std::move(whenDone)](const std::string& problem) {
           if (problem.empty()) {
             forgetMessage(folder, uid);
             changed();
           }
           whenDone(problem);
         });
}

// ---- Saving ----

std::string MailService::mailFolder() const { return paths::join(files.defaultFolder(), "Mail"); }

void MailService::saveMessage(const std::string& folder, const mail::Summary& message, std::shared_ptr<MailTransfer> transfer, std::function<void(const std::string&, const std::string&)> whenDone) {
  const CivilTime date = time.localAt(message.dateUtc);
  char day[16];
  std::snprintf(day, sizeof(day), "%04d-%02d-%02d ", date.year, date.month, date.day);
  const std::string target = mailFolder(), wanted = day + mail::safeFileName(message.subject.substr(0, 60), "Message") + ".eml";
  const auto path = std::make_shared<std::string>();
  transfer->total = message.size;
  submit(
      [this, folder, uid = message.uid, target, wanted, path, transfer]() -> std::string {
        if (!files.createFolders(target)) return "The folder " + target + " cannot be made.";
        *path = paths::join(target, files.unusedName(target, wanted));
        std::string problem;
        const FileError error = files.replaceContent(*path, [&](OpenFile& file) {
          problem = copyPart(folder, uid, "", transfer, [&file](std::string_view piece) { return file.write(piece.data(), piece.size()); });
          return problem.empty();
        });
        return !problem.empty() ? problem : error != FileError::None ? describe(error) : "";
      },
      [path, whenDone = std::move(whenDone)](const std::string& problem) { whenDone(problem, *path); });
}

void MailService::saveAttachment(const std::string& folder, uint32_t uid, const std::string& sourceFile, const mail::Part& part, const std::string& path, std::shared_ptr<MailTransfer> transfer,
                                 Done whenDone) {
  transfer->total = part.size;
  const Work work = [this, folder, uid, sourceFile, part, path, transfer]() -> std::string {
    if (!files.createFolders(paths::parent(path))) return "The folder cannot be made.";
    std::string problem;
    const FileError error = files.replaceContent(path, [&](OpenFile& file) {
      mail::BodyDecoder decoder(part.encoding);
      const mail::Sink sink = [&](std::string_view piece) {
        const std::string data = decoder.decode(piece);
        return data.empty() || file.write(data.data(), data.size());
      };
      problem = sourceFile.empty() ? copyPart(folder, uid, part.section, transfer, sink) : part.size == 0 ? "" : copyFromFile(sourceFile, part.offset, part.size, transfer, sink);
      const std::string rest = decoder.decode("", true);
      return problem.empty() && (rest.empty() || file.write(rest.data(), rest.size()));
    });
    return !problem.empty() ? problem : error != FileError::None ? describe(error) : "";
  };
  if (sourceFile.empty()) return submit(work, std::move(whenDone));
  const auto problem = std::make_shared<std::string>("There is not enough memory.");
  jobs.submit([work, problem] { *problem = work(); }, [problem, whenDone = std::move(whenDone)] { whenDone(*problem); });
}

// ---- Sending ----

void MailService::send(mail::Outgoing mail) {
  removeDraft(mail.id);
  mail.id = ++lastId;
  std::vector<mail::Address> people = mail.to;
  people.insert(people.end(), mail.cc.begin(), mail.cc.end());
  people.insert(people.end(), mail.bcc.begin(), mail.bcc.end());
  remember(people);
  waiting.push_back({std::move(mail), SendState::Waiting, ""});
  saveWriting();
  changed();
  sendNext();
}

void MailService::sendNow(uint32_t id) {
  for (Unsent& item : waiting) {
    if (item.mail.id == id && item.state == SendState::Refused) item.state = SendState::Waiting;
  }
  changed();
  sendNext();
}

bool MailService::takeBack(uint32_t id, mail::Outgoing& mail) {
  const auto found = std::find_if(waiting.begin(), waiting.end(), [id](const Unsent& item) { return item.mail.id == id; });
  if (found == waiting.end() || found->state == SendState::Sending) return false;
  mail = std::move(found->mail);
  waiting.erase(found);
  saveWriting();
  changed();
  return true;
}

void MailService::sendNext() {
  if (isSendingNow || !hasAccount()) return;
  const auto next = std::find_if(waiting.begin(), waiting.end(), [](const Unsent& item) { return item.state == SendState::Waiting; });
  if (next == waiting.end()) return;
  isSendingNow = true;
  next->state = SendState::Sending;
  next->problem.clear();
  const uint32_t id = next->mail.id;
  const mail::Folder* sent = folderFor(FolderRole::Sent);
  const auto isFinal = std::make_shared<bool>(false);
  submit(
      [this, mail = next->mail, from = account, sentFolder = account.keepsSent && sent ? sent->name : "", isFinal] { return deliver(mail, from, sentFolder, *isFinal); },
      [this, id, isFinal](const std::string& problem) {
        isSendingNow = false;
        const auto item = std::find_if(waiting.begin(), waiting.end(), [id](const Unsent& entry) { return entry.mail.id == id; });
        if (item == waiting.end()) return;
        if (problem.empty()) {
          if (mail::Summary* answered = find(item->mail.answeredFolder, item->mail.answeredUid)) answered->isAnswered = true;
          if (const mail::Folder* folder = folderFor(FolderRole::Sent)) lists.erase(folder->name);
          waiting.erase(item);
        } else {
          item->state = *isFinal ? SendState::Refused : SendState::Waiting;
          item->problem = problem;
          if (*isFinal && watchers == 0) notifications.post(icons::mail, "Mail is still in the outbox", settings.get().mailShowsSender ? item->mail.subject : "", "mail");
        }
        saveWriting();
        events.post({EventType::MailChanged, problem.empty() ? 1 : *isFinal ? 2 : 0, id});
        if (problem.empty()) sendNext();
      });
  changed();
}

// Puts the message together in a file first: its size has to be known, and the same bytes go to two servers.
std::string MailService::deliver(const mail::Outgoing& mail, const MailAccount& from, const std::string& sentFolder, bool& isFinal) {
  const uint64_t size = mail.travellingBytes();
  const bool usesCard = size > largestOnFlash;
  if (usesCard && !files.isCardAvailable()) {
    isFinal = true;
    return "A message of " + formatBytes(size) + " needs a memory card while it is being sent.";
  }
  const std::string folder = usesCard ? mailFolder() : FileService::systemFolder(), path = paths::join(folder, "mail-sending.tmp");
  if (usesCard && !files.createFolders(folder)) return "The folder " + folder + " cannot be made.";
  const VolumeSpace space = files.spaceOf(folder);
  if (space.totalBytes - std::min(space.usedBytes, space.totalBytes) < size + spareSpace) {
    isFinal = true;
    return "There is not enough room to put the message together.";
  }

  std::string problem;
  uint32_t written = 0;
  {
    OpenFile file = files.open(path, true);
    if (!file) return "The message cannot be put together.";
    const mail::Sink sink = [&](std::string_view piece) {
      written += static_cast<uint32_t>(piece.size());
      return file.write(piece.data(), piece.size());
    };
    const mail::PartReader read = [&](const mail::Outgoing::Attachment& item, const mail::Sink& target) {
      problem = !item.path.empty() ? (item.isWholeFile() || item.part.size > 0 ? copyFromFile(item.path, item.part.offset, item.part.size, nullptr, target) : "")
                                   : copyPart(item.folder, item.uid, item.part.section, nullptr, target);
      // A file that is gone will not come back by itself.
      if (!problem.empty() && !item.path.empty()) isFinal = true;
      return problem.empty();
    };
    const bool isWritten = mail::write(mail, from.owner, time.nowUtc(), randomName(), read, sink) && file.flush();
    if (!isWritten && problem.empty()) problem = "There is not enough room to put the message together.";
  }
  const auto deliverFile = [&](const mail::Sink& target) { return copyFromFile(path, 0, 0, nullptr, target).empty(); };
  if (problem.empty()) {
    mail::Login login;
    {
      LockGuard guard(loginLock);
      login = smtpLogin;
    }
    std::vector<mail::Address> recipients = mail.to;
    recipients.insert(recipients.end(), mail.cc.begin(), mail.cc.end());
    recipients.insert(recipients.end(), mail.bcc.begin(), mail.bcc.end());
    mail::SmtpClient client(hasEnded);
    if (!client.open(login) || !client.send(from.owner.address, recipients, written, deliverFile)) {
      problem = client.problem();
      isFinal = client.isFinal();
    }
  }
  if (problem.empty()) {
    // It is on its way. What follows only tidies up, so its failure is not worth more than a line in the log.
    std::string trouble;
    if (!sentFolder.empty()) trouble = inFolder("", [&](ImapClient& client) { return client.append(sentFolder, written, deliverFile); });
    if (trouble.empty() && mail.answeredUid != 0) trouble = inFolder(mail.answeredFolder, [&](ImapClient& client) { return client.setFlag(mail.answeredUid, "\\Answered", true); });
    if (!trouble.empty()) logWarning("mail", "after sending: %s", trouble.c_str());
  }
  files.remove(path);
  return problem;
}

// ---- What is being written ----

uint32_t MailService::saveDraft(mail::Outgoing mail) {
  removeDraft(mail.id);
  mail.id = ++lastId;
  unfinished.push_front(std::move(mail));
  if (unfinished.size() > mostDrafts) unfinished.pop_back();
  saveWriting();
  changed();
  return lastId;
}

void MailService::removeDraft(uint32_t id) {
  if (id == 0 || std::erase_if(unfinished, [id](const mail::Outgoing& item) { return item.id == id; }) == 0) return;
  saveWriting();
  changed();
}

void MailService::loadWriting() {
  JsonDocument document(LargeJsonAllocator::instance());
  if (store.load(writingStore, document)) {
    lastId = document["last"] | 0u;
    for (const JsonObjectConst item : document["drafts"].as<JsonArrayConst>()) unfinished.push_back(readMail(item));
    for (const JsonObjectConst item : document["outbox"].as<JsonArrayConst>()) {
      waiting.push_back({readMail(item), (item["refused"] | false) ? SendState::Refused : SendState::Waiting, item["problem"] | ""});
    }
  }
  document.clear();
  if (store.load(peopleStore, document)) addressed = readPeople(document.as<JsonArrayConst>());
  document.clear();
  if (store.load(progressStore, document)) {
    seenValidity = document["validity"] | 0u;
    seenNextUid = document["next"] | 0u;
  }
}

void MailService::saveWriting() {
  if (unfinished.empty() && waiting.empty()) {
    if (store.contains(writingStore)) store.erase(writingStore);
    return;
  }
  JsonDocument document(LargeJsonAllocator::instance());
  document["last"] = lastId;
  for (const mail::Outgoing& item : unfinished) cyborg::store(document["drafts"].add<JsonObject>(), item);
  for (const Unsent& item : waiting) {
    const JsonObject target = document["outbox"].add<JsonObject>();
    cyborg::store(target, item.mail);
    target["refused"] = item.state == SendState::Refused;
    target["problem"] = item.problem;
  }
  store.save(writingStore, document);
}

void MailService::saveProgress() {
  JsonDocument document(LargeJsonAllocator::instance());
  document["validity"] = seenValidity;
  document["next"] = seenNextUid;
  store.save(progressStore, document);
}

void MailService::remember(const std::vector<mail::Address>& people) {
  for (const mail::Address& person : people) {
    mail::Address entry = person;
    const auto before = std::find(addressed.begin(), addressed.end(), person);
    if (before != addressed.end()) {
      if (entry.name.empty()) entry.name = before->name;
      addressed.erase(before);
    }
    addressed.insert(addressed.begin(), entry);
  }
  if (addressed.size() > mostPeople) addressed.resize(mostPeople);
  JsonDocument document(LargeJsonAllocator::instance());
  cyborg::store(document.to<JsonArray>(), addressed);
  store.save(peopleStore, document);
}

void MailService::forgetTraces() {
  addressed.clear();
  lists.clear();
  opened.clear();
  if (store.contains(peopleStore)) store.erase(peopleStore);
  changed();
}

// ---- New mail ----

void MailService::check(Done whenDone) {
  if (isChecking || !hasAccount()) return whenDone("");
  isChecking = true;
  scheduler.invalidate();
  const auto news = std::make_shared<News>();
  submit(
      [this, news, validity = seenValidity, next = seenNextUid] {
        return inFolder("", [&](ImapClient& client) {
          if (!client.select("INBOX", news->state) || !client.unreadCount(news->unread)) return false;
          if (validity == 0 || news->state.validity != validity || news->state.nextUid <= next) return true;
          std::vector<uint32_t> uids;
          if (!client.newUids(next, uids)) return false;
          if (uids.size() > messagesAtOnce) uids.erase(uids.begin(), uids.end() - messagesAtOnce);
          return client.summariesOf(uids, news->fresh);
        });
      },
      [this, news, whenDone = std::move(whenDone)](const std::string& problem) {
        isChecking = false;
        scheduler.invalidate();
        if (problem.empty()) {
          lastCheckUtc = time.nowUtc();
          if (!news->fresh.empty()) announce(*news);
          noteFresh(*news);
          sendNext();
          changed();
        } else if (!refused.empty()) {
          notifications.post(icons::mail, "Mail", "The server no longer accepts the password", "mail");
        }
        whenDone(problem);
      });
}

void MailService::noteFresh(const News& news) {
  unreadMessages = news.unread;
  uint32_t next = news.state.nextUid;
  if (next == 0 && !news.fresh.empty()) next = news.fresh.front().uid + 1;
  if (news.state.validity == seenValidity && next <= seenNextUid) return;
  seenValidity = news.state.validity;
  seenNextUid = next;
  saveProgress();
}

void MailService::announce(const News& news) {
  const auto place = lists.find("INBOX");
  if (place != lists.end() && place->second.validity == news.state.validity) {
    std::vector<mail::Summary>& messages = place->second.messages;
    for (const mail::Summary& item : news.fresh) {
      if (!find("INBOX", item.uid)) messages.insert(messages.begin(), item);
    }
    std::sort(messages.begin(), messages.end(), [](const mail::Summary& a, const mail::Summary& b) { return a.uid > b.uid; });
    place->second.total = news.state.messages;
  }
  if (!settings.get().mailNotifies || watchers > 0) return;
  const size_t count = news.fresh.size();
  if (!settings.get().mailShowsSender || count > mostAnnounced) {
    std::string senders;
    if (settings.get().mailShowsSender) {
      for (size_t index = 0; index < count && index < 4; ++index) senders += (index > 0 ? ", " : "") + news.fresh[index].from.shown();
    }
    notifications.post(icons::mail, counted(count, "new message", "new messages"), senders, "mail");
    return;
  }
  for (size_t index = count; index-- > 0;) {
    const mail::Summary& item = news.fresh[index];
    notifications.post(icons::mail, item.from.shown().empty() ? "New mail" : item.from.shown(), item.subject, "mail");
  }
}

}  // namespace cyborg
