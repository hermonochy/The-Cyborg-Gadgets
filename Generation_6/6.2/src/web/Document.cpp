#include "Document.h"

#include <algorithm>
#include <cctype>

namespace cyborg::web {

bool isSpace(char character) { return character == ' ' || character == '\n' || character == '\t' || character == '\r' || character == '\f'; }

std::string_view trimmed(std::string_view text) {
  while (!text.empty() && isSpace(text.front())) text.remove_prefix(1);
  while (!text.empty() && isSpace(text.back())) text.remove_suffix(1);
  return text;
}

namespace {
char lower(char character) { return character >= 'A' && character <= 'Z' ? static_cast<char>(character + 32) : character; }
}  // namespace

bool equalsIgnoringCase(std::string_view first, std::string_view second) {
  return first.size() == second.size() && startsWithIgnoringCase(first, second);
}

bool startsWithIgnoringCase(std::string_view text, std::string_view prefix) {
  if (text.size() < prefix.size()) return false;
  for (size_t index = 0; index < prefix.size(); ++index) {
    if (lower(text[index]) != lower(prefix[index])) return false;
  }
  return true;
}

std::string lowerCase(std::string_view text) {
  std::string result(text);
  std::transform(result.begin(), result.end(), result.begin(), lower);
  return result;
}

void appendUtf8(std::string& text, uint32_t codePoint) {
  if (codePoint == 0 || codePoint > 0x10FFFF || (codePoint >= 0xD800 && codePoint <= 0xDFFF)) codePoint = 0xFFFD;
  if (codePoint < 0x80) {
    text += static_cast<char>(codePoint);
    return;
  }
  if (codePoint < 0x800) {
    text += static_cast<char>(0xC0 | codePoint >> 6);
  } else if (codePoint < 0x10000) {
    text += static_cast<char>(0xE0 | codePoint >> 12);
    text += static_cast<char>(0x80 | (codePoint >> 6 & 63));
  } else {
    text += static_cast<char>(0xF0 | codePoint >> 18);
    text += static_cast<char>(0x80 | (codePoint >> 12 & 63));
    text += static_cast<char>(0x80 | (codePoint >> 6 & 63));
  }
  text += static_cast<char>(0x80 | (codePoint & 63));
}

uint32_t nextCodePoint(std::string_view text, size_t& at) {
  const auto first = static_cast<uint8_t>(text[at++]);
  if (first < 0x80) return first;
  const int more = first >= 0xF0 && first < 0xF8 ? 3 : first >= 0xE0 ? 2 : first >= 0xC2 ? 1 : 0;
  if (more == 0 || first >= 0xF8) return 0xFFFD;
  uint32_t value = first & (0x3F >> more);
  for (int index = 0; index < more; ++index) {
    if (at >= text.size() || (static_cast<uint8_t>(text[at]) & 0xC0) != 0x80) return 0xFFFD;
    value = value << 6 | (static_cast<uint8_t>(text[at++]) & 0x3F);
  }
  return value;
}

Document::Document() {
  Node document;
  document.kind = NodeKind::Document;
  nodes.add(document);
}

const std::string_view* Document::attribute(NodeId id, Name name) const {
  const Node& node = nodes[id];
  for (uint32_t index = 0; index < node.attributeCount; ++index) {
    const Attribute& item = attributes[node.firstAttribute + index];
    if (item.name == name) return &item.value;
  }
  return nullptr;
}

std::string_view Document::attributeOr(NodeId id, Name name, std::string_view fallback) const {
  const std::string_view* value = attribute(id, name);
  return value ? *value : fallback;
}

bool Document::hasClass(NodeId id, std::string_view name) const {
  const std::string_view* classes = attribute(id, Name::class_);
  if (!classes) return false;
  size_t at = 0;
  while ((at = classes->find(name, at)) != std::string_view::npos) {
    const size_t end = at + name.size();
    if ((at == 0 || isSpace((*classes)[at - 1])) && (end == classes->size() || isSpace((*classes)[end]))) return true;
    at = end;
  }
  return false;
}

NodeId Document::following(NodeId current, NodeId start, bool skipChildren) const {
  if (!skipChildren && nodes[current].firstChild != noNode) return nodes[current].firstChild;
  while (current != start && current != noNode) {
    if (nodes[current].next != noNode) return nodes[current].next;
    current = nodes[current].parent;
  }
  return noNode;
}

NodeId Document::findFirst(Name name, NodeId start) const {
  for (NodeId id = following(start, start); id != noNode; id = following(id, start)) {
    if (is(id, name)) return id;
  }
  return noNode;
}

NodeId Document::findById(std::string_view wanted) const {
  for (NodeId id = following(noNode, noNode); id != noNode; id = following(id, noNode)) {
    const std::string_view* value = isElement(id) ? attribute(id, Name::id) : nullptr;
    if (value && *value == wanted) return id;
  }
  return noNode;
}

NodeId Document::ancestor(NodeId id, Name name) const {
  while (id != noNode && !is(id, name)) id = nodes[id].parent;
  return id;
}

std::string Document::textOf(NodeId start, size_t longest) const {
  std::string text;
  for (NodeId id = start; id != noNode && text.size() < longest; id = following(id, start)) {
    if (nodes[id].kind != NodeKind::Text) continue;
    for (const char character : nodes[id].text) {
      if (!isSpace(character)) {
        text += character;
      } else if (!text.empty() && text.back() != ' ') {
        text += ' ';
      }
    }
  }
  while (!text.empty() && text.back() == ' ') text.pop_back();
  return text;
}

std::string Document::title() const {
  const NodeId element = findFirst(Name::title);
  return element == noNode ? "" : textOf(element, 300);
}

NodeId Document::createElement(Name name, const std::vector<Attribute>& wanted) {
  Node node;
  node.name = name;
  node.attributeCount = static_cast<uint8_t>(std::min<size_t>(wanted.size(), 255));
  node.firstAttribute = attributes.size();
  for (size_t index = 0; index < node.attributeCount; ++index) attributes.add(wanted[index]);
  return nodes.add(node);
}

NodeId Document::createText(std::string_view text) {
  Node node;
  node.kind = NodeKind::Text;
  node.text = text;
  return nodes.add(node);
}

void Document::append(NodeId parent, NodeId child) { insertBefore(parent, child, noNode); }

void Document::insertBefore(NodeId parent, NodeId child, NodeId next) {
  if (nodes[child].parent != noNode) remove(child);
  Node& node = nodes[child];
  node.parent = parent;
  node.next = next;
  node.previous = next == noNode ? nodes[parent].lastChild : nodes[next].previous;
  (node.previous == noNode ? nodes[parent].firstChild : nodes[node.previous].next) = child;
  (next == noNode ? nodes[parent].lastChild : nodes[next].previous) = child;
}

void Document::remove(NodeId child) {
  Node& node = nodes[child];
  Node& parent = nodes[node.parent];
  if (parent.firstChild != child && node.previous == noNode) return;  // Already out.
  (node.previous == noNode ? parent.firstChild : nodes[node.previous].next) = node.next;
  (node.next == noNode ? parent.lastChild : nodes[node.next].previous) = node.previous;
  node.parent = node.previous = node.next = noNode;
}

void Document::removeChildren(NodeId parent) {
  while (nodes[parent].firstChild != noNode) remove(nodes[parent].firstChild);
}

void Document::setText(NodeId textNode, std::string_view text) { nodes[textNode].text = texts.store(text); }

void Document::setAttribute(NodeId id, Name name, std::string_view value) {
  Node& node = nodes[id];
  const std::string_view kept = texts.store(value);
  for (uint32_t index = 0; index < node.attributeCount; ++index) {
    Attribute& item = attributes[node.firstAttribute + index];
    if (item.name != name) continue;
    item.value = kept;
    return;
  }
  if (node.attributeCount == 255) return;
  std::vector<Attribute> all;
  for (uint32_t index = 0; index < node.attributeCount; ++index) all.push_back(attributes[node.firstAttribute + index]);
  all.push_back({name, kept});
  node.firstAttribute = attributes.size();
  node.attributeCount = static_cast<uint8_t>(all.size());
  for (const Attribute& item : all) attributes.add(item);
}

void Document::removeAttribute(NodeId id, Name name) {
  Node& node = nodes[id];
  for (uint32_t index = 0; index < node.attributeCount; ++index) {
    if (attributes[node.firstAttribute + index].name != name) continue;
    for (; index + 1u < node.attributeCount; ++index) attributes[node.firstAttribute + index] = attributes[node.firstAttribute + index + 1];
    --node.attributeCount;
    return;
  }
}

}  // namespace cyborg::web
