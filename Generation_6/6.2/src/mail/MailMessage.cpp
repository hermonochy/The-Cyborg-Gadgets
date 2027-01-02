#include "MailMessage.h"

#include <algorithm>
#include <array>
#include <cctype>

#include "../web/HtmlParser.h"
#include "../web/Url.h"

namespace cyborg::mail {

namespace {

constexpr size_t mostParts = 60, mostLinks = 60, deepest = 12;
constexpr size_t largestHeaders = 64 * 1024, longestKeptLine = 2048;
constexpr size_t longestQuote = 24 * 1024;
constexpr size_t usualWidth = 60, widestLine = 80;  // Of lines that were broken by the sender's program.
constexpr size_t fileLineBytes = 57;                // Makes base64 lines of 76 letters.

struct MediaType {
  std::string_view extension, type;
};
constexpr MediaType mediaTypes[] = {
    {"bmp", "image/bmp"},   {"c", "text/plain"},     {"cpp", "text/plain"},     {"css", "text/css"},     {"csv", "text/csv"},       {"eml", "message/rfc822"},   {"flac", "audio/flac"},
    {"gif", "image/gif"},   {"h", "text/plain"},     {"htm", "text/html"},      {"html", "text/html"},   {"ics", "text/calendar"},  {"jpeg", "image/jpeg"},      {"jpg", "image/jpeg"},
    {"json", "application/json"}, {"log", "text/plain"}, {"m4a", "audio/mp4"},   {"md", "text/markdown"}, {"mp3", "audio/mpeg"},     {"mp4", "video/mp4"},        {"ogg", "audio/ogg"},
    {"opus", "audio/ogg"},  {"pdf", "application/pdf"}, {"png", "image/png"},    {"py", "text/x-python"}, {"svg", "image/svg+xml"},  {"txt", "text/plain"},       {"wav", "audio/wav"},
    {"webm", "video/webm"}, {"webp", "image/webp"},  {"zip", "application/zip"},
};

bool startsWith(std::string_view text, std::string_view start) { return text.size() >= start.size() && isSameText(text.substr(0, start.size()), start); }

std::string extensionOf(std::string_view name) {
  const size_t dot = name.rfind('.');
  if (dot == std::string_view::npos || name.size() - dot > 8) return "";
  std::string text(name.substr(dot + 1));
  std::transform(text.begin(), text.end(), text.begin(), [](char letter) { return static_cast<char>(std::tolower(static_cast<uint8_t>(letter))); });
  return text;
}

// ---- Text ----

void addLink(Body& body, std::string text, const std::string& address) {
  if (body.links.size() >= mostLinks || address.size() > 2000) return;
  const auto known = std::find_if(body.links.begin(), body.links.end(), [&](const Link& link) { return link.address == address; });
  if (known != body.links.end()) return;
  body.links.push_back({std::move(text), address});
}

void findLinks(Body& body) {
  const std::string& text = body.text;
  for (size_t at = 0; at < text.size();) {
    const size_t start = text.find("http", at);
    if (start == std::string::npos) return;
    at = start + 4;
    const std::string_view rest = std::string_view(text).substr(start);
    if (!rest.starts_with("https://") && !rest.starts_with("http://")) continue;
    size_t end = start;
    while (end < text.size() && static_cast<uint8_t>(text[end]) > 32 && std::string_view("<>\"").find(text[end]) == std::string_view::npos) ++end;
    while (end > start && std::string_view(".,;:!?')]*").find(text[end - 1]) != std::string_view::npos && !(text[end - 1] == ')' && text.substr(start, end - start).find('(') != std::string::npos)) --end;
    web::Url url;
    if (web::parseUrl(text.substr(start, end - start), url)) addLink(body, "", text.substr(start, end - start));
    at = std::max(at, end);
  }
}

// How many ">" a line starts with; at is set behind them.
size_t quoteDepth(std::string_view line, size_t& at) {
  size_t depth = 0;
  at = 0;
  for (size_t index = 0; index < line.size(); ++index) {
    if (line[index] == '>') {
      ++depth;
      at = index + 1;
    } else if (line[index] != ' ' || depth == 0) {
      break;
    }
  }
  if (depth > 0 && at < line.size() && line[at] == ' ') ++at;
  return depth;
}

// Programs break lines after some 70 letters, which are far more than fit on the watch.
bool continues(std::string_view line, std::string_view next) {
  if (line.size() < usualWidth || line.size() > widestLine || next.empty()) return false;
  const auto first = static_cast<uint8_t>(next.front());
  return std::isalnum(first) || first >= 0x80 || next.front() == '(' || next.front() == '"';
}

std::string joinLines(std::string_view text, bool isFlowed) {
  std::string result;
  result.reserve(text.size());
  std::string_view previous;
  size_t previousDepth = 0;
  bool isFirst = true, flowsOn = false;
  for (size_t start = 0; start <= text.size();) {
    const size_t end = std::min(text.find('\n', start), text.size());
    std::string_view line = text.substr(start, end - start);
    start = end + 1;
    size_t content = 0;
    const size_t depth = quoteDepth(line, content);
    line.remove_prefix(content);
    if (isFlowed && depth == 0 && !line.empty() && line.front() == ' ') line.remove_prefix(1);  // Protects lines that start with ">" or a blank.
    const bool isSignature = line == "-- ";
    const bool joins = !isFirst && depth == previousDepth && !isSignature && (isFlowed ? flowsOn : continues(previous, line));
    if (joins) {
      if (!result.empty() && result.back() != ' ') result += ' ';
    } else {
      if (!isFirst) result += '\n';
      if (depth > 0) result += std::string(depth, '>') + " ";
    }
    result += line;
    flowsOn = isFlowed && !isSignature && !line.empty() && line.back() == ' ';
    previous = line;
    previousDepth = depth;
    isFirst = false;
  }
  // No more than one empty line in a row.
  std::string tidy;
  tidy.reserve(result.size());
  int breaks = 0;
  for (const char letter : result) {
    if (letter == '\n') {
      while (!tidy.empty() && tidy.back() == ' ') tidy.pop_back();
      if (++breaks > 2) continue;
    } else {
      breaks = 0;
    }
    tidy += letter;
  }
  while (!tidy.empty() && std::isspace(static_cast<uint8_t>(tidy.back()))) tidy.pop_back();
  tidy.erase(0, std::min(tidy.find_first_not_of('\n'), tidy.size()));
  return tidy;
}

// Turns the tree of a formatted message into lines.
class Reader {
 public:
  Reader(const web::Document& page, Body& target) : document(page), body(target) {}

