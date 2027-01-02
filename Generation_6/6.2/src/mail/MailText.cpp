#include "MailText.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <cstdlib>

#include "../core/CivilTime.h"
#include "../web/TextDecoder.h"

namespace cyborg::mail {

namespace {

constexpr const char* base64Letters = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
constexpr size_t longestLine = 76, longestWord = 45;  // In bytes that a header word stands for.
constexpr size_t mostAddresses = 200;

int base64Value(char letter) {
  if (letter >= 'A' && letter <= 'Z') return letter - 'A';
  if (letter >= 'a' && letter <= 'z') return letter - 'a' + 26;
  if (letter >= '0' && letter <= '9') return letter - '0' + 52;
  return letter == '+' ? 62 : letter == '/' ? 63 : -1;
}

int hexValue(char letter) {
  if (letter >= '0' && letter <= '9') return letter - '0';
  const char lower = static_cast<char>(letter | 0x20);
  return lower >= 'a' && lower <= 'f' ? lower - 'a' + 10 : -1;
}

char lower(char letter) { return letter >= 'A' && letter <= 'Z' ? static_cast<char>(letter + 32) : letter; }
bool isBlank(char letter) { return letter == ' ' || letter == '\t' || letter == '\r' || letter == '\n'; }

std::string lowerCase(std::string_view text) {
  std::string result(text);
  std::transform(result.begin(), result.end(), result.begin(), lower);
  return result;
}

void addCodePoint(std::string& text, uint32_t code) {
  if (code < 0x80) {
    text += static_cast<char>(code);
  } else if (code < 0x800) {
    text += {static_cast<char>(0xC0 | code >> 6), static_cast<char>(0x80 | (code & 63))};
  } else if (code < 0x10000) {
    text += {static_cast<char>(0xE0 | code >> 12), static_cast<char>(0x80 | (code >> 6 & 63)), static_cast<char>(0x80 | (code & 63))};
  } else {
    text += {static_cast<char>(0xF0 | code >> 18), static_cast<char>(0x80 | (code >> 12 & 63)), static_cast<char>(0x80 | (code >> 6 & 63)), static_cast<char>(0x80 | (code & 63))};
  }
}

uint32_t nextCodePoint(std::string_view text, size_t& at) {
  const auto first = static_cast<uint8_t>(text[at++]);
  const int more = first >= 0xF0 ? 3 : first >= 0xE0 ? 2 : first >= 0xC0 ? 1 : 0;
  uint32_t code = more == 0 ? first : first & (0x3F >> more);
  for (int index = 0; index < more && at < text.size() && (static_cast<uint8_t>(text[at]) & 0xC0) == 0x80; ++index) code = code << 6 | (static_cast<uint8_t>(text[at++]) & 0x3F);
  return code;
}

}  // namespace

bool isSameText(std::string_view a, std::string_view b) {
  return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) { return lower(x) == lower(y); });
}

std::string trimmed(std::string_view text) {
  while (!text.empty() && isBlank(text.front())) text.remove_prefix(1);
  while (!text.empty() && isBlank(text.back())) text.remove_suffix(1);
  return std::string(text);
}

// ---- Bodies ----

Encoding encodingFrom(std::string_view name) {
  const std::string wanted = trimmed(name);
  return isSameText(wanted, "base64") ? Encoding::Base64 : isSameText(wanted, "quoted-printable") ? Encoding::QuotedPrintable : Encoding::Plain;
}

const char* nameOf(Encoding encoding) { return encoding == Encoding::Base64 ? "base64" : encoding == Encoding::QuotedPrintable ? "quoted-printable" : "8bit"; }

std::string BodyDecoder::decode(std::string_view piece, bool isLast) {
  switch (encoding) {
    case Encoding::Base64:
      return fromBase64(piece);
    case Encoding::QuotedPrintable:
      return fromQuotedPrintable(piece, isLast);
    case Encoding::Plain:
      break;
  }
  return std::string(piece);
}

