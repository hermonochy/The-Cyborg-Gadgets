#pragma once

#include <string>

#include "Arena.h"
#include "Names.h"

namespace cyborg::web {

using NodeId = uint32_t;
inline constexpr NodeId noNode = 0;  // Also the document itself, which is nobody's child.

enum class NodeKind : uint8_t { Document, Element, Text };

struct Attribute {
  Name name;
  std::string_view value;
};

struct Node {
  NodeId parent = noNode, previous = noNode, next = noNode, firstChild = noNode, lastChild = noNode;
  Name name = Name::none;
  NodeKind kind = NodeKind::Element;
  uint8_t attributeCount = 0;
  uint32_t firstAttribute = 0;
  std::string_view text;  // Of text nodes.
};

// A parsed page. Nodes are numbered in the order they were made and never go away, so a number stays valid; one that
// has been taken out simply has no parent.
class Document {
 public:
  Document();

  const Node& operator[](NodeId id) const { return nodes[id]; }
  uint32_t nodeCount() const { return nodes.size(); }
  NodeId root() const { return nodes[0].firstChild; }  // The html element.
  NodeId body() const { return bodyId; }
  NodeId head() const { return headId; }

  bool isElement(NodeId id) const { return id != noNode && nodes[id].kind == NodeKind::Element; }
  bool is(NodeId id, Name name) const { return nodes[id].name == name && isElement(id); }
  const std::string_view* attribute(NodeId id, Name name) const;  // Null when it is not there.
  std::string_view attributeOr(NodeId id, Name name, std::string_view fallback = {}) const;
  const Attribute& attributeAt(NodeId id, uint32_t index) const { return attributes[nodes[id].firstAttribute + index]; }
  bool has(NodeId id, Name name) const { return attribute(id, name) != nullptr; }
  bool hasClass(NodeId id, std::string_view name) const;

  // Walks the tree below start in document order. skipChildren leaves out what is inside the current node.
  NodeId following(NodeId current, NodeId start, bool skipChildren = false) const;
  NodeId findFirst(Name name, NodeId start = noNode) const;
  NodeId findById(std::string_view id) const;
  NodeId ancestor(NodeId id, Name name) const;  // The nearest one with this name, or the node itself.
  std::string textOf(NodeId id, size_t longest = SIZE_MAX) const;  // With runs of white space made single.
  std::string title() const;
  size_t bytes() const { return nodes.bytes() + attributes.bytes() + texts.bytes(); }

  NodeId createElement(Name name, const std::vector<Attribute>& wanted = {});  // The attributes' values must outlive the document.
  NodeId createText(std::string_view text);  // As above.
  void append(NodeId parent, NodeId child);
  void insertBefore(NodeId parent, NodeId child, NodeId next);
  void remove(NodeId child);
  void removeChildren(NodeId parent);
  void setText(NodeId textNode, std::string_view text);
  void setAttribute(NodeId id, Name name, std::string_view value);  // Copies the value.
  void removeAttribute(NodeId id, Name name);
  void setPlaces(NodeId headElement, NodeId bodyElement) { headId = headElement, bodyId = bodyElement; }

  NameTable names;
  TextArena texts;

 private:
  Arena<Node, 8> nodes;
  Arena<Attribute, 9> attributes;
  NodeId headId = noNode, bodyId = noNode;
};

bool isSpace(char character);
std::string_view trimmed(std::string_view text);
bool equalsIgnoringCase(std::string_view first, std::string_view second);
bool startsWithIgnoringCase(std::string_view text, std::string_view prefix);
std::string lowerCase(std::string_view text);
void appendUtf8(std::string& text, uint32_t codePoint);
uint32_t nextCodePoint(std::string_view text, size_t& at);  // Moves on; U+FFFD for anything malformed.

}  // namespace cyborg::web
