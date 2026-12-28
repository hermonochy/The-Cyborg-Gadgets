#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <string>
#include <vector>

#include "../../core/Memory.h"

namespace cyborg {

// UTF-8 text in a gap buffer: an unused stretch sits where the last edit was, so typing moves no other text.
// Positions are byte offsets. Every change can be undone.
class TextDocument {
 public:
  static constexpr size_t npos = SIZE_MAX;

  void assign(const char* text, size_t length);  // Replaces everything and forgets the history.
  size_t size() const { return buffer.size() - gapLength(); }
  char at(size_t position) const { return buffer[position < gapStart ? position : position + gapLength()]; }
  std::string slice(size_t from, size_t to) const;
  LargeVector<char> content() const;

  void replace(size_t from, size_t to, const std::string& text);
  // Both return where the cursor belongs afterwards, or npos when there is nothing to do.
  size_t undo();
  size_t redo();
  bool canUndo() const { return editsApplied > 0; }
  bool canRedo() const { return editsApplied < edits.size(); }

  bool isModified() const { return editsApplied != editsSaved; }
  void markSaved();

  size_t next(size_t position) const;  // The start of the following character.
  size_t previous(size_t position) const;
  uint32_t characterAt(size_t position) const;  // U+FFFD for bytes that are not valid UTF-8.
  void wordAround(size_t position, size_t& from, size_t& to) const;
  size_t find(const std::string& text, size_t from, bool backwards = false) const;  // Ignores the case of ASCII letters.

 private:
  struct Edit {
    size_t position;
    std::string removed;
    std::string inserted;
  };
  static constexpr size_t historyBytes = 256 * 1024;

  size_t gapLength() const { return gapEnd - gapStart; }
  void moveGap(size_t position, size_t neededSpace);
  void apply(size_t position, size_t removedLength, const std::string& inserted);
  void record(Edit edit);
  bool matches(const std::string& lowerText, size_t position) const;

  LargeVector<char> buffer;
  size_t gapStart = 0;
  size_t gapEnd = 0;
  std::deque<Edit> edits;
  size_t editsApplied = 0;
  size_t editsSaved = 0;  // npos when the saved state can no longer be reached.
  size_t historySize = 0;
  bool mayMerge = false;
};

// Where each row on screen begins. Works in columns because the editor uses a fixed-width font.
class TextRows {
 public:
  static constexpr int tabWidth = 4;

  void rebuild(const TextDocument& document, int columnCount);  // Zero columns: only line breaks end a row.
  // Updates the rows after replace(from, to, text) with inserted = text.size(), touching only the paragraphs involved.
  void update(const TextDocument& document, size_t from, size_t removed, size_t inserted);

  size_t count() const { return starts.size(); }
  size_t startOf(size_t row) const { return starts[row]; }
  size_t endOf(const TextDocument& document, size_t row) const;  // Without the line break.
  size_t rowAt(size_t position) const;
  int columnOf(const TextDocument& document, size_t position) const;
  size_t positionAt(const TextDocument& document, size_t row, int column) const;
  int longestRow() const { return longest; }

  static int widthOf(uint32_t character, int column);

 private:
  void layOut(const TextDocument& document, size_t from, size_t to, LargeVector<uint32_t>& rows);

  LargeVector<uint32_t> starts;
  int columns = 0;
  int longest = 0;
};

}  // namespace cyborg
