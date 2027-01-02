#pragma once

// A pretend mail service for tests: IMAP on port 993, SMTP on port 465, one account.
#include <algorithm>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <vector>

#include "../../src/mail/MailText.h"
#include "HostState.h"

namespace host {

struct StoredMail {
  uint32_t uid = 0;
  std::string raw;                                // The whole message, with CR LF.
  std::string structure;                          // Its BODYSTRUCTURE, as a server would send it.
  std::map<std::string, std::string> sections;    // By number, as they travel.
  std::set<std::string> flags;
};

struct MailBox {
  struct Folder {
    std::string marks;
    uint32_t validity = 1000;
    uint32_t nextUid = 1;
    std::vector<StoredMail> messages;
  };
  struct Sent {
    std::string from;
    std::vector<std::string> to;
    std::string data;                             // As received, with the dots taken back.
  };

  std::mutex lock;
  std::string user = "ada@posteo.de", password = "correct horse";
  std::string abilities = "IMAP4rev1 SASL-IR AUTH=PLAIN UIDPLUS MOVE";
  std::map<std::string, Folder> folders{{"INBOX", {"\\HasNoChildren", 1000, 1, {}}},
                                        {"Sent", {"\\HasNoChildren \\Sent", 1001, 1, {}}},
                                        {"Trash", {"\\HasNoChildren \\Trash", 1002, 1, {}}},
                                        {"Entw&APw-rfe", {"\\HasNoChildren \\Drafts", 1003, 1, {}}},
                                        {"Archive/2025", {"\\HasNoChildren", 1004, 1, {}}}};
  std::vector<Sent> sent;
  std::vector<std::string> commands;              // What IMAP clients have asked, without tags.
  std::string refusedRecipient;                   // Gets "550".
  std::string greeting = "220 mail.example ESMTP";
  bool leavesUnconfirmed = false;                 // Takes a message and ends the connection without a word.
  int connections = 0;
  std::vector<std::shared_ptr<SecurePeer>> peers;

  StoredMail& add(const std::string& folder, const std::string& headers, const std::string& text, bool isSeen = false) {
    std::lock_guard guard(lock);
    Folder& target = folders[folder];
    StoredMail mail;
    mail.uid = target.nextUid++;
    std::string head = headers, body = text;
    for (std::string* part : {&head, &body}) {
      for (size_t at = 0; (at = part->find('\n', at)) != std::string::npos; at += 2) part->replace(at, 1, "\r\n");
    }
    mail.raw = head + "\r\n" + body;
    mail.structure = "(\"TEXT\" \"PLAIN\" (\"CHARSET\" \"utf-8\") NIL NIL \"8BIT\" " + std::to_string(body.size()) + " 3 NIL NIL NIL NIL)";
    mail.sections["1"] = body;
    if (isSeen) mail.flags.insert("\\Seen");
    target.messages.push_back(mail);
    return target.messages.back();
  }

  void leaveAll() {                               // The server ends every connection.
    for (const auto& peer : peers) peer->hasLeft = true;
    peers.clear();
  }
};

class ImapPeer : public SecurePeer {
 public:
  explicit ImapPeer(std::shared_ptr<MailBox> mailBox) : box(std::move(mailBox)) {}
  std::string greeting() override { return "* OK [CAPABILITY " + box->abilities + "] ready\r\n"; }

  std::string receive(std::string_view bytes) override {
    std::lock_guard guard(box->lock);
    input += bytes;
    std::string answer;
    for (;;) {
      if (literal > 0) {
        if (input.size() < literal) return answer;
        line += input.substr(0, literal);
        texts.push_back(input.substr(0, literal));
        input.erase(0, literal);
        literal = 0;
      }
      const size_t end = input.find("\r\n");
      if (end == std::string::npos) return answer;
      const std::string piece = input.substr(0, end);
      input.erase(0, end + 2);
      line += piece;
      if (!piece.empty() && piece.back() == '}') {
        literal = std::stoul(piece.substr(piece.rfind('{') + 1));
        answer += "+ go on\r\n";
        if (literal == 0) texts.emplace_back();
        continue;
      }
      answer += obey(line);
      line.clear();
      texts.clear();
    }
  }

