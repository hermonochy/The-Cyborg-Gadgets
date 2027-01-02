#pragma once

#include <string>
#include <vector>

namespace cyborg::mail {

// A service whose mail the watch can fetch and send. None of them lives from reading mail.
struct Provider {
  const char* name;
  const char* place;               // Of the people who run it, and what an account takes.
  const char* domains;             // Of its addresses, separated by blanks; others may be possible too.
  const char* imapHost;
  const char* smtpHost;
  bool usesOnlyNameBeforeAt;       // To sign in.
  const char* passwordHint;        // Empty when it is the usual password.
};

const std::vector<Provider>& providers();
const Provider* providerFor(const std::string& address);  // By its domain; nullptr for others.
// Why an address of a well-known service cannot be used, or empty.
std::string objectionTo(const std::string& address);

inline constexpr int imapPort = 993, smtpPort = 465;  // Both encrypted from the first byte.

}  // namespace cyborg::mail