std::string BodyDecoder::fromBase64(std::string_view piece) {
  std::string result;
  result.reserve(piece.size() * 3 / 4 + 3);
  for (const char letter : piece) {
    if (hasEnded) break;
    if (letter == '=') hasEnded = true;
    const int value = base64Value(letter);
    if (value < 0) continue;
    bits = bits << 6 | static_cast<uint32_t>(value);
    bitCount += 6;
    if (bitCount < 8) continue;
    bitCount -= 8;
    result += static_cast<char>(bits >> bitCount & 0xFF);
  }
  return result;
}

std::string BodyDecoder::fromQuotedPrintable(std::string_view piece, bool isLast) {
  std::string source = std::move(held);
  held.clear();
  source += piece;
  std::string result;
  result.reserve(source.size());
  for (size_t at = 0; at < source.size(); ++at) {
    if (source[at] != '=') {
      result += source[at];
      continue;
    }
    if (!isLast && source.size() - at < 3) {
      held = source.substr(at);
      break;
    }
    const int high = at + 1 < source.size() ? hexValue(source[at + 1]) : -1, low = at + 2 < source.size() ? hexValue(source[at + 2]) : -1;
    if (high >= 0 && low >= 0) {
      result += static_cast<char>(high << 4 | low);
      at += 2;
      continue;
    }
    // A line that goes on in the next one. Some senders leave blanks behind the sign.
    size_t end = at + 1;
    while (end < source.size() && (source[end] == ' ' || source[end] == '\t')) ++end;
    if (end < source.size() && source[end] == '\r') ++end;
    if (end == source.size() && !isLast && end - at < longestLine) {
      held = source.substr(at);
      break;
    }
    if (end < source.size() && source[end] == '\n') {
      at = end;
    } else if (end < source.size()) {
      result += '=';
    }
  }
  return result;
}

std::string encodeBase64(std::string_view data) {
  std::string result;
  result.reserve((data.size() + 2) / 3 * 4);
  for (size_t at = 0; at < data.size(); at += 3) {
    uint32_t value = 0;
    const size_t count = std::min<size_t>(3, data.size() - at);
    for (size_t index = 0; index < 3; ++index) value = value << 8 | (index < count ? static_cast<uint8_t>(data[at + index]) : 0);
    for (size_t index = 0; index < 4; ++index) result += index <= count ? base64Letters[value >> (18 - 6 * index) & 63] : '=';
  }
  return result;
}

std::string decodeBase64(std::string_view text) { return BodyDecoder(Encoding::Base64).decode(text, true); }

std::string encodeQuotedPrintable(std::string_view text) {
  static constexpr const char* digits = "0123456789ABCDEF";
  std::string result;
  size_t lineLength = 0;
  for (size_t at = 0; at < text.size(); ++at) {
    const auto byte = static_cast<uint8_t>(text[at]);
    if (byte == '\r') continue;
    if (byte == '\n') {
      result += "\r\n";
      lineLength = 0;
      continue;
    }
    const bool endsLine = at + 1 == text.size() || text[at + 1] == '\n' || text[at + 1] == '\r';
    const bool isPlain = (byte > 32 && byte < 127 && byte != '=') || ((byte == ' ' || byte == '\t') && !endsLine);
    if (lineLength + (isPlain ? 1 : 3) > longestLine - 1) {
      result += "=\r\n";
      lineLength = 0;
    }
    if (isPlain) {
      result += static_cast<char>(byte);
      ++lineLength;
    } else {
      result += {'=', digits[byte >> 4], digits[byte & 15]};
      lineLength += 3;
    }
  }
  return result;
}

std::string readableText(std::string_view bytes, std::string_view charset) {
  web::TextDecoder decoder;
  const web::TextDecoder::Encoding known = web::TextDecoder::encodingFrom(charset);
  if (known != web::TextDecoder::Encoding::Unknown && known != web::TextDecoder::Encoding::Unsupported && !isSameText(charset, "us-ascii")) decoder.setEncoding(known);
  const std::string decoded = decoder.decode(bytes, true);
  std::string text;
  text.reserve(decoded.size());
  for (const char letter : decoded) {
    const auto byte = static_cast<uint8_t>(letter);
    if (byte >= 32 ? byte != 127 : letter == '\n' || letter == '\t') text += letter;
  }
  return text;
}