 private:
  static std::string unquoted(const std::string& text) {
    std::string result;
    for (size_t at = 0; at < text.size(); ++at) {
      if (text[at] == '"') continue;
      if (text[at] == '\\' && at + 1 < text.size() && (text[at + 1] == '"' || text[at + 1] == '\\')) ++at;
      result += text[at];
    }
    return result;
  }

  static std::string flagsOf(const StoredMail& mail) {
    std::string text;
    for (const std::string& flag : mail.flags) text += (text.empty() ? "" : " ") + flag;
    return "(" + text + ")";
  }

  static std::string literalOf(const std::string& text) { return "{" + std::to_string(text.size()) + "}\r\n" + text; }

  std::string describe(const StoredMail& mail, size_t place, const std::string& items) const {
    std::string text = "* " + std::to_string(place) + " FETCH (UID " + std::to_string(mail.uid);
    if (items.find("FLAGS") != std::string::npos) text += " FLAGS " + flagsOf(mail);
    const std::string head = mail.raw.substr(0, mail.raw.find("\r\n\r\n") + 4);
    if (items.find("INTERNALDATE") != std::string::npos) {
      const int64_t date = cyborg::mail::parseDate(cyborg::mail::Headers(head).get("date"));
      std::string day = cyborg::mail::formatDate(date).substr(5);
      day[2] = day[6] = '-';
      text += " INTERNALDATE \"" + day + "\"";
    }
    if (items.find("RFC822.SIZE") != std::string::npos) text += " RFC822.SIZE " + std::to_string(mail.raw.size());
    if (items.find("BODYSTRUCTURE") != std::string::npos) text += " BODYSTRUCTURE " + mail.structure;
    const size_t start = items.find("BODY.PEEK[");
    if (start != std::string::npos) {
      const size_t close = items.find(']', start);
      const std::string section = items.substr(start + 10, close - start - 10);
      std::string content = section.empty() ? mail.raw : section.starts_with("HEADER") ? head : mail.sections.count(section) ? mail.sections.at(section) : "";
      if (items.compare(close, 2, "]<") == 0) {
        const size_t from = std::stoul(items.substr(close + 2)), count = std::stoul(items.substr(items.find('.', close) + 1));
        content = from < content.size() ? content.substr(from, count) : "";
        text += " BODY[" + section + "]<" + std::to_string(from) + "> " + literalOf(content);
      } else {
        text += " BODY[" + section + "] " + literalOf(content);
      }
    }
    return text + ")\r\n";
  }

