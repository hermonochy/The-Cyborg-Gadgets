#include "TextDocument.h"

#include <algorithm>
#include <cctype>
#include <cstring>

namespace cyborg {

namespace {

constexpr size_t gapReserve = 4096;
constexpr size_t longestMergedEdit = 40;

bool isContinuation(char byte) { return (byte & 0xC0) == 0x80; }
char lower(char byte) { return byte >= 'A' && byte <= 'Z' ? static_cast<char>(byte + 32) : byte; }
bool isWordCharacter(uint32_t character) { return character >= 0x80 || std::isalnum(static_cast<int>(character)) || character == '_'; }

}  // namespace

// ---- Buffer ----

void TextDocument::assign(const char* text, size_t length) {
  buffer.assign(text, text + length);
  buffer.resize(length + gapReserve);
  gapStart = length;
  gapEnd = buffer.size();
  edits.clear();
  editsApplied = editsSaved = historySize = 0;
  mayMerge = false;
}

void TextDocument::moveGap(size_t position, size_t neededSpace) {
  if (gapLength() < neededSpace) {
    const size_t extra = neededSpace + gapReserve + size() / 16, tail = buffer.size() - gapEnd;
    buffer.resize(buffer.size() + extra);
    std::memmove(buffer.data() + buffer.size() - tail, buffer.data() + gapEnd, tail);
    gapEnd += extra;
  }
  if (position < gapStart) {
    const size_t length = gapStart - position;
    std::memmove(buffer.data() + gapEnd - length, buffer.data() + position, length);
    gapStart -= length;
    gapEnd -= length;
  } else if (position > gapStart) {
    const size_t length = position - gapStart;
    std::memmove(buffer.data() + gapStart, buffer.data() + gapEnd, length);
    gapStart += length;
    gapEnd += length;
  }
}

std::string TextDocument::slice(size_t from, size_t to) const {
  std::string text;
  to = std::min(to, size());
  if (from >= to) return text;
  text.reserve(to - from);
  if (from < gapStart) text.append(buffer.data() + from, std::min(to, gapStart) - from);
  if (to > gapStart) {
    const size_t begin = std::max(from, gapStart);
    text.append(buffer.data() + begin + gapLength(), to - begin);
  }
  return text;
}

LargeVector<char> TextDocument::content() const {
  LargeVector<char> text;
  text.reserve(size());
  text.insert(text.end(), buffer.begin(), buffer.begin() + static_cast<long>(gapStart));
  text.insert(text.end(), buffer.begin() + static_cast<long>(gapEnd), buffer.end());
  return text;
}

// ---- Editing ----

void TextDocument::apply(size_t position, size_t removedLength, const std::string& inserted) {
  moveGap(position, inserted.size());
  gapEnd += removedLength;
  std::copy(inserted.begin(), inserted.end(), buffer.begin() + static_cast<long>(gapStart));
  gapStart += inserted.size();
}

void TextDocument::replace(size_t from, size_t to, const std::string& text) {
  to = std::min(to, size());
  if (from > to || (from == to && text.empty())) return;
  Edit edit{from, slice(from, to), text};
  apply(from, to - from, text);
  record(std::move(edit));
}

void TextDocument::record(Edit edit) {
  while (edits.size() > editsApplied) {
    historySize -= edits.back().removed.size() + edits.back().inserted.size();
    edits.pop_back();
  }
  if (editsSaved > editsApplied) editsSaved = npos;
  historySize += edit.removed.size() + edit.inserted.size();

  // Letters typed one after another are undone together, a word at a time.
  if (mayMerge && !edits.empty() && editsSaved != editsApplied) {
    Edit& last = edits.back();
    const bool isTyping = last.removed.empty() && edit.removed.empty() && edit.position == last.position + last.inserted.size();
    const bool isDeleting = last.inserted.empty() && edit.inserted.empty() && edit.position + edit.removed.size() == last.position;
    if (isTyping && last.inserted.size() < longestMergedEdit && edit.inserted != " " && edit.inserted != "\n") {
      last.inserted += edit.inserted;
      return;
    }
    if (isDeleting && last.removed.size() < longestMergedEdit) {
      last.removed.insert(0, edit.removed);
      last.position = edit.position;
      return;
    }
  }
  mayMerge = edit.inserted.size() + edit.removed.size() <= 4;
  edits.push_back(std::move(edit));
  ++editsApplied;
  while (historySize > historyBytes && edits.size() > 1) {
    historySize -= edits.front().removed.size() + edits.front().inserted.size();
    edits.pop_front();
    --editsApplied;
    editsSaved = editsSaved == 0 || editsSaved == npos ? npos : editsSaved - 1;
  }
}

size_t TextDocument::undo() {
  if (!canUndo()) return npos;
  const Edit& edit = edits[--editsApplied];
  apply(edit.position, edit.inserted.size(), edit.removed);
  mayMerge = false;
  return edit.position + edit.removed.size();
}

size_t TextDocument::redo() {
  if (!canRedo()) return npos;
  const Edit& edit = edits[editsApplied++];
  apply(edit.position, edit.removed.size(), edit.inserted);
  mayMerge = false;
  return edit.position + edit.inserted.size();
}

void TextDocument::markSaved() {
  editsSaved = editsApplied;
  mayMerge = false;
}

// ---- Characters ----

size_t TextDocument::next(size_t position) const {
  const size_t end = size();
  if (position >= end) return end;
  ++position;
  while (position < end && isContinuation(at(position))) ++position;
  return position;
}

size_t TextDocument::previous(size_t position) const {
  if (position == 0) return 0;
  --position;
  while (position > 0 && isContinuation(at(position))) --position;
  return position;
}

uint32_t TextDocument::characterAt(size_t position) const {
  constexpr uint32_t unknown = 0xFFFD;
  if (position >= size()) return 0;
  const auto lead = static_cast<uint8_t>(at(position));
  if (lead < 0x80) return lead;
  const int extra = lead >= 0xF0 && lead < 0xF5 ? 3 : lead >= 0xE0 ? 2 : lead >= 0xC2 ? 1 : 0;
  if (extra == 0 || lead >= 0xF5 || position + extra >= size()) return unknown;
  uint32_t character = lead & (0x3F >> extra);
  for (int index = 1; index <= extra; ++index) {
    const char byte = at(position + index);
    if (!isContinuation(byte)) return unknown;
    character = character << 6 | (byte & 0x3F);
  }
  return character;
}

void TextDocument::wordAround(size_t position, size_t& from, size_t& to) const {
  from = to = std::min(position, size());
  while (from > 0 && isWordCharacter(characterAt(previous(from)))) from = previous(from);
  while (to < size() && isWordCharacter(characterAt(to))) to = next(to);
  if (from == to) to = next(to);
}

bool TextDocument::matches(const std::string& lowerText, size_t position) const {
  for (size_t index = 0; index < lowerText.size(); ++index) {
    if (lower(at(position + index)) != lowerText[index]) return false;
  }
  return true;
}

size_t TextDocument::find(const std::string& text, size_t from, bool backwards) const {
  if (text.empty() || text.size() > size()) return npos;
  std::string wanted = text;
  std::transform(wanted.begin(), wanted.end(), wanted.begin(), lower);
  const size_t last = size() - wanted.size();
  if (backwards) {
    for (size_t position = std::min(from, last + 1); position-- > 0;) {
      if (matches(wanted, position)) return position;
    }
    return npos;
  }
  for (size_t position = from; position <= last; ++position) {
    if (matches(wanted, position)) return position;
  }
  return npos;
}

// ---- Rows ----

int TextRows::widthOf(uint32_t character, int column) {
  if (character == '\t') return tabWidth - column % tabWidth;
  if (character == '\r' || character == '\n' || character == 0xFEFF) return 0;
  return 1;
}

// Lays out whole paragraphs from "from", which starts one, up to "to", which ends one or the document.
void TextRows::layOut(const TextDocument& document, size_t from, size_t to, LargeVector<uint32_t>& rows) {
  size_t rowStart = from, breakAfter = 0;
  int column = 0, columnAtBreak = 0;
  rows.push_back(static_cast<uint32_t>(from));
  for (size_t position = from; position < to;) {
    const uint32_t character = document.characterAt(position);
    const size_t following = document.next(position);
    if (character == '\n') {
      longest = std::max(longest, column);
      if (following <= document.size() && following < to) rows.push_back(static_cast<uint32_t>(following));
      rowStart = breakAfter = following;
      column = columnAtBreak = 0;
      position = following;
      continue;
    }
    const int width = widthOf(character, column);
    if (columns > 0 && column + width > columns && character != ' ') {
      // Break after the last space, or in the middle of a word that is longer than a row.
      const bool hasSpace = breakAfter > rowStart;
      rowStart = hasSpace ? breakAfter : position;
      column = hasSpace ? column - columnAtBreak : 0;
      breakAfter = rowStart;
      columnAtBreak = 0;
      rows.push_back(static_cast<uint32_t>(rowStart));
    }
    column += width;
    position = following;
    if (character == ' ' || character == '\t' || character == '-') {
      breakAfter = position;
      columnAtBreak = column;
    }
  }
  longest = std::max(longest, column);
}

void TextRows::rebuild(const TextDocument& document, int columnCount) {
  columns = columnCount;
  longest = 0;
  starts.clear();
  layOut(document, 0, document.size(), starts);
  if (document.size() > 0 && document.at(document.size() - 1) == '\n') starts.push_back(static_cast<uint32_t>(document.size()));
}

void TextRows::update(const TextDocument& document, size_t from, size_t removed, size_t inserted) {
  // The paragraphs that hold the change, in the new text.
  size_t begin = from, end = from + inserted;
  while (begin > 0 && document.at(begin - 1) != '\n') --begin;
  while (end < document.size() && document.at(end) != '\n') ++end;
  if (end < document.size()) ++end;

  const auto first = std::lower_bound(starts.begin(), starts.end(), static_cast<uint32_t>(begin));
  // Rows after the change keep their contents and only move.
  const size_t oldEnd = end - inserted + removed;
  auto after = std::lower_bound(first, starts.end(), static_cast<uint32_t>(oldEnd));
  LargeVector<uint32_t> fresh;
  layOut(document, begin, end, fresh);
  LargeVector<uint32_t> rest;
  const bool reachesEnd = end == document.size();
  for (; !reachesEnd && after != starts.end(); ++after) rest.push_back(static_cast<uint32_t>(*after - removed + inserted));
  starts.erase(first, starts.end());
  starts.insert(starts.end(), fresh.begin(), fresh.end());
  if (reachesEnd && end > begin && document.at(end - 1) == '\n') starts.push_back(static_cast<uint32_t>(end));
  starts.insert(starts.end(), rest.begin(), rest.end());
}

size_t TextRows::endOf(const TextDocument& document, size_t row) const {
  size_t end = row + 1 < starts.size() ? starts[row + 1] : document.size();
  const size_t start = starts[row];
  if (end > start && document.at(end - 1) == '\n') --end;
  if (end > start && document.at(end - 1) == '\r') --end;
  return end;
}

size_t TextRows::rowAt(size_t position) const {
  const auto after = std::upper_bound(starts.begin(), starts.end(), static_cast<uint32_t>(position));
  return static_cast<size_t>(after - starts.begin()) - 1;
}

int TextRows::columnOf(const TextDocument& document, size_t position) const {
  int column = 0;
  for (size_t cursor = starts[rowAt(position)]; cursor < position; cursor = document.next(cursor)) column += widthOf(document.characterAt(cursor), column);
  return column;
}

size_t TextRows::positionAt(const TextDocument& document, size_t row, int column) const {
  const size_t end = endOf(document, row);
  size_t position = starts[row];
  for (int reached = 0; position < end; position = document.next(position)) {
    const int width = widthOf(document.characterAt(position), reached);
    if (reached + (width + 1) / 2 > column) break;
    reached += width;
  }
  return position;
}

}  // namespace cyborg
