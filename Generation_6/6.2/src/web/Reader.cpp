#include "Reader.h"

#include <algorithm>
#include <cmath>
#include <map>

#include "../core/Rtos.h"

namespace cyborg::web {

namespace {

constexpr size_t enoughLetters = 400;

constexpr std::string_view unlikely[] = {"-ad-", "ai2html", "banner", "breadcrumb", "combx", "comment", "community", "cover-wrap", "disqus", "extra", "footer", "gdpr", "header", "legends", "menu", "related", "remark", "replies",
                                         "rss", "shoutbox", "sidebar", "skyscraper", "social", "sponsor", "supplemental", "ad-break", "agegate", "pagination", "pager", "popup", "yom-remote", "newsletter", "cookie", "consent"};
constexpr std::string_view perhaps[] = {"and", "article", "body", "column", "content", "main", "shadow", "mathjax"};
constexpr std::string_view positive[] = {"article", "body", "content", "entry", "hentry", "h-entry", "main", "page", "pagination", "post", "text", "blog", "story"};
constexpr std::string_view negative[] = {"-ad-", "hidden", "banner", "combx", "comment", "com-", "contact", "footer", "gdpr", "masthead", "media", "meta", "outbrain", "promo", "related", "scroll", "share", "shoutbox", "sidebar", "skyscraper",
                                         "sponsor", "shopping", "tags", "widget"};
constexpr std::string_view sharing[] = {"share", "sharedaddy", "social"};

template <size_t count>
bool containsAny(std::string_view text, const std::string_view (&words)[count]) {
  return std::any_of(std::begin(words), std::end(words), [text](std::string_view word) { return text.find(word) != std::string_view::npos; });
}

bool isOneOf(Name name, std::initializer_list<Name> names) { return std::find(names.begin(), names.end(), name) != names.end(); }

class Finder {
 public:
  Finder(const Document& page, const StyleEngine* pageStyles) : document(page), styles(pageStyles), measures(page.nodeCount()), scores(page.nodeCount(), 0) {}

  Article run(bool isStrict);

 private:
  struct Measure {
    uint32_t letters = 0, linked = 0;
    uint16_t commas = 0;
    uint16_t blocks = 0, inputs = 0, pictures = 0;
    uint16_t paragraphs = 0, items = 0;
  };

  std::string namesOf(NodeId id) const { return lowerCase(std::string(document.attributeOr(id, Name::class_)) + " " + std::string(document.attributeOr(id, Name::id))); }
  bool isClutter(NodeId id, bool isStrict) const;
  bool isWorthless(NodeId id) const;
  void measureAll();
  float linkShare(NodeId id) const { return measures[id].letters ? static_cast<float>(measures[id].linked) / static_cast<float>(measures[id].letters) : 0; }
  int weightOf(NodeId id) const;
  void credit(NodeId id, float amount);
  std::string byline() const;