  void read(web::NodeId start) {
    walk(start, 0);
    while (!body.text.empty() && std::isspace(static_cast<uint8_t>(body.text.back()))) body.text.pop_back();
  }

 private:
  void breakLine(int wanted) {
    if (body.text.empty()) return;
    while (!body.text.empty() && body.text.back() == ' ') body.text.pop_back();
    int present = 0;
    while (present < wanted && static_cast<size_t>(present) < body.text.size() && body.text[body.text.size() - 1 - static_cast<size_t>(present)] == '\n') ++present;
    body.text.append(static_cast<size_t>(wanted - present), '\n');
  }

  void add(std::string_view text, bool keepsBlanks) {
    for (size_t at = 0; at < text.size(); ++at) {
      const char letter = text[at];
      // Senders fill up lines with letters that nobody sees.
      if (static_cast<uint8_t>(letter) == 0xE2 && at + 2 < text.size() && static_cast<uint8_t>(text[at + 1]) == 0x80 && static_cast<uint8_t>(text[at + 2]) >= 0x8B && static_cast<uint8_t>(text[at + 2]) <= 0x8F) {
        at += 2;
        continue;
      }
      if (static_cast<uint8_t>(letter) == 0xCD && at + 1 < text.size() && static_cast<uint8_t>(text[at + 1]) == 0x8F) {
        ++at;
        continue;
      }
      if (static_cast<uint8_t>(letter) == 0xC2 && at + 1 < text.size() && (static_cast<uint8_t>(text[at + 1]) == 0xA0 || static_cast<uint8_t>(text[at + 1]) == 0xAD)) {
        if (static_cast<uint8_t>(text[at + 1]) == 0xA0) addBlank();
        ++at;
        continue;
      }
      if (web::isSpace(letter)) {
        if (keepsBlanks) {
          if (letter == '\n') body.text += '\n';
          if (letter != '\n' && letter != '\r') body.text += ' ';
        } else {
          addBlank();
        }
        continue;
      }
      startLine();
      body.text += letter;
    }
  }

