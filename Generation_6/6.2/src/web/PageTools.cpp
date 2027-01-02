#include "PageTools.h"

#include <algorithm>
#include <cstdlib>

#include "../core/Rtos.h"
#include "Style.h"

namespace cyborg::web {

// ---- Pictures ----

namespace {

struct Candidate {
  std::string_view address;
  float width = 0;    // In pixels of the picture, or
  float density = 0;  // pixels per CSS pixel.
};

std::vector<Candidate> readSourceSet(std::string_view text) {
  std::vector<Candidate> found;
  size_t at = 0;
  while (at < text.size()) {
    while (at < text.size() && (isSpace(text[at]) || text[at] == ',')) ++at;
    const size_t start = at;
    while (at < text.size() && !isSpace(text[at])) ++at;
    Candidate candidate{text.substr(start, at - start)};
    bool hasMeasure = true;
    while (!candidate.address.empty() && candidate.address.back() == ',') candidate.address.remove_suffix(1), hasMeasure = false;
    if (candidate.address.empty()) break;
    if (hasMeasure) {
      const size_t end = std::min(text.find(',', at), text.size());
      const std::string measure(trimmed(text.substr(at, end - at)));
      const float value = std::strtof(measure.c_str(), nullptr);
      if (measure.ends_with('w')) candidate.width = value;
      if (measure.ends_with('x')) candidate.density = value;
      at = end;
    }
    if (candidate.width == 0 && candidate.density == 0) candidate.density = 1;
    found.push_back(candidate);
  }
  return found;
}

bool isUsableType(std::string_view type) {
  return type.empty() || equalsIgnoringCase(type, "image/jpeg") || equalsIgnoringCase(type, "image/jpg") || equalsIgnoringCase(type, "image/png") || equalsIgnoringCase(type, "image/webp") || equalsIgnoringCase(type, "image/gif") || equalsIgnoringCase(type, "image/svg+xml") ||
         equalsIgnoringCase(type, "image/bmp");
}

// The smallest one that is large enough, else the largest.
std::string_view choose(const std::vector<Candidate>& candidates, int screenPixels, float scale) {
  const Candidate* best = nullptr;
  float bestExcess = 0;
  for (const Candidate& candidate : candidates) {
    const float excess = candidate.width > 0 ? candidate.width / static_cast<float>(std::max(1, screenPixels)) : candidate.density / scale;
    const bool isBetter = !best || (bestExcess < 0.8f ? excess > bestExcess : excess >= 0.8f && excess < bestExcess);
    if (isBetter) best = &candidate, bestExcess = excess;
  }
  return best ? best->address : std::string_view();
}

bool isPlaceholder(std::string_view address) {
  address = trimmed(address);
  return address.empty() || address == "#" || address == "about:blank" || (startsWithIgnoringCase(address, "data:") && address.size() < 400);
}

bool endsLikePicture(std::string_view address) {
  address = address.substr(0, address.find_first_of("?#"));
  const size_t dot = address.rfind('.');
  if (dot == std::string_view::npos) return false;
  const std::string_view ending = address.substr(dot + 1);
  return equalsIgnoringCase(ending, "jpg") || equalsIgnoringCase(ending, "jpeg") || equalsIgnoringCase(ending, "png") || equalsIgnoringCase(ending, "webp") || equalsIgnoringCase(ending, "gif") || equalsIgnoringCase(ending, "svg");
}

}  // namespace

std::string imageAddress(const Document& document, NodeId image, int screenPixels, float scale) {
  const NodeId picture = document[image].parent;
  if (document.is(picture, Name::picture)) {
    for (NodeId source = document[picture].firstChild; source != noNode && source != image; source = document[source].next) {
      if (!document.is(source, Name::source) || !isUsableType(document.attributeOr(source, Name::type))) continue;
      const std::string_view media = document.attributeOr(source, Name::media);
      if (!media.empty() && media.find("min-width") != std::string_view::npos) continue;  // For larger screens.
      std::string_view set = document.attributeOr(source, Name::srcset);
      if (isPlaceholder(set)) set = document.attributeOr(source, Name::dataSrcset);
      const std::string_view chosen = choose(readSourceSet(set), screenPixels, scale);
      if (!isPlaceholder(chosen)) return std::string(chosen);
    }
  }
  for (const Name name : {Name::srcset, Name::dataSrcset}) {
    const std::string_view chosen = choose(readSourceSet(document.attributeOr(image, name)), screenPixels, scale);
    if (!isPlaceholder(chosen)) return std::string(chosen);
  }
  for (const Name name : {Name::dataSrc, Name::dataLazySrc, Name::dataOriginal, Name::src}) {
    const std::string_view address = document.attributeOr(image, name);
    if (!isPlaceholder(address)) return std::string(trimmed(address));
  }
  // Scripts for late loading use names of their own. An attribute that holds the address of a picture gives them away.
  for (uint32_t index = 0; index < document[image].attributeCount; ++index) {
    const auto& [name, value] = document.attributeAt(image, index);
    const std::string_view attribute = document.names.textOf(name), address = trimmed(value);
    if (!attribute.starts_with("data-") || isPlaceholder(address)) continue;
    if (attribute.find("srcset") != std::string_view::npos) {
      const std::string_view chosen = choose(readSourceSet(address), screenPixels, scale);
      if (!isPlaceholder(chosen)) return std::string(chosen);
    }
    if (address.size() < 2000 && address.find_first_of(" {<") == std::string_view::npos && endsLikePicture(address)) return std::string(address);
  }
  return std::string(trimmed(document.attributeOr(image, Name::src)));
}

// ---- Dark pages ----

namespace {
struct Channels {
  int red, green, blue;
};
Channels split(uint32_t color) { return {static_cast<int>((color >> 16) & 0xFF), static_cast<int>((color >> 8) & 0xFF), static_cast<int>(color & 0xFF)}; }
int luminance(const Channels& c) { return (c.red * 77 + c.green * 150 + c.blue * 29) >> 8; }
}  // namespace

bool isLight(uint32_t color) { return luminance(split(color)) > 140; }

uint32_t darkened(uint32_t color, bool isBackground) {
  const Channels c = split(color);
  const int highest = std::max({c.red, c.green, c.blue}), lowest = std::min({c.red, c.green, c.blue});
  // Moving all three channels by the same amount reverses the lightness and leaves the hue alone.
  int shift = 255 - highest - lowest;
  const int light = luminance({c.red + shift, c.green + shift, c.blue + shift});
  if (!isBackground && light < 150) shift += (150 - light) * 3 / 4;        // Text stays readable.
  if (isBackground && light > 90) shift -= (light - 90) / 2;               // Backgrounds stay calm.
  const auto channel = [shift](int value) { return static_cast<uint32_t>(std::clamp(value + shift, 0, 255)); };
  const uint32_t result = channel(c.red) << 16 | channel(c.green) << 8 | channel(c.blue);
  return !isBackground && result == 0xFFFFFF ? 0xEAF2F5 : result;
}

void darken(PageLayout& layout) {
  for (ComputedStyle& style : layout.styles) {
    // White letters on a coloured button are fine as they are.
    const bool keepsPair = style.hasBackground && isLight(style.color) && !isLight(style.background);
    if (!keepsPair) {
      style.color = isLight(style.color) ? style.color : darkened(style.color, false);
      if (style.hasBackground && isLight(style.background)) style.background = darkened(style.background, true);
    }
    if (style.hasBorderColor && isLight(style.borderColor)) style.borderColor = darkened(style.borderColor, true);
  }
  layout.background = isLight(layout.background) ? darkened(layout.background, true) : layout.background;
  layout.textColor = isLight(layout.textColor) ? layout.textColor : darkened(layout.textColor, false);
}

// ---- Finding text ----

namespace {
using LargeText = std::basic_string<char, std::char_traits<char>, LargeAllocator<char>>;

// Small letters for the alphabets the fonts have. Never changes the number of bytes.
void foldInto(LargeText& target, std::string_view text) {
  for (size_t at = 0; at < text.size();) {
    const size_t start = at;
    const uint32_t code = nextCodePoint(text, at);
    if (code < 0x80) {
      target += code >= 'A' && code <= 'Z' ? static_cast<char>(code + 32) : static_cast<char>(code);
      continue;
    }
    const bool isCapital = (code >= 0xC0 && code <= 0xDE && code != 0xD7) || (code >= 0x391 && code <= 0x3A9) || (code >= 0x410 && code <= 0x42F);
    std::string letter;
    if (isCapital) appendUtf8(letter, code + 32);
    if (letter.size() == at - start) {
      target.append(letter.data(), letter.size());
    } else {
      target.append(text.data() + start, at - start);
    }
  }
}
}  // namespace

std::vector<TextMatch> findText(const PageLayout& layout, std::string_view wanted, size_t most) {
  std::vector<TextMatch> matches;
  LargeText needle;
  foldInto(needle, trimmed(wanted));
  if (needle.empty()) return matches;
  struct Part {
    uint32_t start, end, fragment;
  };
  LargeText text;
  LargeVector<Part> parts;
  const Fragment* before = nullptr;
  uint32_t number = 0;
  const auto search = [&] {
    size_t part = 0;
    for (size_t at = text.find(needle); at != LargeText::npos && number < most; at = text.find(needle, at + needle.size())) {
      const size_t end = at + needle.size();
      while (part < parts.size() && parts[part].end <= at) ++part;
      for (size_t covered = part; covered < parts.size() && parts[covered].start < end; ++covered) {
        const uint32_t from = static_cast<uint32_t>(std::max<size_t>(at, parts[covered].start)) - parts[covered].start, to = static_cast<uint32_t>(std::min<size_t>(end, parts[covered].end)) - parts[covered].start;
        if (to > from) matches.push_back({parts[covered].fragment, from, to, number});
      }
      ++number;
    }
    text.clear();
    parts.clear();
  };
  for (uint32_t index = 0; index < layout.fragments.size() && number < most; ++index) {
    const Fragment& fragment = layout.fragments[index];
    if (fragment.kind != Fragment::Kind::Text) continue;
    if (index % 256 == 0) breathe();
    if (before) {
      const bool isSameLine = before->y + before->height > fragment.y && fragment.y + fragment.height > before->y;
      const bool isNextLine = !isSameLine && fragment.y - before->y < before->height * 2;
      if (!isSameLine && !isNextLine) {
        search();
      } else if (isNextLine || fragment.x > before->x + before->width) {
        if (!text.empty() && text.back() != ' ') text += ' ';
      }
    }
    const uint32_t start = static_cast<uint32_t>(text.size());
    foldInto(text, visibleText(fragment, layout.styles[fragment.style]));
    parts.push_back({start, static_cast<uint32_t>(text.size()), index});
    before = &fragment;
  }
  search();
  return matches;
}

// ---- Forms ----

NodeId formOf(const Document& document, NodeId control) {
  const std::string_view named = document.attributeOr(control, Name::form);
  return named.empty() ? document.ancestor(control, Name::form) : document.findById(named);
}

FormData collectForm(const Document& document, NodeId form, NodeId submitter, const std::function<std::string(NodeId)>& valueOf, const std::function<bool(NodeId)>& isChecked) {
  FormData data;
  data.address = std::string(trimmed(document.attributeOr(form, Name::action)));
  data.isPost = equalsIgnoringCase(document.attributeOr(form, Name::method), "post");
  data.isMultipart = equalsIgnoringCase(document.attributeOr(form, Name::enctype), "multipart/form-data");
  const Name formAction = document.names.find("formaction");
  if (submitter != noNode && formAction != Name::none && document.has(submitter, formAction)) data.address = std::string(document.attributeOr(submitter, formAction));
  for (NodeId id = document.root(); id != noNode; id = document.following(id, noNode)) {
    if (!document.isElement(id)) continue;
    const Name element = document[id].name;
    if (element != Name::input && element != Name::select && element != Name::textarea && element != Name::button) continue;
    if (formOf(document, id) != form || document.has(id, Name::disabled)) continue;
    const std::string_view name = document.attributeOr(id, Name::name);
    const ControlKind kind = controlKindOf(document, id);
    const bool isButton = kind == ControlKind::Submit || kind == ControlKind::Button || kind == ControlKind::Reset;
    if (equalsIgnoringCase(document.attributeOr(id, Name::type), "image") && id == submitter) {
      const std::string prefix = name.empty() ? "" : std::string(name) + ".";
      data.fields.emplace_back(prefix + "x", "1");
      data.fields.emplace_back(prefix + "y", "1");
      continue;
    }
    if (name.empty() || (isButton && id != submitter) || kind == ControlKind::File) continue;
    if (kind == ControlKind::Checkbox || kind == ControlKind::Radio) {
      if (isChecked(id)) data.fields.emplace_back(name, document.attributeOr(id, Name::value, "on"));
      continue;
    }
    data.fields.emplace_back(name, kind == ControlKind::None || isButton ? std::string(document.attributeOr(id, Name::value)) : valueOf(id));
  }
  return data;
}

// ---- Scripts ----

ScriptDependence scriptDependence(const Document& document) {
  ScriptDependence result;
  for (NodeId id = document.root(); id != noNode;) {
    const Node& node = document[id];
    const bool isHidden = node.name == Name::script || node.name == Name::style || node.name == Name::noscript || node.name == Name::head;
    if (node.name == Name::noscript) {
      const std::string text = lowerCase(document.textOf(id, 400));
      result.asksForScripts = result.asksForScripts || text.find("javascript") != std::string::npos;
    }
    if (node.name == Name::script) ++result.scripts;
    if (node.kind == NodeKind::Text) result.letters += trimmed(node.text).size();
    if (node.name == Name::input || node.name == Name::img || node.name == Name::button) result.letters += 60;  // Something to use or look at.
    id = document.following(id, noNode, isHidden && node.name != Name::head);
  }
  return result;
}

std::string refreshAddress(const Document& document, int& seconds) {
  for (NodeId id = document[document.head()].firstChild; id != noNode; id = document[id].next) {
    if (!document.is(id, Name::meta) || !equalsIgnoringCase(document.attributeOr(id, Name::httpEquiv), "refresh")) continue;
    const std::string text(document.attributeOr(id, Name::content));
    seconds = std::max(0, std::atoi(text.c_str()));
    const size_t mark = lowerCase(text).find("url=");
    if (mark == std::string::npos) return "";
    std::string_view address = trimmed(std::string_view(text).substr(mark + 4));
    if (address.size() >= 2 && (address.front() == '\'' || address.front() == '"')) address = address.substr(1, address.find(address.front(), 1) - 1);
    return std::string(address);
  }
  return "";
}

}  // namespace cyborg::web
