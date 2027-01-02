#include "LoadedPage.h"

#include <algorithm>

#include "../../web/PageTools.h"
#include "WebFonts.h"

namespace cyborg {

using web::Name;
using web::NodeId;

namespace {

constexpr size_t mostSheets = 12;

std::string escaped(std::string_view text) {
  std::string result;
  result.reserve(text.size() + text.size() / 16);
  for (const char c : text) c == '<' ? result += "&lt;" : c == '&' ? result += "&amp;" : result += c;
  return result;
}

}  // namespace

// ---- Forms ----

std::string FormState::valueOf(NodeId control) const {
  if (const auto entered = values.find(control); entered != values.end()) return entered->second;
  switch (web::controlKindOf(document, control)) {
    case web::ControlKind::TextArea: {
      std::string text;
      for (NodeId child = document[control].firstChild; child != web::noNode; child = document[child].next) text += document[child].text;
      return text;
    }
    case web::ControlKind::Select: {
      NodeId chosen = web::noNode;
      for (NodeId option = document.following(control, control); option != web::noNode; option = document.following(option, control)) {
        if (!document.is(option, Name::option)) continue;
        if (chosen == web::noNode || document.has(option, Name::selected)) chosen = option;
      }
      if (chosen == web::noNode) return "";
      return document.has(chosen, Name::value) ? std::string(document.attributeOr(chosen, Name::value)) : document.textOf(chosen);
    }
    default:
      return std::string(document.attributeOr(control, Name::value));
  }
}

bool FormState::isChecked(NodeId control) const {
  const auto entered = checks.find(control);
  return entered != checks.end() ? entered->second : document.has(control, Name::checked);
}

void FormState::setChecked(NodeId control, bool isOn) {
  if (isOn && web::controlKindOf(document, control) == web::ControlKind::Radio) {
    const std::string_view name = document.attributeOr(control, Name::name);
    const NodeId form = web::formOf(document, control);
    for (NodeId other = document.root(); other != web::noNode; other = document.following(other, web::noNode)) {
      if (web::controlKindOf(document, other) == web::ControlKind::Radio && document.attributeOr(other, Name::name) == name && web::formOf(document, other) == form) checks[other] = false;
    }
  }
  checks[control] = isOn;
}

void FormState::reset(NodeId form) {
  std::erase_if(values, [&](const auto& entry) { return web::formOf(document, entry.first) == form; });
  std::erase_if(checks, [&](const auto& entry) { return web::formOf(document, entry.first) == form; });
}

// ---- The page ----

LoadedPage::LoadedPage(const BrowserOptions& options) : parser(document, {40000, options.deepest, 2500 * 1024, options.scripts == ScriptRule::Never ? 0 : static_cast<size_t>(options.scriptsKb) * 1024 / 2}) {}

void LoadedPage::begin(const std::string& contentType, const web::Url& address) {
  base = address;
  const std::string type = web::lowerCase(contentType.substr(0, contentType.find(';')));
  const std::string_view charset = web::TextDecoder::charsetIn(contentType);
  if (!charset.empty()) decoder.setEncoding(web::TextDecoder::encodingFrom(charset));
  isPlainText = type.starts_with("text/plain") || type.find("json") != std::string::npos || type == "text/css" || type == "text/csv" || type == "text/markdown" || type.find("javascript") != std::string::npos;
  if (!isPlainText) return;
  LockGuard guard(lock);
  parser.feed("<pre style=\"white-space:pre-wrap\">");
}

void LoadedPage::feed(std::string_view bytes) {
  const std::string text = decoder.decode(bytes, false);
  LockGuard guard(lock);
  parser.feed(isPlainText ? escaped(text) : text);
  if (!knowsBase && document.body() != web::noNode) findBase();
}

// Pictures are asked for while the rest of the page is still on its way, so this cannot wait for its end.
void LoadedPage::findBase() {
  knowsBase = true;
  const NodeId element = document.findFirst(Name::base);
  if (element == web::noNode || !document.has(element, Name::href)) return;
  const web::Url stated = web::resolveUrl(base, document.attributeOr(element, Name::href));
  if (stated.isWeb()) base = stated;
}

void LoadedPage::finish(const web::Url& address) {
  {
    const std::string rest = decoder.decode({}, true);
    LockGuard guard(lock);
    parser.feed(isPlainText ? escaped(rest) : rest);
    parser.finish();
  }
  isTruncated = isTruncated || isCut || parser.isTruncated();
  isUnreadable = decoder.current() == web::TextDecoder::Encoding::Unsupported;
  if (!knowsBase) {
    base = address;
    findBase();
  }
  title = document.title();
  scripts = web::scriptDependence(document);
  refresh = web::refreshAddress(document, refreshSeconds);
  for (NodeId id = document.root(); id != web::noNode && wantedSheets.size() < mostSheets; id = document.following(id, web::noNode)) {
    if (!document.is(id, Name::link) || !document.has(id, Name::href)) continue;
    const std::string relation = web::lowerCase(document.attributeOr(id, Name::rel));
    if (relation.find("stylesheet") == std::string::npos || relation.find("alternate") != std::string::npos) continue;
    const std::string_view media = document.attributeOr(id, Name::media);
    if (web::equalsIgnoringCase(web::trimmed(media), "print")) continue;
    const web::Url url = web::resolveUrl(base, document.attributeOr(id, Name::href));
    if (url.isWeb()) wantedSheets.push_back({id, url, std::string(media), nullptr});
  }
  isFinished = true;
  engine.reset();
}

void LoadedPage::prepareArticle() {
  if (searchedArticle || !isFinished) return;
  searchedArticle = true;
  article = web::findArticle(document, engine.get());
  if (!article) return;
  LockGuard guard(lock);
  const NodeId box = document.createElement(document.names.add("cyborg-reader"));
  const auto add = [&](Name name, const std::string& text) {
    if (text.empty()) return;
    const NodeId element = document.createElement(name);
    document.append(element, document.createText(document.texts.store(text)));
    document.append(box, element);
  };
  add(Name::h1, article.title.empty() ? title : article.title);
  std::string credit = article.byline;
  if (!base.host.empty()) credit += (credit.empty() ? "" : " · ") + (base.host.starts_with("www.") ? base.host.substr(4) : base.host);
  add(Name::small, credit);
  document.append(document.body(), box);
  readerTitle = box;
  article.roots.insert(article.roots.begin(), box);
  article.leftOut.resize(document.nodeCount(), 0);
  ownParts.assign(document.nodeCount(), 0);
  ownParts[box] = 1;
}

bool LoadedPage::simplify() {
  if (simplified >= 2) return false;
  ++simplified;
  return true;
}

bool LoadedPage::pictureSize(NodeId image, web::ImageSize& size) const {
  const auto known = knownPictures.find(image);
  if (known == knownPictures.end()) return false;
  size = known->second;
  return true;
}

std::string LoadedPage::styleText(NodeId element, std::string_view property) const {
  if (!engine || element >= styledNodes || !document.isElement(element)) return "";
  const web::ComputedStyle& style = engine->styleOf(element);
  const auto colorText = [](uint32_t value) { return "rgb(" + std::to_string(value >> 16 & 255) + ", " + std::to_string(value >> 8 & 255) + ", " + std::to_string(value & 255) + ")"; };
  if (property == "display") {
    static constexpr const char* names[] = {"none", "inline", "block", "inline-block", "list-item", "flex", "table", "table-row-group", "table-row", "table-cell", "table-caption"};
    return names[static_cast<size_t>(style.display)];
  }
  if (property == "visibility") return style.isHidden ? "hidden" : "visible";
  if (property == "position") {
    static constexpr const char* names[] = {"static", "relative", "absolute", "fixed"};
    return names[static_cast<size_t>(style.position)];
  }
  if (property == "opacity") return style.opacity >= 100 ? "1" : "0." + std::to_string(style.opacity / 10);
  if (property == "color") return colorText(style.color);
  if (property == "background-color") return style.hasBackground ? colorText(style.background) : "rgba(0, 0, 0, 0)";
  if (property == "font-size") return std::to_string(style.fontSize / 16) + "px";
  if (property == "font-weight") return style.isBold ? "700" : "400";
  if (property == "overflow") return style.clipsOverflow ? "hidden" : "visible";
  return "";
}

std::shared_ptr<web::PageLayout> LoadedPage::build(const PageInput& input) {
  PageLook look = input.look;
  if (simplified > 0) look.usesPageStyles = false, engine.reset();
  const auto style = [&](bool asPage) {
    if (!engine || isStyledAsPage != asPage || (!isFinished && styledNodes != document.nodeCount())) {
      engine = std::make_unique<web::StyleEngine>(document);
      isStyledAsPage = asPage;
      if (asPage) {
        for (NodeId id = document.root(); id != web::noNode; id = document.following(id, web::noNode)) {
          if (document.is(id, Name::style)) {
            std::string css;
            for (NodeId child = document[id].firstChild; child != web::noNode; child = document[child].next) css += document[child].text;
            engine->addSheet(css, document.attributeOr(id, Name::media));
          }
          for (const PageSheet& sheet : external) {
            if (sheet.node == id && sheet.resource) engine->addSheet(std::string_view(sheet.resource->body.data(), sheet.resource->body.size()), sheet.media);
          }
        }
        for (const PageSheet& sheet : external) {
          if (sheet.node == web::noNode && sheet.resource) engine->addSheet(std::string_view(sheet.resource->body.data(), sheet.resource->body.size()), sheet.media);
        }
      }
    }
    web::StyleEnvironment environment;
    environment.width = look.width;
    environment.height = look.height;
    environment.scale = static_cast<float>(textSizes[look.textSize].pixels) / 16;
    environment.smallestFont = std::max(18, textSizes[look.textSize].pixels * 7 / 8);
    environment.prefersDark = look.isDark;
    environment.usesPageStyles = asPage;
    engine->compute(environment);
    styledNodes = document.nodeCount();
  };
  knownPictures = input.pictures;

  if (look.isReader) {
    if (!searchedArticle) style(true);  // What the page hides counts for nothing.
    prepareArticle();
  }
  const bool isReader = look.isReader && article;
  style(look.usesPageStyles && !isReader);
  if (cancelled) return nullptr;

  web::LayoutOptions options;
  options.width = look.width;
  options.edge = 8;  // The screen has round corners.
  options.scale = static_cast<float>(textSizes[look.textSize].pixels) / 16;
  options.showsImages = look.showsImages;
  options.cancelled = &cancelled;
  if (simplified > 1) options.mostFragments = 6000;
  if (isReader) {
    options.roots = article.roots;
    options.leftOut = &article.leftOut;
  } else if (!ownParts.empty()) {
    options.leftOut = &ownParts;
  }
  options.sizeOfImage = [&](NodeId node, web::ImageSize& size) {
    const auto known = input.pictures.find(node);
    if (known == input.pictures.end()) return false;
    size = known->second;
    return true;
  };
  options.isExpanded = [&](NodeId node) { return document.has(node, Name::open) != (input.toggled.count(node) > 0); };
  std::shared_ptr<web::PageLayout> layout = web::layoutPage(document, *engine, WebFonts::instance(), options);
  if (look.isDark) web::darken(*layout);
  return cancelled ? nullptr : layout;
}

}  // namespace cyborg