  std::string obey(const std::string& whole) {
    const size_t blank = whole.find(' ');
    const std::string tag = whole.substr(0, blank), command = whole.substr(blank + 1);
    box->commands.push_back(command);
    const auto starts = [&](const std::string& word) { return command.compare(0, word.size(), word) == 0; };
    const auto ok = [&](const std::string& text = "done") { return tag + " OK " + text + "\r\n"; };
    const auto no = [&](const std::string& text) { return tag + " NO " + text + "\r\n"; };
    if (starts("CAPABILITY")) return "* CAPABILITY " + box->abilities + "\r\n" + ok();
    if (starts("AUTHENTICATE PLAIN ") || starts("LOGIN ")) {
      const std::string wanted = starts("LOGIN ") ? cyborg::mail::encodeBase64(std::string(1, '\0') + unquoted(command.substr(6, command.find("\" \"") - 5)) + std::string(1, '\0') +
                                                                              unquoted(command.substr(command.find("\" \"") + 2)))
                                                  : command.substr(19);
      const std::string right = cyborg::mail::encodeBase64(std::string(1, '\0') + box->user + std::string(1, '\0') + box->password);
      isIn = wanted == right;
      return isIn ? ok("[CAPABILITY " + box->abilities + "] welcome") : no("[AUTHENTICATIONFAILED] Authentication failed.");
    }
    if (!isIn) return no("Sign in first");
    if (starts("LIST ")) {
      std::string text;
      for (const auto& [name, folder] : box->folders) text += "* LIST (" + folder.marks + ") \"/\" \"" + name + "\"\r\n";
      return text + "* LIST (\\Noselect \\HasChildren) \"/\" \"Archive\"\r\n" + ok();
    }
    if (starts("SELECT ")) {
      const std::string name = unquoted(command.substr(7));
      if (!box->folders.count(name)) return no("No such mailbox");
      selected = name;
      const MailBox::Folder& folder = box->folders[name];
      return "* FLAGS (\\Seen \\Answered)\r\n* " + std::to_string(folder.messages.size()) + " EXISTS\r\n* 0 RECENT\r\n* OK [UIDVALIDITY " + std::to_string(folder.validity) + "] valid\r\n* OK [UIDNEXT " +
             std::to_string(folder.nextUid) + "] next\r\n" + ok("[READ-WRITE] selected");
    }
    if (starts("APPEND ")) {
      const std::string name = unquoted(command.substr(7, command.find(" (") - 7));
      MailBox::Folder& folder = box->folders[name];
      StoredMail mail;
      mail.uid = folder.nextUid++;
      mail.raw = texts.empty() ? "" : texts.back();
      mail.flags.insert("\\Seen");
      folder.messages.push_back(mail);
      return ok("[APPENDUID 1 1] done");
    }
    if (selected.empty()) return tag + " BAD Select first\r\n";
    MailBox::Folder& folder = box->folders[selected];
    const bool byUid = starts("UID ");
    const std::string rest = byUid ? command.substr(4) : command;
    if (rest.starts_with("FETCH ")) {
      const std::string range = rest.substr(6, rest.find(' ', 6) - 6), items = rest.substr(rest.find(' ', 6) + 1);
      std::string text;
      for (size_t index = 0; index < folder.messages.size(); ++index) {
        if (isIn_(range, byUid ? folder.messages[index].uid : index + 1)) text += describe(folder.messages[index], index + 1, items);
      }
      return text + ok();
    }
    if (rest.starts_with("SEARCH ")) {
      std::string text = "* SEARCH";
      std::string words = texts.empty() ? "" : texts.back();
      if (words.empty() && rest.find("SUBJECT ") != std::string::npos) words = unquoted(rest.substr(rest.rfind("SUBJECT ") + 8));
      for (const StoredMail& mail : folder.messages) {
        if (rest.find("UNSEEN") != std::string::npos && mail.flags.count("\\Seen")) continue;
        const size_t from = rest.find("UID ");
        if (from != std::string::npos && mail.uid < std::stoul(rest.substr(from + 4)) && mail.uid != folder.messages.back().uid) continue;
        if (!words.empty() && mail.raw.substr(0, mail.raw.find("\r\n\r\n")).find(words) == std::string::npos && cyborg::mail::Headers(mail.raw).text("subject").find(words) == std::string::npos) continue;
        text += " " + std::to_string(mail.uid);
      }
      return text + "\r\n" + ok();
    }
    const size_t word = rest.find(' '), number = std::stoul(rest.substr(word + 1));
    const auto mail = std::find_if(folder.messages.begin(), folder.messages.end(), [&](const StoredMail& item) { return item.uid == number; });
    if (mail == folder.messages.end()) return ok("nothing to do");
    if (rest.starts_with("STORE ")) {
      const std::string flag = rest.substr(rest.find("(") + 1, rest.find(")") - rest.find("(") - 1);
      if (rest.find(" -FLAGS") != std::string::npos) mail->flags.erase(flag);
      if (rest.find(" +FLAGS") != std::string::npos) mail->flags.insert(flag);
      return ok();
    }
    if (rest.starts_with("MOVE ") || rest.starts_with("COPY ")) {
      const std::string name = unquoted(rest.substr(rest.find(' ', word + 1) + 1));
      if (!box->folders.count(name)) return no("[TRYCREATE] No such mailbox");
      StoredMail copy = *mail;
      copy.uid = box->folders[name].nextUid++;
      if (rest.starts_with("MOVE ")) folder.messages.erase(mail);
      box->folders[name].messages.push_back(copy);
      return ok();
    }
    if (rest.starts_with("EXPUNGE ")) {
      if (mail->flags.count("\\Deleted")) folder.messages.erase(mail);
      return ok();
    }
    return tag + " BAD Unknown\r\n";
  }