  void addBlank() {
    if (!body.text.empty() && body.text.back() != ' ' && body.text.back() != '\n') body.text += ' ';
  }

  void startLine() {
    if (quotes > 0 && (body.text.empty() || body.text.back() == '\n')) body.text += std::string(static_cast<size_t>(quotes), '>') + " ";
  }

  bool isHidden(web::NodeId node) const {
    if (document.has(node, web::Name::hidden)) return true;
    std::string style(document.attributeOr(node, web::Name::style));
    style.erase(std::remove_if(style.begin(), style.end(), [](char letter) { return web::isSpace(letter); }), style.end());
    std::transform(style.begin(), style.end(), style.begin(), [](char letter) { return static_cast<char>(std::tolower(static_cast<uint8_t>(letter))); });
    return style.find("display:none") != std::string::npos || style.find("max-height:0") != std::string::npos || style.find("font-size:0") != std::string::npos;
  }

  void walk(web::NodeId node, int depth) {
    using web::Name;
    if (depth > 100 || body.text.size() > largestText) return;
    const web::Node& item = document[node];
    if (item.kind == web::NodeKind::Text) return add(item.text, inPre > 0);
    if (document.isElement(node) && isHidden(node)) return;
    int lines = 0;
    switch (item.name) {
      case Name::head:
      case Name::style:
      case Name::script:
      case Name::title:
      case Name::noscript:
      case Name::svg:
        return;
      case Name::br:
        body.text += '\n';
        return;
      case Name::hr:
        breakLine(1);
        startLine();
        body.text += "———";
        breakLine(1);
        return;
      case Name::img: {
        const std::string_view source = document.attributeOr(node, Name::src);
        if (startsWith(source, "http")) ++body.hiddenPictures;
        const std::string alternative = trimmed(document.attributeOr(node, Name::alt));
        if (alternative.size() > 1) add("[" + alternative + "]", false);
        return;
      }
      case Name::p:
      case Name::h1:
      case Name::h2:
      case Name::h3:
      case Name::h4:
      case Name::ul:
      case Name::ol:
      case Name::blockquote:
      case Name::pre:
        lines = 2;
        break;
      case Name::div:
      case Name::tr:
      case Name::table:
      case Name::li:
      case Name::section:
      case Name::article:
      case Name::header:
      case Name::footer:
      case Name::h5:
      case Name::h6:
      case Name::dt:
      case Name::dd:
      case Name::center:
      case Name::address:
        lines = 1;
        break;
      case Name::td:
      case Name::th:
        addBlank();
        break;
      default:
        break;
    }
    if (lines > 0) breakLine(lines);
    if (item.name == Name::blockquote) ++quotes;
    if (item.name == Name::pre) ++inPre;
    if (item.name == Name::li) {
      startLine();
      body.text += "• ";
    }
    const size_t before = body.text.size();
    for (web::NodeId child = item.firstChild; child != web::noNode; child = document[child].next) walk(child, depth + 1);
    if (item.name == Name::a) {
      const std::string address = trimmed(document.attributeOr(node, Name::href));
      if (startsWith(address, "http://") || startsWith(address, "https://")) addLink(body, before < body.text.size() ? trimmed(std::string_view(body.text).substr(before)) : "", address);
    }
    if (item.name == Name::blockquote) --quotes;
    if (item.name == Name::pre) --inPre;
    if (lines > 0) breakLine(lines);
  }