// ---- Headers ----

bool Address::operator==(const Address& other) const { return isSameText(address, other.address); }

std::string decodeHeader(std::string_view value) {
  std::string result, bytes, charset;
  const auto flush = [&] {
    if (!bytes.empty()) result += readableText(bytes, charset);
    bytes.clear();
  };
  bool wasEncoded = false;
  for (size_t at = 0; at < value.size();) {
    if (value.compare(at, 2, "=?") == 0) {
      const size_t first = value.find('?', at + 2);
      const size_t second = first == std::string_view::npos ? first : value.find('?', first + 1);
      const size_t end = second == std::string_view::npos ? second : value.find("?=", second + 1);
      if (end != std::string_view::npos && second == first + 2) {
        std::string_view name = value.substr(at + 2, first - at - 2);
        name = name.substr(0, name.find('*'));  // A language may follow.
        if (!isSameText(name, charset)) flush();
        charset = name;
        const std::string_view content = value.substr(second + 1, end - second - 1);
        if (lower(value[first + 1]) == 'b') {
          bytes += decodeBase64(content);
        } else {
          std::string quoted(content);
          std::replace(quoted.begin(), quoted.end(), '_', ' ');
          bytes += BodyDecoder(Encoding::QuotedPrintable).decode(quoted, true);
        }
        at = end + 2;
        wasEncoded = true;
        continue;
      }
    }
    if (isBlank(value[at])) {
      size_t next = at;
      while (next < value.size() && isBlank(value[next])) ++next;
      // Blanks between two encoded words belong to the packing.
      if (!(wasEncoded && value.compare(next, 2, "=?") == 0)) {
        flush();
        result += ' ';
      }
      at = next;
      continue;
    }
    flush();
    wasEncoded = false;
    const size_t start = at;
    while (at < value.size() && !isBlank(value[at]) && (at == start || value.compare(at, 2, "=?") != 0)) ++at;
    result += readableText(value.substr(start, at - start), "");
  }
  flush();
  return trimmed(result);
}

std::string encodeHeader(std::string_view text) {
  std::string clean(text);
  std::replace_if(clean.begin(), clean.end(), [](char letter) { return static_cast<uint8_t>(letter) < 32 || letter == 127; }, ' ');  // A line break would start a header of its own.
  const bool isPlain = std::all_of(clean.begin(), clean.end(), [](char letter) { return static_cast<uint8_t>(letter) < 127; }) && clean.find("=?") == std::string::npos;
  if (isPlain) {
    std::string result;
    size_t lineLength = 12;
    for (size_t at = 0; at < clean.size();) {
      const size_t end = std::min(clean.find(' ', at + 1), clean.size());
      if (lineLength + (end - at) > longestLine && clean[at] == ' ' && at + 1 < clean.size()) {
        result += "\r\n";
        lineLength = 0;
      }
      result.append(clean, at, end - at);
      lineLength += end - at;
      at = end;
    }
    return result;
  }
  std::string result;
  for (size_t at = 0; at < clean.size();) {
    size_t end = std::min(at + longestWord, clean.size());
    while (end < clean.size() && end > at + 1 && (static_cast<uint8_t>(clean[end]) & 0xC0) == 0x80) --end;  // Never inside a letter.
    if (!result.empty()) result += "\r\n ";
    result += "=?utf-8?B?" + encodeBase64(std::string_view(clean).substr(at, end - at)) + "?=";
    at = end;
  }
  return result;
}

