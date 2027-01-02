#pragma once

#include <atomic>
#include <functional>
#include <string>
#include <vector>

#include "../hardware/SecureConnection.h"
#include "ImapValue.h"
#include "MailMessage.h"

namespace cyborg::mail {

// How to reach one of the two servers of an account.
struct Login {
  std::string host;
  int port = 0;
  std::string userName, password;
};

enum class FolderRole : uint8_t { None, Inbox, Sent, Drafts, Trash, Junk, Archive };

struct Folder {
  std::string name;            // As the server knows it.
  std::string shown;           // As people read it, without the folders above it.
  FolderRole role = FolderRole::None;
  uint8_t depth = 0;
  bool canBeOpened = true;
};

struct FolderState {
  uint32_t messages = 0;
  uint32_t validity = 0;       // Numbers of messages mean nothing any more once this changes.
  uint32_t nextUid = 0;
};

// Talks to the server that keeps the mail (IMAP). All calls block, on the mail task. After one has failed, problem()
// says why; when the connection has ended with it, isOpen() is false.
class ImapClient {
 public:
  explicit ImapClient(const std::atomic<bool>& cancelFlag) : cancelled(cancelFlag) {}

  bool open(const Login& login);
  void close();
  bool isOpen() const { return connection.isOpen(); }
  bool wasRefused() const { return refused; }  // The name or the password, and not the connection.
  const std::string& problem() const { return explanation; }

  bool folders(std::vector<Folder>& result);
  bool select(const std::string& folder, FolderState& state);          // Also asks anew when it is selected already.
  const std::string& selected() const { return current; }
  // Summaries of the messages at these places, 1 being the oldest. Newest first.
  bool summaries(uint32_t first, uint32_t last, std::vector<Summary>& result);
  bool summariesOf(const std::vector<uint32_t>& uids, std::vector<Summary>& result);
  bool newUids(uint32_t firstUid, std::vector<uint32_t>& result);      // Unread ones from there on.
  bool search(const std::string& words, std::vector<uint32_t>& result);  // In senders, recipients and subjects. Newest first.
  bool unreadCount(uint32_t& count);

  bool describe(uint32_t uid, Message& message);                       // Headers and parts, but no text yet.
  // Fetches from a part, or the whole message when section is empty. Fewer bytes than asked for mean that it ends there.
  bool fetch(uint32_t uid, const std::string& section, uint32_t offset, uint32_t length, std::string& piece);
  bool setFlag(uint32_t uid, const char* flag, bool isSet);            // "\\Seen", "\\Flagged", "\\Answered"
  bool moveTo(uint32_t uid, const std::string& folder);
  bool erase(uint32_t uid);                                            // For good.
  // Puts a message into a folder. source is asked for its next piece until it has given size bytes.
  bool append(const std::string& folder, uint32_t size, const std::function<bool(const Sink&)>& source);

 private:
  struct Result {
    bool isOk = false;
    std::vector<ImapValue> lines;     // The untagged answers of interest.
  };

  bool receive(ImapValue& response);
  // Sends a command and collects the answers whose first or second word is wanted, until the server has finished.
  bool run(const std::string& command, std::string_view wanted, Result& result);
  bool finish(const std::string& tag, std::string_view wanted, Result& result);
  bool expect(const std::string& command);                             // Success is all that matters.
  bool startLiteral(const std::string& command, std::string& tag);     // Waits until the server is ready for it.
  void noteAbilities(const ImapValue& response);
  bool can(std::string_view ability) const;
  bool fail(const std::string& reason);
  bool readSummaries(const std::string& command, std::vector<Summary>& result);

  const std::atomic<bool>& cancelled;
  SecureConnection connection;
  ImapAssembler assembler;
  std::string input;
  std::vector<std::string> abilities;
  std::string current;
  std::string explanation;
  bool refused = false;
  uint32_t counter = 0;
};

}  // namespace cyborg::mail
