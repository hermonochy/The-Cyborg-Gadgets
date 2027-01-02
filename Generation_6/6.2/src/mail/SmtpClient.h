#pragma once

#include <atomic>
#include <functional>
#include <string>
#include <vector>

#include "../hardware/SecureConnection.h"
#include "ImapClient.h"

namespace cyborg::mail {

// Hands a message to the server that sends it on (SMTP). Blocks, on the mail task.
class SmtpClient {
 public:
  explicit SmtpClient(const std::atomic<bool>& cancelFlag) : cancelled(cancelFlag) {}

  bool open(const Login& login);  // And signs in.
  void close();
  // source delivers the message as it travels. After a failure, isFinal() tells whether trying again later is of no use.
  bool send(const std::string& sender, const std::vector<Address>& recipients, uint32_t size, const std::function<bool(const Sink&)>& source);

  const std::string& problem() const { return explanation; }
  bool isFinal() const { return final; }

 private:
  int command(const std::string& line);  // The code of the answer, or zero.
  int answer();
  bool fail(const std::string& reason, bool isFinalFailure = false);
  bool refuse(const std::string& what);  // With what the server said.

  const std::atomic<bool>& cancelled;
  SecureConnection connection;
  std::string input;
  std::string said;           // The last answer, one line for each of its lines.
  std::string explanation;
  bool final = false;
  bool takesSize = false;     // Lets the server refuse a large message before it is sent.
};

// Doubles dots at the start of lines, and makes every line end with CR LF, as the message is cut into pieces.
class DotStuffer {
 public:
  std::string stuff(std::string_view piece);
  std::string end() const { return isAtStart ? ".\r\n" : "\r\n.\r\n"; }

 private:
  bool isAtStart = true;
  bool wasReturn = false;
};

}  // namespace cyborg::mail
