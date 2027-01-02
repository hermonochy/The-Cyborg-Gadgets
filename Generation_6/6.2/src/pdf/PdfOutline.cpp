#include "PdfOutline.h"

#include <algorithm>
#include <set>

namespace cyborg::pdf {

namespace {

constexpr size_t mostEntries = 1500, mostLinks = 300;
constexpr int deepestLevel = 12, deepestNames = 16;

// Looks a name up in a tree of sorted names. Limits tell which branch it is in.
Value findName(File& file, const Value& node, std::string_view name, int depth) {
  if (depth > deepestNames || !node.isDictionary()) return {};
  const Value names = file.get(node, "Names");
  for (size_t index = 0; index + 1 < names.size(); index += 2) {
    if (file.at(names, index).text() == name) return file.at(names, index + 1);
  }
  const Value kids = file.get(node, "Kids");
  for (size_t index = 0; index < kids.size(); ++index) {
    const Value kid = file.at(kids, index), limits = file.get(kid, "Limits");
    if (limits.size() == 2 && (name < file.at(limits, 0).text() || name > file.at(limits, 1).text())) continue;
    const Value found = findName(file, kid, name, depth + 1);
    if (!found.isNull()) return found;
  }
  return {};
}

int pageOf(File& file, Value destination) {
  if (destination.isName() || destination.isString()) {
    const std::string name(destination.text());
    destination = file.get(file.get(file.catalog(), "Dests"), name);
    if (destination.isNull()) destination = findName(file, file.get(file.get(file.catalog(), "Names"), "Dests"), name, 0);
  }
  if (destination.isDictionary()) destination = file.get(destination, "D");
  if (!destination.isArray() || destination.size() == 0) return -1;
  const Value& page = destination[0];
  if (page.isNumber()) return page.toInt() >= 0 && page.toInt() < file.pageCount() ? page.toInt() : -1;
  return page.isReference() ? file.indexOfPage(page.objectNumber()) : -1;
}

// Of an outline entry or a link: either names a destination itself or an action that goes there.
int targetOf(File& file, const Value& item, std::string* address) {
  const Value destination = file.get(item, "Dest");
  if (!destination.isNull()) return pageOf(file, destination);
  const Value action = file.get(item, "A");
  if (file.get(action, "S").isName("GoTo")) return pageOf(file, file.get(action, "D"));
  if (address && file.get(action, "S").isName("URI")) {
    const std::string_view text = file.get(action, "URI").text();
    if (text.size() < 2000) *address = text;
  }
  return -1;
}

void collect(File& file, const Value& parent, int level, std::vector<OutlineEntry>& entries, std::set<uint32_t>& seen) {
  if (level > deepestLevel) return;
  Value reference = parent["First"];
  // A damaged list may lead back to itself.
  while (reference.isReference() && entries.size() < mostEntries && !file.cancelled && seen.insert(reference.objectNumber()).second) {
    const Value item = file.resolve(reference);
    if (!item.isDictionary()) return;
    OutlineEntry entry;
    entry.title = textOf(file.get(item, "Title"), 160);
    entry.level = level;
    entry.page = targetOf(file, item, nullptr);
    if (!entry.title.empty()) entries.push_back(std::move(entry));
    collect(file, item, level + 1, entries, seen);
    reference = item["Next"];
  }
}

}  // namespace

std::vector<OutlineEntry> outlineOf(File& file) {
  std::vector<OutlineEntry> entries;
  std::set<uint32_t> seen;
  collect(file, file.get(file.catalog(), "Outlines"), 0, entries, seen);
  const bool leadsAnywhere = std::any_of(entries.begin(), entries.end(), [](const OutlineEntry& entry) { return entry.page >= 0; });
  return leadsAnywhere ? entries : std::vector<OutlineEntry>();
}

std::vector<PageLink> linksOf(File& file, const PageInfo& info) {
  std::vector<PageLink> links;
  const Value notes = file.get(info.dictionary, "Annots");
  for (size_t index = 0; index < notes.size() && links.size() < mostLinks && !file.cancelled; ++index) {
    const Value note = file.at(notes, index);
    if (!file.get(note, "Subtype").isName("Link")) continue;
    PageLink link;
    link.page = targetOf(file, note, &link.address);
    if (link.page < 0 && link.address.empty()) continue;
    const Value corners = file.get(note, "Rect");
    if (corners.size() < 4) continue;
    const float x1 = file.at(corners, 0).toFloat() - info.box.left, y1 = file.at(corners, 1).toFloat() - info.box.bottom;
    const float x2 = file.at(corners, 2).toFloat() - info.box.left, y2 = file.at(corners, 3).toFloat() - info.box.bottom;
    const float width = info.box.width(), height = info.box.height();
    const auto turned = [&](float x, float y) -> std::pair<float, float> {
      switch (info.clockwiseDegrees) {
        case 90:
          return {y, x};
        case 180:
          return {width - x, y};
        case 270:
          return {height - y, width - x};
        default:
          return {x, height - y};
      }
    };
    const auto [ax, ay] = turned(x1, y1);
    const auto [bx, by] = turned(x2, y2);
    link.area.left = std::min(ax, bx);
    link.area.right = std::max(ax, bx);
    link.area.top = std::min(ay, by);
    link.area.bottom = std::max(ay, by);
    links.push_back(std::move(link));
  }
  return links;
}

}  // namespace cyborg::pdf
