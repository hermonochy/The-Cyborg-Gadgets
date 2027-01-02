#pragma once

#include <string>
#include <vector>

#include "Layout.h"

namespace cyborg::web {

// The address of the picture that suits the width it is shown at, from srcset, picture elements and the attributes in
// which pages hide addresses until a script asks for them. Empty when there is none.
std::string imageAddress(const Document& document, NodeId image, int screenPixels, float scale);

// Turns a light page into a dark one: lightness is reversed and hues stay.
void darken(PageLayout& layout);
uint32_t darkened(uint32_t color, bool isBackground);
bool isLight(uint32_t color);

struct TextMatch {
  uint32_t fragment = 0;
  uint32_t start = 0, end = 0;  // In the fragment's visible text.
  uint32_t number = 0;          // A match can go on in the next fragment.
};
// Finds words wherever lines break, without regard to capitals. Ordered as they are drawn.
std::vector<TextMatch> findText(const PageLayout& layout, std::string_view wanted, size_t most = 500);

struct FormData {
  std::string address;                // The action as it is written; empty for the page itself.
  bool isPost = false;
  bool isMultipart = false;
  std::vector<std::pair<std::string, std::string>> fields;
};
// What a form sends, given what the reader has entered. submitter is the button pressed, if any.
FormData collectForm(const Document& document, NodeId form, NodeId submitter, const std::function<std::string(NodeId)>& valueOf, const std::function<bool(NodeId)>& isChecked);
NodeId formOf(const Document& document, NodeId control);

// How much a page holds that can be read without running its scripts.
struct ScriptDependence {
  size_t letters = 0;
  int scripts = 0;
  bool asksForScripts = false;  // Says so itself in a noscript element.
  bool looksEmpty() const { return letters < 200 && (scripts > 0 || asksForScripts); }
};
ScriptDependence scriptDependence(const Document& document);

// The page a <meta http-equiv="refresh"> leads to, with the seconds to wait. Empty when there is none.
std::string refreshAddress(const Document& document, int& seconds);

}  // namespace cyborg::web