bool isMailAddress(std::string_view text) {
  const size_t at = text.rfind('@');
  if (at == std::string_view::npos || at == 0 || at + 1 >= text.size() || text.size() > 254) return false;
  const std::string_view host = text.substr(at + 1);
  if (host.find('.') == std::string_view::npos || host.front() == '.' || host.back() == '.' || host.find("..") != std::string_view::npos) return false;
  const auto isAllowed = [](char letter) {
    const auto byte = static_cast<uint8_t>(letter);
    return byte > 32 && byte != 127 && std::string_view("<>()[],;:\\\"").find(letter) == std::string_view::npos;
  };
  return std::all_of(text.begin(), text.end(), isAllowed) && text.substr(0, at).find('@') == std::string_view::npos;
}

std::vector<Address> parseAddresses(std::string_view value) {
  std::vector<Address> result;
  std::string words, angle;
  bool isQuoted = false, isInAngle = false;
  int comments = 0;
  const auto finish = [&] {
    Address address;
    if (!angle.empty()) {
      address.address = trimmed(angle);
      address.name = decodeHeader(words);
    } else {
      address.address = trimmed(words);
    }
    if (isMailAddress(address.address) && result.size() < mostAddresses) {
      if (isSameText(address.name, address.address)) address.name.clear();
      result.push_back(std::move(address));
    }
    words.clear();
    angle.clear();
    isInAngle = false;
  };
  for (size_t at = 0; at < value.size(); ++at) {
    const char letter = value[at];
    if (isQuoted) {
      if (letter == '\\' && at + 1 < value.size()) {
        words += value[++at];
      } else if (letter == '"') {
        isQuoted = false;
      } else {
        words += letter;
      }
    } else if (letter == '(') {
      ++comments;
    } else if (comments > 0) {
      if (letter == ')') --comments;
    } else if (letter == '"') {
      isQuoted = true;
    } else if (letter == '<') {
      isInAngle = true;
      angle.clear();
    } else if (letter == '>') {
      isInAngle = false;
    } else if (letter == ',' || letter == ';') {
      finish();
    } else if (letter == ':' && !isInAngle && words.find('@') == std::string::npos) {
      words.clear();  // The name of a group.
    } else {
      (isInAngle ? angle : words) += letter;
    }
  }
  finish();
  return result;
}

std::string formatAddress(const Address& address) {
  if (address.name.empty()) return address.address;
  const bool isPlain = std::all_of(address.name.begin(), address.name.end(), [](char letter) { return std::isalnum(static_cast<uint8_t>(letter)) || letter == ' ' || letter == '-' || letter == '\''; });
  const bool isAscii = std::all_of(address.name.begin(), address.name.end(), [](char letter) { return static_cast<uint8_t>(letter) >= 32 && static_cast<uint8_t>(letter) < 127; });
  std::string name;
  if (!isAscii) {
    name = encodeHeader(address.name);
  } else if (isPlain) {
    name = address.name;
  } else {
    name = "\"";
    for (const char letter : address.name) name += letter == '"' || letter == '\\' ? std::string("\\") + letter : std::string(1, letter);
    name += '"';
  }
  return name + " <" + address.address + ">";
}

std::string mainValue(std::string_view header) { return lowerCase(trimmed(header.substr(0, header.find(';')))); }

