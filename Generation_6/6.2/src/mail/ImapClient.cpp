#include "ImapClient.h"

#include <algorithm>
#include <cstdlib>

#include "../core/Rtos.h"

namespace cyborg::mail {

namespace {

constexpr uint32_t answerTimeoutMs = 30000;
constexpr size_t readBytes = 4096;
constexpr const char* summaryItems = "(UID FLAGS INTERNALDATE RFC822.SIZE BODY.PEEK[HEADER.FIELDS (FROM TO SUBJECT DATE CONTENT-TYPE)])";
constexpr size_t mostUids = 500;

struct KnownName {
  const char* name;
  FolderRole role;
};
// For servers that do not say what a folder is for.
constexpr KnownName knownNames[] = {{"sent", FolderRole::Sent},        {"sent items", FolderRole::Sent},   {"sent messages", FolderRole::Sent}, {"gesendet", FolderRole::Sent},     {"drafts", FolderRole::Drafts},
                                    {"entw\u00fcrfe", FolderRole::Drafts}, {"trash", FolderRole::Trash},       {"deleted items", FolderRole::Trash}, {"deleted messages", FolderRole::Trash}, {"papierkorb", FolderRole::Trash},
                                    {"junk", FolderRole::Junk},        {"spam", FolderRole::Junk},         {"junk e-mail", FolderRole::Junk},   {"archive", FolderRole::Archive},   {"archives", FolderRole::Archive}};

std::string listOf(const std::vector<uint32_t>& uids) {
  std::string text;
  for (const uint32_t uid : uids) text += (text.empty() ? "" : ",") + std::to_string(uid);
  return text;
}

std::string folded(std::string_view text) {  // What the server said, in one short line.
  std::string line = readableText(text, "utf-8");
  std::replace(line.begin(), line.end(), '\n', ' ');
  return line.substr(0, 160);
}

// Words after "OK", "NO" or "BAD", without the code in brackets.
std::string wordsOf(const ImapValue& response) {
  std::string text;
  for (size_t index = 2; index < response.items.size(); ++index) {
    if (index == 2 && response.items[index].text.starts_with("[")) continue;
    text += (text.empty() ? "" : " ") + response.items[index].text;
  }
  return folded(text);
}

const ImapValue* fetchedBody(const ImapValue& items) {
  for (size_t index = 0; index + 1 < items.items.size(); ++index) {
    if (items.items[index].kind == ImapValue::Kind::Word && items.items[index].text.size() > 5 && isSameText(std::string_view(items.items[index].text).substr(0, 5), "BODY[")) return &items.items[index + 1];
  }
  return nullptr;
}

}  // namespace

bool ImapClient::fail(const std::string& reason) {
  explanation = reason;
  return false;
}

void ImapClient::close() {
  connection.close();
  input.clear();
  assembler = {};
  abilities.clear();
  current.clear();
}

bool ImapClient::receive(ImapValue& response) {
  const uint32_t startedAtMs = uptimeMs();
  for (;;) {
    const ImapAssembler::State state = assembler.take(input);
    if (state == ImapAssembler::State::Complete) {
      response = assembler.response();
      return true;
    }
    if (state == ImapAssembler::State::Damaged) {
      close();
      return fail("The server's answer is too large.");
    }
    char buffer[readBytes];
    const size_t count = connection.read(buffer, sizeof(buffer), answerTimeoutMs, &cancelled);
    if (count == 0) {
      const WebError reason = connection.error();
      close();
      return fail(reason == WebError::NoConnection ? "The server ended the connection." : cyborg::describe(reason));
    }
    input.append(buffer, count);
    if (uptimeMs() - startedAtMs > 10 * answerTimeoutMs) {
      close();
      return fail(cyborg::describe(WebError::Timeout));
    }
  }
}

void ImapClient::noteAbilities(const ImapValue& response) {
  for (size_t index = 1; index < response.items.size(); ++index) {
    const ImapValue& item = response.items[index];
    if (item.is("CAPABILITY")) {
      abilities.clear();
      for (size_t next = index + 1; next < response.items.size(); ++next) abilities.push_back(response.items[next].text);
      return;
    }
    if (item.kind == ImapValue::Kind::Word && item.text.size() > 12 && isSameText(std::string_view(item.text).substr(0, 12), "[CAPABILITY ")) {
      abilities.clear();
      std::string_view rest = std::string_view(item.text).substr(12);
      while (!rest.empty()) {
        const size_t end = std::min(rest.find_first_of(" ]"), rest.size());
        if (end > 0) abilities.emplace_back(rest.substr(0, end));
        rest.remove_prefix(std::min(end + 1, rest.size()));
      }
      return;
    }
  }
}

bool ImapClient::can(std::string_view ability) const {
  return std::any_of(abilities.begin(), abilities.end(), [ability](const std::string& item) { return isSameText(item, ability); });
}

bool ImapClient::finish(const std::string& tag, std::string_view wanted, Result& result) {
  ImapValue response;
  while (receive(response)) {
    noteAbilities(response);
    const ImapValue& first = response.at(0);
    if (first.text == tag) {
      result.isOk = response.at(1).is("OK");
      if (!result.isOk) fail(wordsOf(response).empty() ? "The server refused." : "The server says: " + wordsOf(response));
      return result.isOk;
    }
    if (response.at(1).is("BYE")) {
      const std::string words = wordsOf(response);
      close();
      return fail(words.empty() ? "The server ended the connection." : "The server says: " + words);
    }
    if (!wanted.empty() && (response.at(1).is(wanted) || response.at(2).is(wanted))) result.lines.push_back(std::move(response));
    response = {};
  }
  return false;
}

bool ImapClient::run(const std::string& command, std::string_view wanted, Result& result) {
  if (!isOpen()) return fail("There is no connection to the server.");
  const std::string tag = "c" + std::to_string(++counter), line = tag + " " + command + "\r\n";
  if (!connection.write(line.data(), line.size())) {
    close();
    return fail("The connection to the server was lost.");
  }
  return finish(tag, wanted, result);
}

bool ImapClient::expect(const std::string& command) {
  Result result;
  return run(command, "", result);
}

bool ImapClient::startLiteral(const std::string& command, std::string& tag) {
  if (!isOpen()) return fail("There is no connection to the server.");
  tag = "c" + std::to_string(++counter);
  const std::string line = tag + " " + command + "\r\n";
  if (!connection.write(line.data(), line.size())) {
    close();
    return fail("The connection to the server was lost.");
  }
  ImapValue response;
  while (receive(response)) {
    if (response.at(0).is("+")) return true;
    if (response.at(0).text == tag) return fail("The server says: " + wordsOf(response));
  }
  return false;
}

bool ImapClient::open(const Login& login) {
  close();
  refused = false;
  explanation.clear();
  SecureConnection::Target target;
  target.host = login.host;
  target.port = login.port;
  if (!connection.open(target)) {
    const std::string more = connection.detail();
    return fail(std::string(cyborg::describe(connection.error())) + (more.empty() ? "" : " " + more));
  }
  ImapValue greeting;
  if (!receive(greeting)) return false;
  noteAbilities(greeting);
  if (greeting.at(1).is("BYE") || !greeting.at(0).is("*")) {
    close();
    return fail("This is not a mail server, or it does not want to talk now.");
  }
  if (greeting.at(1).is("PREAUTH")) return true;
  if (abilities.empty() && !expect("CAPABILITY")) return false;

  bool isIn = false;
  if (can("AUTH=PLAIN")) {
    const std::string secret = encodeBase64(std::string(1, '\0') + login.userName + std::string(1, '\0') + login.password);
    if (can("SASL-IR")) {
      isIn = expect("AUTHENTICATE PLAIN " + secret);
    } else {
      std::string tag;
      if (startLiteral("AUTHENTICATE PLAIN", tag)) {
        const std::string line = secret + "\r\n";
        Result result;
        isIn = connection.write(line.data(), line.size()) && finish(tag, "", result);
      }
    }
  } else if (can("LOGINDISABLED")) {
    close();
    return fail("The server accepts none of the ways to sign in that the watch knows.");
  } else if (!fitsInQuotes(login.userName) || !fitsInQuotes(login.password)) {
    close();
    return fail("This server cannot take a password with letters outside of the English alphabet.");
  } else {
    isIn = expect("LOGIN " + inQuotes(login.userName) + " " + inQuotes(login.password));
  }
  if (!isIn) {
    refused = isOpen();
    const std::string words = explanation;
    close();
    return fail(refused ? "The name or the password was not accepted." + (words.empty() ? "" : " " + words) : words);
  }
  if (!can("MOVE") && !can("UIDPLUS")) expect("CAPABILITY");  // Some only say after signing in what they can do.
  return isOpen();
}

// ---- Folders ----

bool ImapClient::folders(std::vector<Folder>& result) {
  Result answer;
  if (!run("LIST \"\" \"*\"", "LIST", answer)) return false;
  result.clear();
  std::vector<bool> hasRole(7, false);
  for (const ImapValue& line : answer.lines) {
    Folder folder;
    folder.name = line.at(4).text;
    if (folder.name.empty()) continue;
    const std::string delimiter = line.at(3).text;
    std::string readable = can("IMAP4rev2") && !can("IMAP4rev1") ? folder.name : decodeFolderName(folder.name);
    readable = readableText(readable, "utf-8");
    if (!delimiter.empty()) {
      const size_t cut = readable.rfind(delimiter);
      folder.depth = static_cast<uint8_t>(std::min<size_t>(4, static_cast<size_t>(std::count(readable.begin(), readable.end(), delimiter[0]))));
      if (cut != std::string::npos) readable = readable.substr(cut + 1);
    }
    folder.shown = readable;
    for (const ImapValue& mark : line.at(2).items) {
      if (mark.is("\\Noselect") || mark.is("\\NonExistent")) folder.canBeOpened = false;
      if (mark.is("\\Sent")) folder.role = FolderRole::Sent;
      if (mark.is("\\Drafts")) folder.role = FolderRole::Drafts;
      if (mark.is("\\Trash")) folder.role = FolderRole::Trash;
      if (mark.is("\\Junk")) folder.role = FolderRole::Junk;
      if (mark.is("\\Archive")) folder.role = FolderRole::Archive;
    }
    if (isSameText(folder.name, "INBOX")) {
      folder.role = FolderRole::Inbox;
      folder.shown = "Inbox";
    }
    hasRole[static_cast<size_t>(folder.role)] = true;
    result.push_back(std::move(folder));
  }
  for (Folder& folder : result) {
    if (folder.role != FolderRole::None || !folder.canBeOpened) continue;
    for (const KnownName& known : knownNames) {
      if (hasRole[static_cast<size_t>(known.role)] || !isSameText(folder.shown, known.name)) continue;
      folder.role = known.role;
      hasRole[static_cast<size_t>(known.role)] = true;
    }
  }
  std::stable_sort(result.begin(), result.end(), [](const Folder& a, const Folder& b) {
    const auto rank = [](const Folder& folder) { return folder.role == FolderRole::None ? 99 : static_cast<int>(folder.role); };
    return rank(a) < rank(b);
  });
  return true;
}

bool ImapClient::select(const std::string& folder, FolderState& state) {
  // Selecting again brings the present numbers.
  if (!isOpen()) return fail("There is no connection to the server.");
  const std::string tag = "c" + std::to_string(++counter), line = tag + " SELECT " + inQuotes(folder) + "\r\n";
  if (!connection.write(line.data(), line.size())) {
    close();
    return fail("The connection to the server was lost.");
  }
  current.clear();
  state = {};
  ImapValue response;
  while (receive(response)) {
    if (response.at(0).text == tag) {
      if (!response.at(1).is("OK")) return fail("The server says: " + wordsOf(response));
      current = folder;
      return true;
    }
    if (response.at(2).is("EXISTS")) state.messages = response.at(1).number();
    if (response.at(1).is("OK")) {
      const std::string& code = response.at(2).text;  // "[UIDVALIDITY 123]"
      if (code.starts_with("[UIDVALIDITY ")) state.validity = static_cast<uint32_t>(std::strtoul(code.c_str() + 13, nullptr, 10));
      if (code.starts_with("[UIDNEXT ")) state.nextUid = static_cast<uint32_t>(std::strtoul(code.c_str() + 9, nullptr, 10));
    }
    response = {};
  }
  return false;
}

// ---- Lists ----

bool ImapClient::readSummaries(const std::string& command, std::vector<Summary>& result) {
  Result answer;
  if (!run(command, "FETCH", answer)) return false;
  for (const ImapValue& line : answer.lines) {
    const ImapValue& items = line.at(3);
    const ImapValue *uid = items.after("UID"), *headers = fetchedBody(items);
    if (!uid || !headers) continue;  // News about flags of other messages may come in between.
    Summary summary = summaryFrom(Headers(headers->text));
    summary.uid = uid->number();
    if (const ImapValue* size = items.after("RFC822.SIZE")) summary.size = size->number();
    if (const ImapValue* received = items.after("INTERNALDATE")) {
      const int64_t date = parseDate(received->text);
      if (date > 0) summary.dateUtc = date;  // The sender may have written anything.
    }
    if (const ImapValue* flags = items.after("FLAGS")) {
      for (const ImapValue& flag : flags->items) {
        summary.isSeen |= flag.is("\\Seen");
        summary.isFlagged |= flag.is("\\Flagged");
        summary.isAnswered |= flag.is("\\Answered");
      }
    }
    result.push_back(std::move(summary));
  }
  std::sort(result.begin(), result.end(), [](const Summary& a, const Summary& b) { return a.uid > b.uid; });
  return true;
}

bool ImapClient::summaries(uint32_t first, uint32_t last, std::vector<Summary>& result) {
  result.clear();
  if (first == 0 || last < first) return true;
  return readSummaries("FETCH " + std::to_string(first) + ":" + std::to_string(last) + " " + summaryItems, result);
}

bool ImapClient::summariesOf(const std::vector<uint32_t>& uids, std::vector<Summary>& result) {
  result.clear();
  return uids.empty() || readSummaries("UID FETCH " + listOf(uids) + " " + summaryItems, result);
}

bool ImapClient::newUids(uint32_t firstUid, std::vector<uint32_t>& result) {
  Result answer;
  result.clear();
  if (!run("UID SEARCH UID " + std::to_string(firstUid) + ":* UNSEEN", "SEARCH", answer)) return false;
  for (const ImapValue& line : answer.lines) {
    for (size_t index = 2; index < line.items.size(); ++index) {
      const uint32_t uid = line.items[index].number();
      if (uid >= firstUid && result.size() < mostUids) result.push_back(uid);  // "*" always stands for the last one, however low.
    }
  }
  return true;
}

bool ImapClient::unreadCount(uint32_t& count) {
  Result answer;
  if (!run("UID SEARCH UNSEEN", "SEARCH", answer)) return false;
  count = 0;
  for (const ImapValue& line : answer.lines) count += static_cast<uint32_t>(line.items.size()) - 2;
  return true;
}

bool ImapClient::search(const std::string& words, std::vector<uint32_t>& result) {
  result.clear();
  Result answer;
  const std::string clean = trimmed(words);
  if (clean.empty()) return true;
  if (fitsInQuotes(clean)) {
    const std::string text = inQuotes(clean);
    if (!run("UID SEARCH OR OR FROM " + text + " TO " + text + " SUBJECT " + text, "SEARCH", answer)) return false;
  } else {
    // Other letters have to be announced and sent apart, three times over.
    const std::string size = "{" + std::to_string(clean.size()) + "}";
    std::string tag;
    if (!startLiteral("UID SEARCH CHARSET UTF-8 OR OR FROM " + size, tag)) return false;
    for (const std::string& next : {clean + " TO " + size + "\r\n", clean + " SUBJECT " + size + "\r\n"}) {
      if (!connection.write(next.data(), next.size())) return close(), fail("The connection to the server was lost.");
      ImapValue response;
      do {
        response = {};
        if (!receive(response)) return false;
        if (response.at(0).text == tag) return fail("The server says: " + wordsOf(response));
      } while (!response.at(0).is("+"));
    }
    const std::string last = clean + "\r\n";
    if (!connection.write(last.data(), last.size())) return close(), fail("The connection to the server was lost.");
    if (!finish(tag, "SEARCH", answer)) return false;
  }
  for (const ImapValue& line : answer.lines) {
    for (size_t index = 2; index < line.items.size(); ++index) result.push_back(line.items[index].number());
  }
  std::sort(result.rbegin(), result.rend());
  if (result.size() > mostUids) result.resize(mostUids);
  return true;
}

// ---- One message ----

bool ImapClient::describe(uint32_t uid, Message& message) {
  Result answer;
  if (!run("UID FETCH " + std::to_string(uid) + " (UID FLAGS INTERNALDATE RFC822.SIZE BODYSTRUCTURE BODY.PEEK[HEADER])", "FETCH", answer)) return false;
  for (const ImapValue& line : answer.lines) {
    const ImapValue& items = line.at(3);
    const ImapValue *headers = fetchedBody(items), *structure = items.after("BODYSTRUCTURE"), *number = items.after("UID");
    if (!headers || !structure || !number || number->number() != uid) continue;
    message.summary.uid = uid;
    if (const ImapValue* size = items.after("RFC822.SIZE")) message.summary.size = size->number();
    if (const ImapValue* received = items.after("INTERNALDATE")) message.summary.dateUtc = parseDate(received->text);
    if (const ImapValue* flags = items.after("FLAGS")) {
      for (const ImapValue& flag : flags->items) {
        message.summary.isSeen |= flag.is("\\Seen");
        message.summary.isFlagged |= flag.is("\\Flagged");
        message.summary.isAnswered |= flag.is("\\Answered");
      }
    }
    fillFromHeaders(message, Headers(headers->text));
    message.parts = partsFrom(*structure);
    return true;
  }
  return fail("The message is no longer there.");
}

bool ImapClient::fetch(uint32_t uid, const std::string& section, uint32_t offset, uint32_t length, std::string& piece) {
  Result answer;
  piece.clear();
  if (!run("UID FETCH " + std::to_string(uid) + " (UID BODY.PEEK[" + section + "]<" + std::to_string(offset) + "." + std::to_string(length) + ">)", "FETCH", answer)) return false;
  for (ImapValue& line : answer.lines) {
    if (line.items.size() < 4) continue;
    if (const ImapValue* data = fetchedBody(line.items[3])) {
      piece = std::move(const_cast<ImapValue*>(data)->text);
      return true;
    }
  }
  return fail("The message is no longer there.");
}

bool ImapClient::setFlag(uint32_t uid, const char* flag, bool isSet) { return expect("UID STORE " + std::to_string(uid) + (isSet ? " +" : " -") + "FLAGS.SILENT (" + flag + ")"); }

bool ImapClient::moveTo(uint32_t uid, const std::string& folder) {
  if (can("MOVE")) return expect("UID MOVE " + std::to_string(uid) + " " + inQuotes(folder));
  return expect("UID COPY " + std::to_string(uid) + " " + inQuotes(folder)) && erase(uid);
}

bool ImapClient::erase(uint32_t uid) {
  if (!setFlag(uid, "\\Deleted", true)) return false;
  // Without UIDPLUS the server can only remove everything that is marked, which may include marks made elsewhere. Then
  // the message stays marked, and disappears when another program tidies up.
  return !can("UIDPLUS") || expect("UID EXPUNGE " + std::to_string(uid));
}

bool ImapClient::append(const std::string& folder, uint32_t size, const std::function<bool(const Sink&)>& source) {
  std::string tag;
  if (!startLiteral("APPEND " + inQuotes(folder) + " (\\Seen) {" + std::to_string(size) + "}", tag)) return false;
  size_t sent = 0;
  const bool isComplete = source([&](std::string_view piece) {
    sent += piece.size();
    return sent <= size && connection.write(piece.data(), piece.size());
  });
  if (!isComplete || sent != size || !connection.write("\r\n", 2)) {
    close();
    return fail("The message could not be put into the folder.");
  }
  Result result;
  return finish(tag, "", result);
}

}  // namespace cyborg::mail
