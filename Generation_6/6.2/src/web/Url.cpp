#include "Url.h"

#include <algorithm>
#include <cctype>

#include "Document.h"

namespace cyborg::web {

namespace {

constexpr size_t longestUrl = 8192;

bool isSchemeCharacter(char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '+' || c == '-' || c == '.'; }

// Characters that may not travel as they are.
std::string escaped(std::string_view text) {
  static constexpr const char* digits = "0123456789ABCDEF";
  std::string result;
  for (const char c : text) {
    const auto byte = static_cast<uint8_t>(c);
    if (byte <= 0x20 || byte >= 0x7F || c == '"' || c == '<' || c == '>' || c == '`' || c == '{' || c == '}' || c == '|' || c == '^' || c == '\\') {
      result += {'%', digits[byte >> 4], digits[byte & 15]};
    } else {
      result += c;
    }
  }
  return result;
}

std::string withoutDots(std::string_view path) {
  std::vector<std::string_view> parts;
  bool endsInFolder = false;
  for (size_t at = 0; at < path.size();) {
    const size_t slash = std::min(path.find('/', at + 1), path.size());
    const std::string_view part = path.substr(at, slash - at);
    at = slash;
    endsInFolder = false;
    if (part == "/." || part == "/%2e") {
      endsInFolder = true;
    } else if (part == "/.." || part == "/%2e%2e") {
      if (!parts.empty()) parts.pop_back();
      endsInFolder = true;
    } else {
      parts.push_back(part);
    }
  }
  std::string result;
  for (const std::string_view part : parts) result.append(part);
  if (endsInFolder || result.empty()) result += '/';
  return result;
}

// RFC 3492. Host names in other scripts travel as "xn--" and this.
std::string punycode(const std::vector<uint32_t>& label) {
  std::string output;
  for (const uint32_t code : label) {
    if (code < 0x80) output += static_cast<char>(code);
  }
  uint32_t handled = static_cast<uint32_t>(output.size());
  const uint32_t basic = handled;
  if (basic > 0) output += '-';
  uint32_t n = 128, delta = 0, bias = 72;
  while (handled < label.size()) {
    uint32_t smallest = UINT32_MAX;
    for (const uint32_t code : label) {
      if (code >= n) smallest = std::min(smallest, code);
    }
    delta += (smallest - n) * (handled + 1);
    n = smallest;
    for (const uint32_t code : label) {
      if (code < n) ++delta;
      if (code != n) continue;
      uint32_t q = delta;
      for (uint32_t k = 36;; k += 36) {
        const uint32_t t = k <= bias ? 1 : k >= bias + 26 ? 26 : k - bias;
        const uint32_t digit = q < t ? q : t + (q - t) % (36 - t);
        output += static_cast<char>(digit < 26 ? 'a' + digit : '0' + digit - 26);
        if (q < t) break;
        q = (q - t) / (36 - t);
      }
      delta = handled == basic ? delta / 700 : delta / 2;
      delta += delta / (handled + 1);
      uint32_t k = 0;
      for (; delta > 455; k += 36) delta /= 35;
      bias = k + 36 * delta / (delta + 38);
      delta = 0;
      ++handled;
    }
    ++delta;
    ++n;
  }
  return output;
}

bool normaliseHost(std::string_view text, std::string& host) {
  host.clear();
  const std::string decoded = percentDecode(text);
  for (size_t at = 0; at <= decoded.size();) {
    const size_t dot = std::min(decoded.find('.', at), decoded.size());
    const std::string_view label = std::string_view(decoded).substr(at, dot - at);
    std::vector<uint32_t> codes;
    bool isPlain = true;
    for (size_t position = 0; position < label.size();) {
      uint32_t code = nextCodePoint(label, position);
      if (code < 0x80) code = static_cast<uint32_t>(std::tolower(static_cast<int>(code)));
      if ((code >= 0xC0 && code <= 0xDE) || (code >= 0x391 && code <= 0x3A9) || (code >= 0x410 && code <= 0x42F)) code += 32;
      if (code >= 0x400 && code <= 0x40F) code += 80;
      isPlain = isPlain && code < 0x80;
      if (code < 0x80 && !std::isalnum(static_cast<int>(code)) && code != '-' && code != '_' && code != ':' && code != '[' && code != ']') return false;
      codes.push_back(code);
    }
    if (isPlain) {
      for (const uint32_t code : codes) host += static_cast<char>(code);
    } else {
      host += "xn--" + punycode(codes);
    }
    if (dot == decoded.size()) break;
    host += '.';
    at = dot + 1;
  }
  return !host.empty() && host.size() < 254;
}

}  // namespace

std::string percentDecode(std::string_view text, bool plusIsSpace) {
  std::string result;
  for (size_t at = 0; at < text.size(); ++at) {
    if (text[at] == '%' && at + 2 < text.size() && std::isxdigit(static_cast<unsigned char>(text[at + 1])) && std::isxdigit(static_cast<unsigned char>(text[at + 2]))) {
      const auto digit = [](char c) { return c <= '9' ? c - '0' : (c | 32) - 'a' + 10; };
      result += static_cast<char>(digit(text[at + 1]) << 4 | digit(text[at + 2]));
      at += 2;
    } else {
      result += plusIsSpace && text[at] == '+' ? ' ' : text[at];
    }
  }
  return result;
}

std::string formEncode(std::string_view text) {
  static constexpr const char* digits = "0123456789ABCDEF";
  std::string result;
  for (const char c : text) {
    const auto byte = static_cast<uint8_t>(c);
    if (std::isalnum(byte) || c == '-' || c == '_' || c == '.' || c == '*') {
      result += c;
    } else if (c == ' ') {
      result += '+';
    } else {
      result += {'%', digits[byte >> 4], digits[byte & 15]};
    }
  }
  return result;
}

std::string encodeForm(const std::vector<std::pair<std::string, std::string>>& fields) {
  std::string result;
  for (const auto& [name, value] : fields) {
    if (!result.empty()) result += '&';
    result += formEncode(name) + '=' + formEncode(value);
  }
  return result;
}

std::string queryValue(const Url& url, std::string_view name) {
  std::string_view query = url.query;
  if (!query.empty()) query.remove_prefix(1);
  while (!query.empty()) {
    const size_t end = std::min(query.find('&'), query.size());
    const std::string_view part = query.substr(0, end);
    const size_t equals = std::min(part.find('='), part.size());
    if (percentDecode(part.substr(0, equals)) == name) return equals < part.size() ? percentDecode(part.substr(equals + 1), true) : "";
    query.remove_prefix(std::min(query.size(), end + 1));
  }
  return "";
}

std::string Url::withoutFragment() const {
  if (!isWeb()) return scheme + ":" + path;
  return origin() + path + query;
}

std::string Url::text() const { return withoutFragment() + fragment; }

std::string Url::origin() const { return scheme + "://" + host + (port ? ":" + std::to_string(port) : ""); }

std::string Url::site() const {
  if (host.empty() || std::isdigit(static_cast<unsigned char>(host.back())) || host.back() == ']') return host;
  // Under most top-level domains one label is registered, under these countries' usual ones two.
  static constexpr const char* secondLevels[] = {"co", "com", "org", "net", "gov", "edu", "ac", "or", "ne", "go", "gob", "nom", "ltd", "plc", "me", "mil", "sch", "nhs", "police"};
  static constexpr const char* sharedHosts[] = {"github.io", "gitlab.io", "blogspot.com", "wordpress.com", "pages.dev", "netlify.app", "vercel.app", "herokuapp.com", "neocities.org", "web.app"};
  size_t start = host.size();
  int labels = 2;
  for (const char* shared : sharedHosts) {
    const std::string_view suffix = shared;
    if (host.size() > suffix.size() && host.compare(host.size() - suffix.size(), suffix.size(), suffix) == 0 && host[host.size() - suffix.size() - 1] == '.') labels = 3;
  }
  const size_t lastDot = host.rfind('.');
  if (lastDot != std::string::npos && host.size() - lastDot == 3 && lastDot > 0) {
    const size_t before = host.rfind('.', lastDot - 1);
    const std::string second = host.substr(before == std::string::npos ? 0 : before + 1, lastDot - (before == std::string::npos ? 0 : before + 1));
    if (before != std::string::npos && std::any_of(std::begin(secondLevels), std::end(secondLevels), [&](const char* item) { return second == item; })) labels = 3;
  }
  for (int label = 0; label < labels; ++label) {
    const size_t dot = start == 0 ? std::string::npos : host.rfind('.', start - 1);
    if (dot == std::string::npos) return host;
    start = dot;
  }
  return host.substr(start + 1);
}

bool parseUrl(std::string_view text, Url& url) {
  text = trimmed(text);
  if (text.empty() || text.size() > longestUrl) return false;
  const size_t colon = text.find(':');
  if (colon == std::string_view::npos || colon == 0 || !std::isalpha(static_cast<unsigned char>(text[0])) ||
      !std::all_of(text.begin(), text.begin() + static_cast<std::ptrdiff_t>(colon), isSchemeCharacter)) {
    return false;
  }
  url = {};
  url.scheme = lowerCase(text.substr(0, colon));
  text.remove_prefix(colon + 1);
  if (!url.isWeb()) {
    url.path = std::string(text);
    return true;
  }
  while (!text.empty() && (text.front() == '/' || text.front() == '\\')) text.remove_prefix(1);
  const size_t hostEnd = std::min(text.find_first_of("/?#\\"), text.size());
  std::string_view authority = text.substr(0, hostEnd);
  text.remove_prefix(hostEnd);
  // Names and passwords in addresses mostly serve to disguise where a link leads.
  const size_t at = authority.rfind('@');
  if (at != std::string_view::npos) authority.remove_prefix(at + 1);
  const size_t portColon = authority.rfind(':');
  if (portColon != std::string_view::npos && authority.find(']', portColon) == std::string_view::npos) {
    int port = 0;
    for (const char c : authority.substr(portColon + 1)) {
      if (!std::isdigit(static_cast<unsigned char>(c)) || port > 65535) return false;
      port = port * 10 + c - '0';
    }
    if (port > 65535) return false;
    url.port = port == (url.isSecure() ? 443 : 80) ? 0 : port;
    authority = authority.substr(0, portColon);
  }
  if (!normaliseHost(authority, url.host)) return false;
  const size_t hash = std::min(text.find('#'), text.size());
  url.fragment = escaped(text.substr(hash));
  text = text.substr(0, hash);
  const size_t question = std::min(text.find('?'), text.size());
  url.query = escaped(text.substr(question));
  std::string path(text.substr(0, question));
  std::replace(path.begin(), path.end(), '\\', '/');
  url.path = withoutDots(escaped(path));
  return true;
}

Url resolveUrl(const Url& base, std::string_view reference) {
  std::string cleaned;  // Line breaks inside addresses are ignored.
  for (const char c : trimmed(reference)) {
    if (c != '\n' && c != '\r' && c != '\t') cleaned += c;
  }
  Url result;
  if (parseUrl(cleaned, result)) return result;
  if (cleaned.size() > longestUrl || !base.isWeb()) return {};
  std::string text;
  if (cleaned.rfind("//", 0) == 0) {
    text = base.scheme + ":" + cleaned;
  } else if (cleaned.empty() || cleaned[0] == '#') {
    result = base;
    result.fragment = escaped(cleaned);
    return result;
  } else if (cleaned[0] == '?') {
    text = base.origin() + base.path + cleaned;
  } else if (cleaned[0] == '/' || cleaned[0] == '\\') {
    text = base.origin() + cleaned;
  } else {
    text = base.origin() + base.path.substr(0, base.path.rfind('/') + 1) + cleaned;
  }
  return parseUrl(text, result) ? result : Url{};
}

bool parseTypedAddress(std::string_view input, Url& url) {
  const std::string text(trimmed(input));
  if (text.empty() || text.find(' ') != std::string::npos) return false;
  if (startsWithIgnoringCase(text, "http://") || startsWithIgnoringCase(text, "https://")) return parseUrl(text, url);
  const std::string host = text.substr(0, text.find_first_of("/?#:"));
  const size_t dot = host.rfind('.');
  const bool isNumeric = std::all_of(host.begin(), host.end(), [](char c) { return std::isdigit(static_cast<unsigned char>(c)) || c == '.'; });
  if (isNumeric && std::count(host.begin(), host.end(), '.') == 3) return parseUrl("http://" + text, url);  // A device at home, usually.
  if (host == "localhost" || (dot != std::string::npos && host.size() - dot > 6 && host.substr(dot) == ".local")) return parseUrl("http://" + text, url);
  // "example.org" is an address, "3.14" and "end." are things to search for.
  if (dot == std::string::npos || dot == 0 || host.size() - dot < 3 || !std::all_of(host.begin() + static_cast<std::ptrdiff_t>(dot) + 1, host.end(), [](char c) {
        return std::isalpha(static_cast<unsigned char>(c)) || static_cast<uint8_t>(c) >= 0x80 || c == '-';
      })) {
    return false;
  }
  return parseUrl("https://" + text, url);
}

std::string safeFileName(std::string_view wanted) {
  const std::string_view name = wanted.substr(wanted.find_last_of("/\\") + 1);
  std::string safe;
  for (const char c : name) safe += static_cast<uint8_t>(c) < 0x20 || std::string_view("\\/:*?\"<>|").find(c) != std::string_view::npos ? '_' : c;
  while (!safe.empty() && (safe.back() == '.' || safe.back() == ' ')) safe.pop_back();
  while (!safe.empty() && (safe.front() == '.' || safe.front() == ' ')) safe.erase(0, 1);
  if (safe.size() > 100) {
    const size_t dot = safe.rfind('.');
    const std::string ending = dot != std::string::npos && safe.size() - dot < 10 ? safe.substr(dot) : "";
    size_t cut = 100 - ending.size();
    while (cut > 0 && (static_cast<uint8_t>(safe[cut]) & 0xC0) == 0x80) --cut;
    safe = safe.substr(0, cut) + ending;
  }
  return safe;
}

std::string fileNameFor(const Url& url, std::string_view disposition, std::string_view type) {
  std::string name;
  const std::string lowered = lowerCase(disposition);
  const auto valueAfter = [&](const char* key) -> std::string {
    const size_t at = lowered.find(key);
    if (at == std::string::npos) return "";
    std::string_view value = trimmed(disposition.substr(at + std::string_view(key).size()));
    if (!value.empty() && value.front() == '"') {
      value.remove_prefix(1);
      return std::string(value.substr(0, std::min(value.find('"'), value.size())));
    }
    return std::string(trimmed(value.substr(0, std::min(value.find(';'), value.size()))));
  };
  const std::string extended = valueAfter("filename*=");
  const size_t quotes = extended.find("''");
  if (quotes != std::string::npos) name = percentDecode(extended.substr(quotes + 2));
  if (name.empty()) name = valueAfter("filename=");
  if (name.empty()) name = percentDecode(url.path.substr(url.path.rfind('/') + 1));
  std::string safe = safeFileName(name);
  if (safe.empty()) safe = "download";
  if (safe.find('.') == std::string::npos) {
    static constexpr struct {
      const char* type;
      const char* ending;
    } endings[] = {{"text/html", ".html"}, {"text/plain", ".txt"}, {"text/csv", ".csv"}, {"image/jpeg", ".jpg"}, {"image/png", ".png"}, {"image/gif", ".gif"},
                   {"image/webp", ".webp"}, {"audio/mpeg", ".mp3"}, {"audio/mp4", ".m4a"}, {"audio/ogg", ".ogg"}, {"audio/flac", ".flac"}, {"audio/wav", ".wav"},
                   {"video/mp4", ".mp4"}, {"application/json", ".json"}, {"application/pdf", ".pdf"}, {"application/zip", ".zip"}, {"text/x-python", ".py"}};
    for (const auto& item : endings) {
      if (startsWithIgnoringCase(type, item.type)) {
        safe += item.ending;
        break;
      }
    }
  }
  return safe;
}

}  // namespace cyborg::web