std::string parameter(std::string_view header, std::string_view name) {
  struct Piece {
    int number;
    bool isPercent;
    std::string value;
  };
  std::vector<Piece> pieces;
  std::string plain;
  for (size_t at = header.find(';'); at != std::string_view::npos && at < header.size();) {
    ++at;
    const size_t equals = header.find('=', at);
    if (equals == std::string_view::npos) break;
    const size_t next = header.find(';', at);
    if (next < equals) {
      at = next;
      continue;
    }
    const std::string key = lowerCase(trimmed(header.substr(at, equals - at)));
    std::string value;
    at = equals + 1;
    while (at < header.size() && isBlank(header[at])) ++at;
    if (at < header.size() && header[at] == '"') {
      for (++at; at < header.size() && header[at] != '"'; ++at) {
        if (header[at] == '\\' && at + 1 < header.size()) ++at;
        value += header[at];
      }
      at = header.find(';', at);
    } else {
      const size_t end = std::min(header.find(';', at), header.size());
      value = trimmed(header.substr(at, end - at));
      at = end;
    }
    if (key == name) plain = value;
    if (key.size() > name.size() && key.compare(0, name.size(), name) == 0 && key[name.size()] == '*') {
      const std::string rest = key.substr(name.size() + 1);
      const bool isPercent = rest.empty() || rest.back() == '*';
      pieces.push_back({rest.empty() ? 0 : std::atoi(rest.c_str()), isPercent, value});
    }
  }
  if (pieces.empty()) return decodeHeader(plain);
  std::sort(pieces.begin(), pieces.end(), [](const Piece& a, const Piece& b) { return a.number < b.number; });
  std::string charset, bytes;
  for (size_t index = 0; index < pieces.size(); ++index) {
    std::string value = pieces[index].value;
    if (index == 0 && pieces[index].isPercent) {
      const size_t first = value.find('\''), second = first == std::string::npos ? first : value.find('\'', first + 1);
      if (second != std::string::npos) {
        charset = value.substr(0, first);
        value = value.substr(second + 1);
      }
    }
    for (size_t at = 0; at < value.size(); ++at) {
      const int high = pieces[index].isPercent && value[at] == '%' && at + 2 < value.size() ? hexValue(value[at + 1]) : -1, low = high >= 0 ? hexValue(value[at + 2]) : -1;
      if (low >= 0) {
        bytes += static_cast<char>(high << 4 | low);
        at += 2;
      } else {
        bytes += value[at];
      }
    }
  }
  return readableText(bytes, charset);
}

int64_t parseDate(std::string_view text) {
  static constexpr const char* months[] = {"jan", "feb", "mar", "apr", "may", "jun", "jul", "aug", "sep", "oct", "nov", "dec"};
  if (const size_t comma = text.find(','); comma != std::string_view::npos) text.remove_prefix(comma + 1);
  std::string plain = trimmed(text);
  std::replace(plain.begin(), plain.end(), '-', ' ');  // IMAP writes 17-Jul-2026 10:20:30 +0200.
  int day = 0, year = 0, hour = 0, minute = 0, second = 0, used = 0;
  char month[4] = "";
  if (std::sscanf(plain.c_str(), "%2d %3s%*[a-zA-Z] %d %d:%d%n", &day, month, &year, &hour, &minute, &used) < 5 && std::sscanf(plain.c_str(), "%2d %3s %d %d:%d%n", &day, month, &year, &hour, &minute, &used) < 5) return 0;
  size_t at = static_cast<size_t>(used);
  if (at < plain.size() && plain[at] == ':') {
    second = std::atoi(plain.c_str() + at + 1);
    ++at;
    while (at < plain.size() && std::isdigit(static_cast<uint8_t>(plain[at]))) ++at;
  }
  int monthNumber = 0;
  for (int index = 0; index < 12; ++index) {
    if (isSameText(month, months[index])) monthNumber = index + 1;
  }
  if (year < 100) year += year < 70 ? 2000 : 1900;
  if (monthNumber == 0 || day < 1 || day > 31 || year < 1970 || year > 2200 || hour > 24 || minute > 59 || hour < 0 || minute < 0) return 0;
  CivilTime time;
  time.year = year;
  time.month = monthNumber;
  time.day = day;
  time.hour = hour;
  time.minute = minute;
  time.second = std::clamp(second, 0, 59);
  int64_t utc = toUnixSeconds(time);
  // The zone: "+0200", or a name that is nearly always GMT. The minus sign was turned into a blank above, so look at the original.
  const size_t zone = text.find_last_of("+-");
  if (zone != std::string_view::npos && zone + 4 < text.size() + 0 && std::isdigit(static_cast<uint8_t>(text[zone + 1])) && text.size() - zone >= 5 && std::isdigit(static_cast<uint8_t>(text[zone + 4]))) {
    const int offset = std::atoi(std::string(text.substr(zone + 1, 4)).c_str());
    const int64_t seconds = (offset / 100 * 60 + offset % 100) * 60;
    if (seconds <= 14 * 3600) utc -= text[zone] == '-' ? -seconds : seconds;
  }
  return std::max<int64_t>(utc, 0);
}