  // Whether "3", "2:5", "7:*" or "1,4" takes in the number.
  static bool isIn_(const std::string& range, size_t number) {
    for (size_t at = 0; at < range.size();) {
      const size_t end = std::min(range.find(',', at), range.size()), colon = range.substr(at, end - at).find(':');
      const size_t first = std::stoul(range.substr(at)), last = colon == std::string::npos ? first : range[at + colon + 1] == '*' ? SIZE_MAX : std::stoul(range.substr(at + colon + 1));
      if (number >= first && number <= last) return true;
      at = end + 1;
    }
    return false;
  }

  std::shared_ptr<MailBox> box;
  std::string input, line, selected;
  std::vector<std::string> texts;
  size_t literal = 0;
  bool isIn = false;
};

class SmtpPeer : public SecurePeer {
 public:
  explicit SmtpPeer(std::shared_ptr<MailBox> mailBox) : box(std::move(mailBox)) {}
  std::string greeting() override { return box->greeting + "\r\n"; }

  std::string receive(std::string_view bytes) override {
    std::lock_guard guard(box->lock);
    input += bytes;
    std::string answer;
    for (size_t end; (end = input.find("\r\n")) != std::string::npos;) {
      std::string line = input.substr(0, end);
      input.erase(0, end + 2);
      if (isData) {
        if (line == ".") {
          isData = false;
          box->sent.push_back(mail);
          if (box->leavesUnconfirmed) return hasLeft = true, "";
          answer += "250 2.0.0 Queued\r\n";
          continue;
        }
        if (!line.empty() && line[0] == '.') line.erase(0, 1);
        mail.data += line + "\r\n";
        continue;
      }
      box->commands.push_back(line);
      if (line.starts_with("EHLO")) {
        answer += "250-mail.example\r\n250-SIZE 20000000\r\n250-8BITMIME\r\n250 AUTH PLAIN LOGIN\r\n";
      } else if (line.starts_with("AUTH PLAIN ")) {
        isIn = line.substr(11) == cyborg::mail::encodeBase64(std::string(1, '\0') + box->user + std::string(1, '\0') + box->password);
        answer += isIn ? "235 2.7.0 Welcome\r\n" : "535 5.7.8 Authentication failed\r\n";
      } else if (!isIn && !line.starts_with("QUIT")) {
        answer += "530 5.7.0 Sign in first\r\n";
      } else if (line.starts_with("MAIL FROM:<")) {
        mail = {};
        mail.from = line.substr(11, line.find('>') - 11);
        answer += "250 2.1.0 Ok\r\n";
      } else if (line.starts_with("RCPT TO:<")) {
        const std::string person = line.substr(9, line.find('>') - 9);
        const bool isRefused = person == box->refusedRecipient;
        if (!isRefused) mail.to.push_back(person);
        answer += isRefused ? "550 5.1.1 No such person here\r\n" : "250 2.1.5 Ok\r\n";
      } else if (line == "DATA") {
        isData = true;
        answer += "354 Go on\r\n";
      } else if (line == "QUIT") {
        answer += "221 2.0.0 Bye\r\n";
      } else {
        answer += "500 5.5.2 Unknown\r\n";
      }
    }
    return answer;
  }

 private:
  std::shared_ptr<MailBox> box;
  std::string input;
  MailBox::Sent mail;
  bool isData = false, isIn = false;
};

// Makes the service reachable under every name.
inline std::shared_ptr<MailBox> startMailService() {
  auto box = std::make_shared<MailBox>();
  state().secureServer = [box](const cyborg::SecureConnection::Target& target, cyborg::WebError& error) -> std::shared_ptr<SecurePeer> {
    std::shared_ptr<SecurePeer> peer;
    if (target.port == 993) peer = std::make_shared<ImapPeer>(box);
    if (target.port == 465) peer = std::make_shared<SmtpPeer>(box);
    if (!peer) return error = cyborg::WebError::NoConnection, nullptr;
    std::lock_guard guard(box->lock);
    ++box->connections;
    box->peers.push_back(peer);
    return peer;
  };
  return box;
}

}  // namespace host