  const web::Document& document;
  Body& body;
  int quotes = 0, inPre = 0;
};

Address firstOf(const std::vector<Address>& addresses) { return addresses.empty() ? Address{} : addresses.front(); }

void addOnce(std::vector<Address>& list, const Address& address, const std::vector<Address>& others, const Address& self) {
  if (address == self || std::find(list.begin(), list.end(), address) != list.end() || std::find(others.begin(), others.end(), address) != others.end()) return;
  list.push_back(address);
}

std::string listOf(const std::vector<Address>& addresses) {
  std::string text;
  for (const Address& address : addresses) text += (text.empty() ? "" : ",\r\n ") + formatAddress(address);
  return text;
}

std::string withoutPrefix(std::string subject, std::initializer_list<std::string_view> prefixes) {
  for (bool isChanged = true; isChanged;) {
    isChanged = false;
    for (const std::string_view prefix : prefixes) {
      if (!startsWith(subject, prefix)) continue;
      subject = trimmed(std::string_view(subject).substr(prefix.size()));
      isChanged = true;
    }
  }
  return subject;
}

bool isPlainName(const std::string& name) {
  return std::all_of(name.begin(), name.end(), [](char letter) { return static_cast<uint8_t>(letter) >= 32 && static_cast<uint8_t>(letter) < 127 && letter != '"' && letter != '\\'; });
}

// Other letters than the English ones have to be written in one way in this header and in another one in that.
std::string fileNameParameter(const std::string& name) {
  static constexpr const char* digits = "0123456789ABCDEF";
  if (isPlainName(name)) return ";\r\n filename=\"" + name + "\"";
  std::string coded;
  for (const char letter : name) {
    const auto byte = static_cast<uint8_t>(letter);
    const bool isSimple = byte < 128 && (std::isalnum(byte) || letter == '.' || letter == '-' || letter == '_');
    coded += isSimple ? std::string(1, letter) : std::string{'%', digits[byte >> 4], digits[byte & 15]};
  }
  return ";\r\n filename*=utf-8''" + coded;
}

std::string nameParameter(const std::string& name) { return ";\r\n name=\"" + (isPlainName(name) ? name : encodeHeader(name)) + "\""; }

}  // namespace

std::string mediaTypeOf(std::string_view fileName) {
  const std::string extension = extensionOf(fileName);
  const auto found = std::find_if(std::begin(mediaTypes), std::end(mediaTypes), [&](const MediaType& item) { return item.extension == extension; });
  return found == std::end(mediaTypes) ? "application/octet-stream" : std::string(found->type);
}

std::string safeFileName(std::string_view name, const std::string& otherwise) {
  const std::string safe = web::safeFileName(name);
  return safe.empty() ? otherwise : safe;
}

std::string Part::fileName() const {
  std::string ending;
  for (const MediaType& item : mediaTypes) {
    if (item.type == type) ending = "." + std::string(item.extension);
  }
  if (type == "image/jpeg") ending = ".jpg";
  if (type == "text/plain") ending = ".txt";
  if (type == "text/html") ending = ".html";
  return safeFileName(name, "Attachment" + ending);
}

std::vector<const Part*> Message::attachments() const {
  std::vector<const Part*> result;
  for (const Part& part : parts) {
    if (part.isAttachment) result.push_back(&part);
  }
  return result;
}

const Part* Message::textPart() const {
  const Part* formatted = nullptr;
  for (const Part& part : parts) {
    if (part.isAttachment) continue;
    if (part.type == "text/plain") return &part;
    if (part.type == "text/html" && !formatted) formatted = &part;
  }
  return formatted;
}

// ---- Reading ----

Summary summaryFrom(const Headers& headers) {
  Summary summary;
  summary.from = firstOf(parseAddresses(headers.get("from")));
  if (summary.from.address.empty()) summary.from.name = headers.text("from");
  summary.to = parseAddresses(headers.get("to"));
  summary.subject = headers.text("subject");
  summary.dateUtc = parseDate(headers.get("date"));
  summary.hasAttachments = mainValue(headers.get("content-type")) == "multipart/mixed";
  return summary;
}

void fillFromHeaders(Message& message, const Headers& headers) {
  const Summary known = message.summary;
  message.summary = summaryFrom(headers);
  message.summary.uid = known.uid;
  message.summary.size = known.size;
  message.summary.isSeen = known.isSeen;
  message.summary.isFlagged = known.isFlagged;
  message.summary.isAnswered = known.isAnswered;
  if (message.summary.dateUtc == 0) message.summary.dateUtc = known.dateUtc;
  message.replyTo = parseAddresses(headers.get("reply-to"));
  message.cc = parseAddresses(headers.get("cc"));
  message.messageId = trimmed(headers.get("message-id"));
  message.references = trimmed(headers.get("references"));
  if (message.references.empty()) message.references = trimmed(headers.get("in-reply-to"));
}

Body plainBody(std::string_view text, bool isFlowed) {
  Body body;
  body.text = joinLines(text, isFlowed);
  findLinks(body);
  return body;
}

Body formattedBody(std::string_view html) {
  Body body;
  body.wasFormatted = true;
  web::Document document;
  web::ParserLimits limits;
  limits.mostNodes = 20000;
  web::HtmlParser parser(document, limits);
  parser.feed(html);
  parser.finish();
  Reader(document, body).read(document.body() != web::noNode ? document.body() : document.root());
  body.text.erase(0, std::min(body.text.find_first_not_of(" \n"), body.text.size()));
  return body;
}

Body bodyFrom(const Part& part, std::string_view travelled, bool isCut) {
  const std::string text = readableText(BodyDecoder(part.encoding).decode(travelled, true), part.charset);
  Body body = part.type == "text/html" ? formattedBody(text) : plainBody(text, false);
  body.isCut = isCut;
  return body;
}

// ---- Finding parts ----

void PartFinder::beginPart(const std::string& name) {
  section = name;
  headers.clear();
  isInHeaders = true;
  isInPart = true;
}

void PartFinder::readHeaders(uint32_t bodyStart) {
  isInHeaders = false;
  if (isFirst) firstHeaders = headers;
  isFirst = false;
  const Headers fields(headers);
  headers.clear();
  std::string type = mainValue(fields.get("content-type"));
  if (type.empty()) type = "text/plain";
  if (type.starts_with("multipart/")) {
    const std::string boundary = parameter(fields.get("content-type"), "boundary");
    if (!boundary.empty() && containers.size() < deepest) {
      containers.push_back({boundary, section, 0});
      isInPart = false;
      return;
    }
    type = "text/plain";
  }
  if (found.size() >= mostParts) {
    isInPart = false;
    return;
  }
  Part part;
  part.section = section.empty() ? "1" : section;
  part.type = type;
  part.charset = parameter(fields.get("content-type"), "charset");
  part.name = parameter(fields.get("content-disposition"), "filename");
  if (part.name.empty()) part.name = parameter(fields.get("content-type"), "name");
  part.encoding = encodingFrom(fields.get("content-transfer-encoding"));
  part.isAttachment = mainValue(fields.get("content-disposition")) == "attachment" || !type.starts_with("text/") || !part.name.empty();
  part.offset = bodyStart;
  found.push_back(std::move(part));
}

void PartFinder::endPart(uint32_t at) {
  if (isInPart && !isInHeaders && !found.empty()) found.back().size = at > found.back().offset ? at - found.back().offset : 0;
  isInPart = false;
}

void PartFinder::takeLine(std::string_view raw, uint32_t start) {
  std::string_view line = raw;
  while (!line.empty() && (line.back() == '\n' || line.back() == '\r')) line.remove_suffix(1);
  if (line.starts_with("--") && !containers.empty()) {
    for (size_t index = containers.size(); index-- > 0;) {
      const std::string_view rest = line.substr(2);
      if (!rest.starts_with(containers[index].boundary)) continue;
      const std::string_view after = rest.substr(containers[index].boundary.size());
      const bool isEnd = after.starts_with("--");
      if (!isEnd && !trimmed(after).empty()) continue;
      endPart(start >= 2 ? start - 2 : 0);  // The line break before the boundary belongs to it.
      containers.resize(index + 1);
      if (isEnd) {
        containers.pop_back();
      } else {
        Container& container = containers.back();
        const std::string number = std::to_string(++container.children);
        beginPart(container.section.empty() ? number : container.section + "." + number);
      }
      return;
    }
  }
  if (!isInPart || !isInHeaders) return;
  if (line.empty()) return readHeaders(start + static_cast<uint32_t>(raw.size()));
  if (headers.size() + raw.size() < largestHeaders) headers += raw;
}

void PartFinder::feed(std::string_view piece) {
  if (isFirst && !isInPart) beginPart("");
  pending += piece;
  size_t at = 0;
  for (;;) {
    const size_t end = pending.find('\n', at);
    if (end == std::string::npos) break;
    const std::string_view line = std::string_view(pending).substr(at, end + 1 - at);
    if (!isLongLine) takeLine(line, position + static_cast<uint32_t>(at));
    isLongLine = false;
    at = end + 1;
  }
  pending.erase(0, at);
  position += static_cast<uint32_t>(at);
  if (pending.size() > longestKeptLine && !(isInPart && isInHeaders)) {
    isLongLine = true;
    position += static_cast<uint32_t>(pending.size());
    pending.clear();
  }
}

void PartFinder::finish() {
  if (isFirst && !isInPart) beginPart("");
  if (!pending.empty() && !isLongLine) takeLine(pending, position);
  const uint32_t end = position + static_cast<uint32_t>(pending.size());
  if (isInPart && isInHeaders) readHeaders(end);
  endPart(end);
}

// ---- Writing ----

uint64_t Outgoing::travellingBytes() const {
  uint64_t total = 2000 + text.size() * 5 / 4;
  for (const Attachment& item : attachments) total += item.isWholeFile() ? static_cast<uint64_t>(item.bytes) * 78 / 57 : item.part.size;
  return total;
}

bool write(const Outgoing& mail, const Address& sender, int64_t utcSeconds, const std::string& unique, const PartReader& readPart, const Sink& sink) {
  const std::string domain = sender.address.substr(sender.address.rfind('@') + 1), boundary = "=_" + unique;
  std::string head = "From: " + formatAddress(sender) + "\r\n";
  if (!mail.to.empty()) head += "To: " + listOf(mail.to) + "\r\n";
  if (!mail.cc.empty()) head += "Cc: " + listOf(mail.cc) + "\r\n";
  if (mail.to.empty() && mail.cc.empty()) head += "To: undisclosed-recipients:;\r\n";
  head += "Subject: " + encodeHeader(mail.subject) + "\r\nDate: " + formatDate(utcSeconds) + "\r\nMessage-ID: <" + unique + "@" + domain + ">\r\n";
  if (!mail.inReplyTo.empty()) head += "In-Reply-To: " + trimmed(mail.inReplyTo) + "\r\n";
  if (!mail.references.empty()) {
    // Of a long conversation, the beginning and the end are what programs go by.
    std::vector<std::string> names;
    for (size_t at = 0; at < mail.references.size();) {
      const size_t start = mail.references.find('<', at), end = start == std::string::npos ? start : mail.references.find('>', start);
      if (end == std::string::npos) break;
      names.push_back(mail.references.substr(start, end + 1 - start));
      at = end + 1;
    }
    if (names.size() > 12) names.erase(names.begin() + 1, names.end() - 11);
    for (const std::string& name : names) head += (&name == &names.front() ? "References: " : "\r\n ") + name;
    if (!names.empty()) head += "\r\n";
  }
  head += "MIME-Version: 1.0\r\n";
  const std::string textHead = "Content-Type: text/plain; charset=utf-8\r\nContent-Transfer-Encoding: quoted-printable\r\n\r\n";
  if (mail.attachments.empty()) return sink(head + textHead) && sink(encodeQuotedPrintable(mail.text) + "\r\n");

  if (!sink(head + "Content-Type: multipart/mixed; boundary=\"" + boundary + "\"\r\n\r\n--" + boundary + "\r\n" + textHead) || !sink(encodeQuotedPrintable(mail.text) + "\r\n")) return false;
  for (const Outgoing::Attachment& item : mail.attachments) {
    const std::string name = item.name.empty() ? item.part.fileName() : item.name;
    const bool isFile = item.isWholeFile();
    const std::string type = isFile || item.part.type.empty() ? mediaTypeOf(name) : item.part.type;
    std::string partHead = "--" + boundary + "\r\nContent-Type: " + type;
    if (!isFile && !item.part.charset.empty()) partHead += "; charset=\"" + item.part.charset + "\"";
    partHead += nameParameter(name);
    // A forwarded part keeps its packing. A message inside a message must not be packed at all.
    partHead += std::string("\r\nContent-Transfer-Encoding: ") + (isFile && type != "message/rfc822" ? "base64" : isFile ? "8bit" : nameOf(item.part.encoding));
    partHead += "\r\nContent-Disposition: attachment" + fileNameParameter(name) + "\r\n\r\n";
    if (!sink(partHead)) return false;
    if (!isFile || type == "message/rfc822") {
      if (!readPart(item, sink) || !sink("\r\n")) return false;
      continue;
    }
    std::string waiting;
    const auto pack = [&](std::string_view piece) {
      waiting += piece;
      std::string lines;
      size_t at = 0;
      for (; waiting.size() - at >= fileLineBytes; at += fileLineBytes) lines += encodeBase64(std::string_view(waiting).substr(at, fileLineBytes)) + "\r\n";
      waiting.erase(0, at);
      return lines.empty() || sink(lines);
    };
    if (!readPart(item, pack)) return false;
    if (!waiting.empty() && !sink(encodeBase64(waiting) + "\r\n")) return false;
  }
  return sink("--" + boundary + "--\r\n");
}

Outgoing answerTo(const Message& message, const std::string& folder, Answer kind, const Address& self, const std::string& whenText, const std::string& signature) {
  Outgoing mail;
  const Summary& original = message.summary;
  const std::string ending = signature.empty() ? "" : "\n\n-- \n" + signature;
  if (kind == Answer::Forward) {
    mail.subject = "Fwd: " + withoutPrefix(original.subject, {"fwd:", "fw:", "wg:", "tr:"});
    mail.text = "\n" + ending + "\n\n---------- Forwarded message ----------\nFrom: " + (original.from.name.empty() ? original.from.address : original.from.name + " <" + original.from.address + ">") +
                "\nDate: " + whenText + "\nSubject: " + original.subject + "\n";
    if (!original.to.empty()) {
      mail.text += "To: ";
      for (size_t index = 0; index < original.to.size() && index < 10; ++index) mail.text += (index > 0 ? ", " : "") + original.to[index].address;
      mail.text += "\n";
    }
    mail.text += "\n" + message.body.text.substr(0, longestQuote);
    for (const Part* part : message.attachments()) {
      Outgoing::Attachment item;
      item.folder = folder;
      item.uid = original.uid;
      item.part = *part;
      item.bytes = part->unpackedSize();
      item.name = part->fileName();
      mail.attachments.push_back(std::move(item));
    }
    return mail;
  }
  const std::vector<Address>& answered = message.replyTo.empty() ? std::vector<Address>{original.from} : message.replyTo;
  // An answer to one's own message goes to those it was for.
  const bool isOwn = original.from == self && message.replyTo.empty();
  for (const Address& address : isOwn ? original.to : answered) {
    if (!address.address.empty() && (isOwn || !(address == self) || answered.size() == 1)) mail.to.push_back(address);
  }
  if (kind == Answer::Everyone) {
    if (!isOwn) {
      for (const Address& address : original.to) addOnce(mail.cc, address, mail.to, self);
    }
    for (const Address& address : message.cc) addOnce(mail.cc, address, mail.to, self);
  }
  mail.subject = "Re: " + withoutPrefix(original.subject, {"re:", "aw:", "sv:", "antw:"});
  mail.inReplyTo = message.messageId;
  mail.references = message.references + (message.references.empty() ? "" : " ") + message.messageId;
  mail.answeredFolder = folder;
  mail.answeredUid = original.uid;
  mail.text = "\n" + ending + "\n\nOn " + whenText + ", " + original.from.shown() + " wrote:\n";
  const std::string_view quoted = std::string_view(message.body.text).substr(0, longestQuote);
  for (size_t start = 0; start <= quoted.size();) {
    const size_t end = std::min(quoted.find('\n', start), quoted.size());
    const std::string_view line = quoted.substr(start, end - start);
    mail.text += line.empty() ? ">\n" : line.front() == '>' ? ">" + std::string(line) + "\n" : "> " + std::string(line) + "\n";
    start = end + 1;
  }
  return mail;
}

}  // namespace cyborg::mail
