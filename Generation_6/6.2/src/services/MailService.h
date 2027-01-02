#pragma once

#include <atomic>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "../core/EventBus.h"
#include "../core/JobRunner.h"
#include "../core/Scheduler.h"
#include "../mail/ImapClient.h"
#include "../mail/MailMessage.h"
#include "../mail/SmtpClient.h"
#include "FileService.h"
#include "JsonStore.h"
#include "PowerService.h"
#include "WifiService.h"

namespace cyborg {

class NotificationService;
class TimeService;

struct MailAccount {
  mail::Address owner;
  std::string userName;
  std::string imapHost, smtpHost;
  int imapPort = 993, smtpPort = 465;
  std::string signature;
  bool keepsSent = true;       // Puts a copy of what was sent into the server's folder for it.
};

// What a page shows of a folder. Lives in memory only.
struct MailList {
  std::vector<mail::Summary> messages;  // Newest first.
  uint32_t total = 0;                   // In the folder.
  uint32_t validity = 0;
  int64_t loadedAtUtc = 0;
};

enum class SendState : uint8_t { Waiting, Sending, Refused };
struct Unsent {
  mail::Outgoing mail;
  SendState state = SendState::Waiting;
  std::string problem;
};

struct MailTransfer {                   // Shared between a page and the mail task.
  std::atomic<uint32_t> done{0}, total{0};
  std::atomic<bool> cancelled{false};
};

// Fetches, sends and announces mail for one account. Mail stays on the server: what is read is kept in memory for a
// while and never written to the watch unless the user saves it. Work runs in order on one task, which keeps its
// connection for a moment in case more is wanted. All functions belong on the interface task and answer there.
class MailService {
 public:
  using Done = std::function<void(const std::string& problem)>;  // Empty when it worked.
  using MessageDone = std::function<void(const std::string& problem, std::shared_ptr<const mail::Message> message)>;

  MailService(MainLoop& mainLoop, EventBus& eventBus, Scheduler& deadlineScheduler, SettingsService& settingsService, TimeService& timeService, JsonStore& jsonStore, FileService& fileService,
              WifiService& wifiService, PowerService& powerService, NotificationService& notificationService);

  void begin();

  // ---- Account ----
  bool hasAccount() const { return !account.imapHost.empty(); }
  const MailAccount& details() const { return account; }
  void setUp(const MailAccount& wanted, const std::string& password, Done whenDone);  // Kept only when both servers accept it.
  void changeDetails(const std::string& ownerName, const std::string& signature, bool keepsSent);
  void removeAccount();                  // With everything that belongs to it on the watch.
  const std::string& refusal() const { return refused; }  // Why the server lets the watch no longer in, or empty.

  // ---- Reading ----
  const std::vector<mail::Folder>& folders() const { return known; }
  const mail::Folder* folderFor(mail::FolderRole role) const;
  const MailList* list(const std::string& folder) const;
  void refreshFolders(Done whenDone);
  void refresh(const std::string& folder, Done whenDone);
  void loadOlder(const std::string& folder, Done whenDone);
  void search(const std::string& folder, const std::string& words, std::function<void(const std::string& problem, std::vector<mail::Summary> found)> whenDone);
  void open(const std::string& folder, uint32_t uid, MessageDone whenDone);
  void openFile(const std::string& path, MessageDone whenDone);    // A saved message. Needs no network.
  uint32_t unread() const { return unreadMessages; }               // In the inbox, as of the last look.

  // ---- Changing ----
  void setSeen(const std::string& folder, uint32_t uid, bool isSeen);
  void setFlagged(const std::string& folder, uint32_t uid, bool isFlagged);
  void move(const std::string& folder, uint32_t uid, const std::string& target, Done whenDone);
  void remove(const std::string& folder, uint32_t uid, Done whenDone);   // Into the trash, or for good from there.
  bool isForGood(const std::string& folder) const;

  // ---- Saving ----
  std::string mailFolder() const;        // Where saved messages go: "Mail" on the card, or on internal storage without one.
  void saveMessage(const std::string& folder, const mail::Summary& message, std::shared_ptr<MailTransfer> transfer, std::function<void(const std::string& problem, const std::string& path)> whenDone);
  // sourceFile is empty for a message on the server.
  void saveAttachment(const std::string& folder, uint32_t uid, const std::string& sourceFile, const mail::Part& part, const std::string& path, std::shared_ptr<MailTransfer> transfer, Done whenDone);

