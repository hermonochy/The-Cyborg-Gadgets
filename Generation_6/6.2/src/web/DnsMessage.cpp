#include "DnsMessage.h"

#include <algorithm>
#include <cctype>

namespace cyborg::web {

namespace {

constexpr size_t headerBytes = 12, longestName = 253, longestLabel = 63;
constexpr size_t roundSize = 128;
constexpr uint16_t addressType = 1, optionsType = 41, internetClass = 1, paddingOption = 12;
constexpr uint32_t longestMemory = 3600;

void add16(std::string& text, size_t value) { text += {static_cast<char>(value >> 8), static_cast<char>(value)}; }

struct Reader {
  std::string_view bytes;
  size_t at = 0;
  bool isDamaged = false;

  uint32_t number(int count) {
    if (at + static_cast<size_t>(count) > bytes.size()) return isDamaged = true, 0;
    uint32_t value = 0;
    while (count-- > 0) value = value << 8 | static_cast<uint8_t>(bytes[at++]);
    return value;
  }

  // Names may point back to an earlier place in the message, where they go on.
  std::string name() {
    std::string text;
    size_t place = at;
    bool hasJumped = false;
    for (int steps = 0; steps < 128; ++steps) {
      if (place >= bytes.size()) break;
      const auto length = static_cast<uint8_t>(bytes[place]);
      if (length == 0) {
        if (!hasJumped) at = place + 1;
        return text;
      }
      if ((length & 0xC0) == 0xC0) {
        if (place + 1 >= bytes.size()) break;
        if (!hasJumped) at = place + 2;
        hasJumped = true;
        place = static_cast<size_t>(length & 0x3F) << 8 | static_cast<uint8_t>(bytes[place + 1]);
        continue;
      }
      if (length > longestLabel || place + 1 + length > bytes.size() || text.size() + length > longestName) break;
      if (!text.empty()) text += '.';
      for (size_t index = place + 1; index <= place + length; ++index) text += static_cast<char>(std::tolower(static_cast<uint8_t>(bytes[index])));
      place += 1 + length;
    }
    isDamaged = true;
    return "";
  }
};

std::string normal(std::string_view name) {
  if (!name.empty() && name.back() == '.') name.remove_suffix(1);
  std::string text(name);
  std::transform(text.begin(), text.end(), text.begin(), [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
  return text;
}

}  // namespace

std::string dnsQuestion(std::string_view asked, uint16_t number) {
  const std::string name = normal(asked);
  if (name.empty() || name.size() > longestName) return "";
  std::string message;
  add16(message, number);
  add16(message, 0x0100);  // Look further if need be.
  add16(message, 1);
  add16(message, 0);
  add16(message, 0);
  add16(message, 1);
  for (size_t start = 0; start <= name.size();) {
    const size_t end = std::min(name.find('.', start), name.size()), length = end - start;
    if (length == 0 || length > longestLabel) return "";
    message += static_cast<char>(length);
    message.append(name, start, length);
    start = end + 1;
  }
  message += '\0';
  add16(message, addressType);
  add16(message, internetClass);
  message += '\0';
  add16(message, optionsType);
  add16(message, 4096);
  add16(message, 0);
  add16(message, 0);
  const size_t before = message.size() + 2 + 4, padding = (roundSize - before % roundSize) % roundSize;
  add16(message, padding + 4);
  add16(message, paddingOption);
  add16(message, padding);
  message.append(padding, '\0');
  std::string sent;
  add16(sent, message.size());
  return sent + message;
}

DnsAnswer readDnsAnswer(std::string_view message, std::string_view asked, uint16_t number) {
  DnsAnswer answer;
  Reader reader{message};
  const uint32_t given = reader.number(2), flags = reader.number(2), questions = reader.number(2), answers = reader.number(2);
  reader.number(4);
  if (reader.isDamaged || given != number || (flags & 0x8000) == 0 || questions != 1) return answer;
  std::string wanted = reader.name();
  const uint32_t type = reader.number(2);
  reader.number(2);
  if (reader.isDamaged || wanted != normal(asked) || type != addressType) return answer;
  const uint32_t code = flags & 15;
  if (code == 3) return answer.kind = DnsAnswer::Kind::NoSuchName, answer;
  if (code != 0) return answer.kind = DnsAnswer::Kind::Refused, answer;
  uint32_t shortest = longestMemory;
  for (uint32_t index = 0; index < answers; ++index) {
    const std::string owner = reader.name();
    const uint32_t kind = reader.number(2);
    reader.number(2);
    const uint32_t seconds = reader.number(4), length = reader.number(2);
    if (reader.isDamaged || reader.at + length > message.size()) return answer;
    const size_t end = reader.at + length;
    shortest = std::min(shortest, seconds);
    if (kind == addressType && length == 4 && owner == wanted) {
      answer.kind = DnsAnswer::Kind::Found;
      for (int part = 0; part < 4; ++part) answer.address |= static_cast<uint32_t>(static_cast<uint8_t>(message[reader.at + static_cast<size_t>(part)])) << (8 * part);
      answer.seconds = shortest;
      return answer;
    }
    if (kind == 5 && owner == wanted) {  // The name is another name for this one.
      wanted = reader.name();
      if (reader.isDamaged) return answer;
    }
    reader.at = end;
  }
  answer.kind = DnsAnswer::Kind::NoSuchName;  // It exists, but not with an address of this kind.
  return answer;
}

bool isLocalName(std::string_view asked) {
  const std::string name = normal(asked);
  if (name.find('.') == std::string::npos) return true;
  for (const std::string_view ending : {".local", ".lan", ".home", ".internal", ".localdomain", ".home.arpa", ".fritz.box", ".intranet", ".corp"}) {
    if (name.size() > ending.size() && std::string_view(name).substr(name.size() - ending.size()) == ending) return true;
  }
  return false;
}

}  // namespace cyborg::web
