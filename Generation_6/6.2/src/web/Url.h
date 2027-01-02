#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace cyborg::web {

struct Url {
  std::string scheme;    // "https", "http", "data", "about", ...
  std::string host;      // Lower case; international names in their ASCII form.
  int port = 0;          // Zero for the usual one.
  std::string path;      // Starts with "/" when there is a host.
  std::string query;     // With its "?".
  std::string fragment;  // With its "#".

  bool isWeb() const { return scheme == "https" || scheme == "http"; }
  bool isSecure() const { return scheme == "https"; }
  std::string text() const;             // Everything.
  std::string withoutFragment() const;  // What is sent for, and what tells pages apart.
  std::string origin() const;
  std::string site() const;             // The part of the host that one owner registered, such as "example.co.uk".
};

bool parseUrl(std::string_view text, Url& url);
// Follows a reference found on a page. Empty when it leads nowhere a browser can go.
Url resolveUrl(const Url& base, std::string_view reference);
// Whether something typed into the address field is meant as an address, and which. Assumes https.
bool parseTypedAddress(std::string_view text, Url& url);

std::string percentDecode(std::string_view text, bool plusIsSpace = false);
std::string formEncode(std::string_view text);  // For forms: spaces become "+".
std::string encodeForm(const std::vector<std::pair<std::string, std::string>>& fields);
std::string queryValue(const Url& url, std::string_view name);
// Without anything a file system would object to. May be empty.
std::string safeFileName(std::string_view wanted);
// The name a download should get, without anything a file system would object to.
std::string fileNameFor(const Url& url, std::string_view contentDisposition, std::string_view contentType);

}  // namespace cyborg::web