  const Document& document;
  const StyleEngine* styles;
  LargeVector<Measure> measures;
  LargeVector<float> scores;
  LargeVector<uint8_t> leftOut;
  std::vector<NodeId> candidates;
};

bool Finder::isClutter(NodeId id, bool isStrict) const {
  const Name name = document[id].name;
  if (isOneOf(name, {Name::script, Name::style, Name::noscript, Name::template_, Name::nav, Name::footer, Name::aside, Name::iframe, Name::object, Name::embed, Name::link, Name::meta, Name::title, Name::button, Name::select, Name::textarea,
                     Name::input, Name::dialog, Name::menu, Name::svg}))
    return true;
  if (styles && styles->styleOf(id).display == Display::None) return true;
  if (document.has(id, Name::hidden) || document.attributeOr(id, Name::ariaHidden) == "true") return true;
  if (isOneOf(name, {Name::html, Name::body, Name::a, Name::article, Name::main})) return false;
  const std::string_view role = document.attributeOr(id, Name::role);
  for (const std::string_view unwanted : {"menu", "menubar", "complementary", "navigation", "alert", "alertdialog", "dialog"}) {
    if (role == unwanted) return true;
  }
  if (!isStrict || document.ancestor(id, Name::table) != noNode || document.ancestor(id, Name::code) != noNode) return false;
  const std::string names = namesOf(id);
  return containsAny(names, unlikely) && !containsAny(names, perhaps);
}

int Finder::weightOf(NodeId id) const {
  int weight = 0;
  for (const Name name : {Name::class_, Name::id}) {
    const std::string text = lowerCase(document.attributeOr(id, name));
    if (text.empty()) continue;
    if (containsAny(text, negative)) weight -= 25;
    if (containsAny(text, positive)) weight += 25;
  }
  return weight;
}

void Finder::measureAll() {
  // Children always have higher numbers than their parents unless a script has moved them; those that were moved by
  // the parser are rare enough not to matter. Going backwards adds everything up in one pass.
  for (NodeId id = document.nodeCount(); id-- > 1;) {
    if (id % 512 == 0) breathe();
    if (leftOut[id]) continue;
    Measure& own = measures[id];
    const Node& node = document[id];
    if (node.kind == NodeKind::Text) {
      own.letters = static_cast<uint32_t>(trimmed(node.text).size());
      for (size_t at = 0; at < node.text.size(); ++at) {
        const char c = node.text[at];
        own.commas += c == ',' || (c == '\xEF' && node.text.substr(at, 3) == "，") || (c == '\xD8' && node.text.substr(at, 2) == "،") || (c == '\xE3' && node.text.substr(at, 3) == "、");
      }
    }
    if (node.name == Name::a && !document.attributeOr(id, Name::href).starts_with('#')) own.linked = own.letters;
    own.blocks += isOneOf(node.name, {Name::blockquote, Name::dl, Name::div, Name::img, Name::ol, Name::p, Name::pre, Name::table, Name::ul});
    own.paragraphs += node.name == Name::p;
    own.items += node.name == Name::li;
    own.pictures += node.name == Name::img;
    own.inputs += node.name == Name::input;
    if (node.parent == noNode) continue;
    Measure& outer = measures[node.parent];
    outer.letters += own.letters;
    outer.linked += own.linked;
    outer.commas = static_cast<uint16_t>(std::min(60000, outer.commas + own.commas));
    outer.blocks = static_cast<uint16_t>(std::min(60000, outer.blocks + own.blocks));
    outer.paragraphs = static_cast<uint16_t>(std::min(60000, outer.paragraphs + own.paragraphs));
    outer.items = static_cast<uint16_t>(std::min(60000, outer.items + own.items));
    outer.pictures = static_cast<uint16_t>(std::min(60000, outer.pictures + own.pictures));
    outer.inputs = static_cast<uint16_t>(std::min(60000, outer.inputs + own.inputs));
  }
}

void Finder::credit(NodeId id, float amount) {
  if (scores[id] == 0) {
    float start = static_cast<float>(weightOf(id));
    const Name name = document[id].name;
    if (name == Name::div) start += 5;
    if (isOneOf(name, {Name::pre, Name::td, Name::blockquote})) start += 3;
    if (isOneOf(name, {Name::address, Name::ol, Name::ul, Name::dl, Name::dd, Name::dt, Name::li, Name::form})) start -= 3;
    if (isOneOf(name, {Name::h1, Name::h2, Name::h3, Name::h4, Name::h5, Name::h6, Name::th})) start -= 5;
    scores[id] = start == 0 ? 0.01f : start;
    candidates.push_back(id);
  }
  scores[id] += amount;
}

// Boxes inside the article that are lists of links, forms or empty shells.
bool Finder::isWorthless(NodeId id) const {
  const Name name = document[id].name;
  const Measure& own = measures[id];
  if (isOneOf(name, {Name::h1, Name::h2}) && own.letters > 0) return false;
  if (!isOneOf(name, {Name::form, Name::fieldset, Name::table, Name::ul, Name::ol, Name::div, Name::section, Name::header})) return false;
  if (document.ancestor(id, Name::code) != noNode || document.ancestor(id, Name::pre) != noNode || document.ancestor(id, Name::figure) != noNode) return false;
  if (name == Name::table && (document.findFirst(Name::th, id) != noNode || document.findFirst(Name::caption, id) != noNode)) return false;
  const std::string names = namesOf(id);
  if (own.letters < 500 && containsAny(names, sharing)) return true;
  const int weight = weightOf(id);
  if (weight < 0) return true;
  if (own.commas >= 10) return false;
  const float links = linkShare(id);
  const bool isList = name == Name::ul || name == Name::ol;
  if (!isList && own.items > own.paragraphs + 100) return true;
  if (own.inputs > own.paragraphs / 3 + 1) return true;
  if (!isList && own.letters < 25 && own.pictures == 0 && own.blocks <= 1 && own.letters > 0 && links > 0) return true;
  if (weight < 25 && links > 0.2f && own.letters > 0 && (!isList || own.items > 3 || links > 0.9f) && own.pictures == 0) return links > (isList ? 0.6f : 0.35f);
  return weight >= 25 && links > 0.5f;
}

std::string Finder::byline() const {
  for (NodeId id = document.root(); id != noNode; id = document.following(id, noNode)) {
    if (!document.isElement(id)) continue;
    const std::string_view rel = document.attributeOr(id, Name::rel);
    if (document.is(id, Name::meta) && equalsIgnoringCase(document.attributeOr(id, Name::name), "author")) {
      const std::string_view author = trimmed(document.attributeOr(id, Name::content));
      if (!author.empty() && author.size() < 100 && author.find("://") == std::string_view::npos) return std::string(author);
    }
    if (rel != "author" && namesOf(id).find("byline") == std::string::npos) continue;
    std::string text = document.textOf(id, 200);
    if (!text.empty() && text.size() < 100) return text;
  }
  return "";
}

std::string titleOf(const Document& document) {
  std::string title;
  for (NodeId id = document[document.head()].firstChild; id != noNode; id = document[id].next) {
    if (!document.is(id, Name::meta)) continue;
    const NodeId meta = id;
    // Pages describe themselves to social networks with <meta property="og:title">; the property attribute has no constant.
    const Name property = document.names.find("property");
    if (property != Name::none && document.attributeOr(meta, property) == "og:title") title = std::string(trimmed(document.attributeOr(meta, Name::content)));
  }
  if (!title.empty()) return title;
  title = document.title();
  // The headline on the page is the best guess when the title repeats it.
  if (const NodeId heading = document.findFirst(Name::h1); heading != noNode) {
    const std::string text = document.textOf(heading, 200);
    if (text.size() > 3 && title.find(text) != std::string::npos) return text;
  }
  // "Headline – Newspaper": the longer part in front is the headline.
  for (const std::string_view mark : {" | ", " – ", " — ", " - ", " » ", " :: "}) {
    const size_t at = title.rfind(mark);
    if (at != std::string::npos && at >= 15) return title.substr(0, at);
  }
  return title;
}

Article Finder::run(bool isStrict) {
  Article article;
  const uint32_t count = document.nodeCount();
  leftOut.assign(count, 0);
  std::fill(scores.begin(), scores.end(), 0.0f);
  std::fill(measures.begin(), measures.end(), Measure{});
  candidates.clear();
  for (NodeId id = document.root(); id != noNode;) {
    const bool isLeft = document.isElement(id) && isClutter(id, isStrict);
    if (isLeft) {
      leftOut[id] = 1;
      const NodeId end = document.following(id, noNode, true);
      for (NodeId inner = document.following(id, id); inner != noNode; inner = document.following(inner, id)) leftOut[inner] = 1;
      id = end;
      continue;
    }
    id = document.following(id, noNode);
  }
  measureAll();

  for (NodeId id = document.body(); id != noNode; id = document.following(id, document.body())) {
    if (leftOut[id] || !document.isElement(id)) continue;
    const Name name = document[id].name;
    const Measure& own = measures[id];
    const bool isProse = isOneOf(name, {Name::p, Name::td, Name::pre, Name::section, Name::h2, Name::h3, Name::h4}) || (name == Name::div && own.blocks <= 1);
    if (!isProse || own.letters < 25) continue;
    const float amount = 2 + static_cast<float>(own.commas) + std::min(3.0f, std::floor(static_cast<float>(own.letters) / 100));
    NodeId outer = document[id].parent;
    for (int level = 0; level < 5 && outer != noNode && document[outer].parent != noNode; ++level, outer = document[outer].parent) {
      credit(outer, amount / static_cast<float>(level == 0 ? 1 : level == 1 ? 2 : level * 3));
    }
  }

  NodeId top = noNode;
  for (const NodeId id : candidates) {
    scores[id] *= 1 - linkShare(id);
    if (top == noNode || scores[id] > scores[top]) top = id;
  }
  if (top == noNode) {
    if (measures[document.body()].letters < 200) return article;
    top = document.body();
  }
  // An article in several parts: when others score nearly as well, what they have in common is the article.
  std::vector<NodeId> rivals;
  for (const NodeId id : candidates) {
    if (id != top && scores[id] >= scores[top] * 0.75f) rivals.push_back(id);
  }
  if (rivals.size() >= 3) {
    for (NodeId outer = document[top].parent; outer != noNode && outer != document.root(); outer = document[outer].parent) {
      int inside = 0;
      for (const NodeId rival : rivals) {
        for (NodeId at = rival; at != noNode; at = document[at].parent) inside += at == outer;
      }
      if (inside < 3) continue;
      top = outer;
      break;
    }
  }
  // Going outwards for as long as the score grows, and through boxes with nothing else in them.
  float last = scores[top];
  const float floor = last / 3;
  for (NodeId outer = document[top].parent; outer != noNode && document[outer].name != Name::body && document[outer].name != Name::html; outer = document[outer].parent) {
    if (scores[outer] == 0) continue;
    if (scores[outer] < floor) break;
    if (scores[outer] > last) {
      top = outer;
      break;
    }
    last = scores[outer];
  }
  while (document[top].parent != noNode && document[document[top].parent].name != Name::body && document[document[top].parent].name != Name::html) {
    const NodeId parent = document[top].parent;
    int children = 0;
    for (NodeId child = document[parent].firstChild; child != noNode; child = document[child].next) children += document.isElement(child) && !leftOut[child];
    if (children != 1) break;
    top = parent;
  }

  const float threshold = std::max(10.0f, scores[top] * 0.2f);
  const std::string_view topClass = document.attributeOr(top, Name::class_);
  if (top == document.body()) {
    article.roots.push_back(top);
  } else {
    for (NodeId sibling = document[document[top].parent].firstChild; sibling != noNode; sibling = document[sibling].next) {
      if (!document.isElement(sibling) || leftOut[sibling]) continue;
      bool isPart = sibling == top;
      if (!isPart && scores[sibling] != 0) isPart = scores[sibling] + (!topClass.empty() && document.attributeOr(sibling, Name::class_) == topClass ? scores[top] * 0.2f : 0) >= threshold;
      if (!isPart && document.is(sibling, Name::p)) {
        const Measure& own = measures[sibling];
        isPart = (own.letters > 80 && linkShare(sibling) < 0.25f) || (own.letters > 0 && own.letters <= 80 && own.linked == 0 && document.textOf(sibling).find(". ") != std::string::npos);
      }
      if (isPart) article.roots.push_back(sibling);
    }
  }
  article.title = titleOf(document);
  for (const NodeId root : article.roots) {
    article.letters += measures[root].letters;
    for (NodeId id = document.following(root, root); id != noNode;) {
      bool isLeft = !leftOut[id] && document.isElement(id) && isWorthless(id);
      // The headline is shown once, above everything else.
      if (!isLeft && isOneOf(document[id].name, {Name::h1, Name::h2}) && !article.title.empty()) {
        const std::string heading = document.textOf(id, 300);
        isLeft = heading == article.title || (heading.size() > 12 && article.title.find(heading) != std::string::npos);
      }
      if (isLeft) {
        article.letters -= std::min<size_t>(article.letters, measures[id].letters);
        leftOut[id] = 1;
      }
      id = document.following(id, root, leftOut[id]);
    }
  }
  article.byline = byline();
  article.leftOut = leftOut;
  return article;
}

}  // namespace

Article findArticle(const Document& document, const StyleEngine* styles) {
  Finder finder(document, styles);
  Article article = finder.run(true);
  if (article.letters >= enoughLetters) return article;
  Article second = finder.run(false);
  return second.letters > article.letters ? std::move(second) : std::move(article);
}

}  // namespace cyborg::web