  // ---- Writing ----
  void send(mail::Outgoing mail);        // Goes out as soon as there is a connection.
  const std::deque<Unsent>& outbox() const { return waiting; }
  void sendNow(uint32_t id);             // Tries again, also when the server has refused it before.
  bool takeBack(uint32_t id, mail::Outgoing& mail);  // From the outbox, to change it or to throw it away.
  uint32_t saveDraft(mail::Outgoing mail);
  const std::deque<mail::Outgoing>& drafts() const { return unfinished; }
  void removeDraft(uint32_t id);
  const std::vector<mail::Address>& people() const { return addressed; }  // Written to before, latest first.
  void forgetTraces();                   // Lists, messages in memory and people. Drafts and unsent mail stay.

  // ---- New mail ----
  void check(Done whenDone);
  int64_t checkedAtUtc() const { return lastCheckUtc; }
  void setWatched(bool isWatched);       // While the application shows mail, nothing is announced and connections are kept longer.

  static constexpr uint32_t largestOnFlash = 1024 * 1024;  // Of a message that is being sent without a card.

 private:
  using Work = std::function<std::string()>;  // On the mail task. Returns the problem.
  struct Task {
    Work work;
    Done whenDone;
    uint32_t sinceMs;
  };
  struct News {                         // What a look at the inbox found.
    mail::FolderState state;
    uint32_t unread = 0;
    std::vector<mail::Summary> fresh;
  };

  void submit(Work work, Done whenDone);
  void advance();
  void finishTask(const Task& task, const std::string& problem);
  void rest();
  // Runs an action with the folder open, once more when a connection that was kept turns out to have ended.
  std::string inFolder(const std::string& folder, const std::function<bool(mail::ImapClient&)>& action);
  std::string readMessage(const std::string& folder, uint32_t uid, mail::Message& message);
  std::string copyPart(const std::string& folder, uint32_t uid, const std::string& section, const std::shared_ptr<MailTransfer>& transfer, const mail::Sink& sink);
  std::string copyFromFile(const std::string& path, uint32_t offset, uint32_t length, const std::shared_ptr<MailTransfer>& transfer, const mail::Sink& sink);
  std::string deliver(const mail::Outgoing& mail, const MailAccount& from, const std::string& sentFolder, bool& isFinal);
  void sendNext();
  void announce(const News& news);
  void noteFresh(const News& news);
  mail::Summary* find(const std::string& folder, uint32_t uid);
  void forgetMessage(const std::string& folder, uint32_t uid);
  void setFlag(const std::string& folder, uint32_t uid, const char* flag, bool isSet);
  void remember(const std::vector<mail::Address>& people);
  void changed() { events.post({EventType::MailChanged}); }

  void loadAccount();
  void saveAccount(const std::string& password);
  void loadWriting();
  void saveWriting();
  void saveProgress();

  MainLoop& loop;
  EventBus& events;
  Scheduler& scheduler;
  SettingsService& settings;
  TimeService& time;
  JsonStore& store;
  FileService& files;
  WifiService& wifi;
  PowerService& power;
  NotificationService& notifications;
  EventBus::Subscription subscription;
  JobRunner jobs;

  MailAccount account;
  std::string refused;
  std::vector<mail::Folder> known;
  std::map<std::string, MailList> lists;
  std::deque<std::pair<std::string, std::shared_ptr<const mail::Message>>> opened;  // By folder and number.
  std::deque<Unsent> waiting;
  std::deque<mail::Outgoing> unfinished;
  std::vector<mail::Address> addressed;
  uint32_t lastId = 0;
  uint32_t unreadMessages = 0;
  uint32_t seenValidity = 0, seenNextUid = 0;  // Up to where new mail has been announced.
  int64_t lastCheckUtc = 0;
  int64_t nextCheckMs = 0;
  bool isChecking = false;
  bool isSendingNow = false;
  int watchers = 0;

  std::deque<Task> queue;
  int active = 0;
  uint32_t lastActiveMs = 0;
  PowerService::KeepAwake awake;
  WifiService::Use radio;

  // For the mail task.
  std::atomic<bool> hasEnded{false};
  std::atomic<bool> loginWasRefused{false};
  Mutex loginLock;
  mail::Login imapLogin, smtpLogin;
  mail::ImapClient imap{hasEnded};
};

}  // namespace cyborg
