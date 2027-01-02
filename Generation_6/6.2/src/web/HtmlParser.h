#pragma once

#include <memory>
#include <string>
#include <vector>

#include "Document.h"

namespace cyborg::web {

struct ParserLimits {
  uint32_t mostNodes = 40000;
  int deepest = 90;                  // Elements inside each other; anything deeper joins the last one allowed.
  size_t largestMemory = 2500 * 1024;
  size_t largestScripts = 0;         // Of all scripts in the page together. Without any, templates are left out too.
};

// Builds a Document from HTML that arrives in pieces. Follows the rules of the HTML standard where they matter for real
// pages: end tags that may be missing, elements that close each other, formatting that crosses paragraphs, and stray
// text in tables. Whatever it is given, it ends with a usable tree.
class HtmlParser {
 public:
  explicit HtmlParser(Document& target, const ParserLimits& parserLimits = {});

  void feed(std::string_view html);  // Well-formed UTF-8, cut anywhere between two characters.
  void finish();
  bool isTruncated() const { return truncated; }  // The page went beyond a limit; what came before it is there.

  // For content that a script sets. Adds to an element of an existing document.
  static void parseInto(Document& document, NodeId parent, std::string_view html);

 private:
  struct Tag {
    Name name = Name::none;
    bool isEnd = false;
    bool isSelfClosing = false;
    std::vector<Attribute> attributes;
  };

  size_t parse(std::string_view html, bool isLast);  // Returns how much was used.
  bool readTag(std::string_view html, Tag& tag);
  void addText(std::string_view raw, bool decodesEntities);
  void startTag(Tag& tag);
  void endTag(Name name);
  NodeId insert(Name name, const std::vector<Attribute>& attributes);
  void push(NodeId element);
  void pop();
  void popUntil(Name name);           // Up to and including the nearest one.
  bool isOpen(Name name, bool stopsAtCells) const;
  void closeImplied(Name incoming);
  void reopenFormatting();
  void ensureBody();
  NodeId current() const { return open.back(); }
  Name currentName() const { return document[open.back()].name; }
  std::string_view decoded(std::string_view raw, bool inAttribute);
  void checkLimits();

  Document& document;
  ParserLimits limits;
  std::string pending;
  std::vector<NodeId> open;          // From the root to the current element.
  std::vector<NodeId> interrupted;   // Formatting that a closing block cut short and that goes on in the next.
  Name rawElement = Name::none;      // Inside one whose content is not HTML.
  bool dropsRaw = false;             // That content is of no use here.
  size_t rawSearched = 0;            // How much of what is pending holds no end of it.
  size_t scriptBytes = 0;
  NodeId html = noNode, head = noNode, body = noNode;
  bool headIsOpen = true;
  int ignoredDepth = 0;              // Inside svg, math or template, whose elements are left out.
  Name ignoredName = Name::none;
  bool dropsNewline = false;         // The first one in a pre does not count.
  bool isFragment = false;
  bool truncated = false;
};

// Turns &amp;, &#8364; and the like into the characters they stand for.
std::string decodeEntities(std::string_view text, bool inAttribute = false);

}  // namespace cyborg::web