std::string formatDate(int64_t utcSeconds) {
  static constexpr const char* days[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
  static constexpr const char* months[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
  const CivilTime time = fromUnixSeconds(utcSeconds);
  char text[48];
  std::snprintf(text, sizeof(text), "%s, %02d %s %04d %02d:%02d:%02d +0000", days[time.weekday], time.day, months[time.month - 1], time.year, time.hour, time.minute, time.second);
  return text;
}

Headers::Headers(std::string_view block) {
  size_t at = 0;
  while (at < block.size()) {
    const size_t end = std::min(block.find('\n', at), block.size());
    std::string_view line = block.substr(at, end - at);
    at = end + 1;
    if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
    if (line.empty()) break;
    if (isBlank(line.front())) {
      if (!fields.empty()) fields.back().second += " " + trimmed(line);
      continue;
    }
    const size_t colon = line.find(':');
    if (colon == std::string_view::npos) continue;
    fields.emplace_back(lowerCase(trimmed(line.substr(0, colon))), trimmed(line.substr(colon + 1)));
  }
}

std::string Headers::get(std::string_view name) const {
  const auto found = std::find_if(fields.begin(), fields.end(), [name](const auto& field) { return isSameText(field.first, name); });
  return found == fields.end() ? "" : found->second;
}

// ---- Folder names ----

std::string decodeFolderName(std::string_view name) {
  std::string result;
  for (size_t at = 0; at < name.size(); ++at) {
    if (name[at] != '&') {
      result += name[at];
      continue;
    }
    const size_t end = name.find('-', at);
    if (end == std::string_view::npos) return result + std::string(name.substr(at));
    if (end == at + 1) {
      result += '&';
    } else {
      std::string packed(name.substr(at + 1, end - at - 1));
      std::replace(packed.begin(), packed.end(), ',', '/');
      const std::string wide = decodeBase64(packed);
      for (size_t index = 0; index + 1 < wide.size(); index += 2) {
        uint32_t code = static_cast<uint32_t>(static_cast<uint8_t>(wide[index])) << 8 | static_cast<uint8_t>(wide[index + 1]);
        if (code >= 0xD800 && code < 0xDC00 && index + 3 < wide.size()) {
          const uint32_t low = static_cast<uint32_t>(static_cast<uint8_t>(wide[index + 2])) << 8 | static_cast<uint8_t>(wide[index + 3]);
          code = 0x10000 + ((code & 0x3FF) << 10 | (low & 0x3FF));
          index += 2;
        }
        addCodePoint(result, code);
      }
    }
    at = end;
  }
  return result;
}

std::string encodeFolderName(std::string_view name) {
  std::string result, wide;
  const auto flush = [&] {
    if (wide.empty()) return;
    std::string packed = encodeBase64(wide);
    packed.erase(std::min(packed.find('='), packed.size()));
    std::replace(packed.begin(), packed.end(), '/', ',');
    result += "&" + packed + "-";
    wide.clear();
  };
  for (size_t at = 0; at < name.size();) {
    uint32_t code = nextCodePoint(name, at);
    if (code >= 32 && code < 127) {
      flush();
      result += static_cast<char>(code);
      if (code == '&') result += '-';
      continue;
    }
    const auto add = [&wide](uint32_t unit) { wide += {static_cast<char>(unit >> 8), static_cast<char>(unit)}; };
    if (code >= 0x10000) {
      code -= 0x10000;
      add(0xD800 | code >> 10);
      add(0xDC00 | (code & 0x3FF));
    } else {
      add(code);
    }
  }
  flush();
  return result;
}

}  // namespace cyborg::mail
