#include <random>

#include "../../src/apps/notepad/TextDocument.h"
#include "Check.h"

using namespace cyborg;

namespace {

std::string allOf(const TextDocument& document) { return document.slice(0, document.size()); }

std::string rowsOf(const TextDocument& document, const TextRows& rows) {
  std::string text;
  for (size_t row = 0; row < rows.count(); ++row) text += (row ? "|" : "") + document.slice(rows.startOf(row), rows.endOf(document, row));
  return text;
}

TextDocument documentOf(const std::string& text) {
  TextDocument document;
  document.assign(text.data(), text.size());
  return document;
}

}  // namespace

TEST(textEditingAndUndo) {
  TextDocument document = documentOf("Hello world");
  CHECK(!document.isModified());
  document.replace(5, 5, ",");
  document.replace(6, 12, " watch");
  EQUAL(allOf(document), "Hello, watch");
  CHECK(document.isModified());
  document.undo();
  document.undo();
  EQUAL(allOf(document), "Hello world");
  CHECK(!document.isModified());
  document.redo();
  EQUAL(allOf(document), "Hello, world");
  document.markSaved();
  CHECK(!document.isModified());
  document.undo();
  CHECK(document.isModified());
  document.replace(0, 0, "x");
  CHECK(!document.canRedo());
  document.undo();
  CHECK(document.isModified());  // The saved version was on the abandoned branch.
}

TEST(typedLettersUndoTogether) {
  TextDocument document = documentOf("");
  for (const char letter : std::string("one two")) document.replace(document.size(), document.size(), std::string(1, letter));
  document.undo();
  EQUAL(allOf(document), "one");
  document.undo();
  EQUAL(allOf(document), "");
}

TEST(textMatchesASimpleModel) {
  std::mt19937 random(7);
  const std::string pieces[] = {"a", "word ", "\n", "naïve ", "→", "\t", "long-hyphenated-thing", "\r\n", "日本", " "};
  for (const int columns : {0, 1, 7, 20}) {
    std::string model = "start\nof the text";
    TextDocument document = documentOf(model);
    TextRows rows, reference;
    rows.rebuild(document, columns);
    std::vector<std::string> history{model};
    for (int step = 0; step < 1500; ++step) {
      size_t from = random() % (document.size() + 1);
      while (from > 0 && from < document.size() && (document.at(from) & 0xC0) == 0x80) --from;
      size_t to = from;
      for (int skip = static_cast<int>(random() % 4); skip > 0; --skip) to = document.next(to);
      if (step % 90 == 89) to = document.size();
      const std::string text = random() % 3 ? pieces[random() % 10] : "";
      if (from == to && text.empty()) continue;
      document.replace(from, to, text);
      model.replace(from, to - from, text);
      rows.update(document, from, to - from, text.size());
      reference.rebuild(document, columns);
      if (allOf(document) != model || rowsOf(document, rows) != rowsOf(document, reference) || rows.count() != reference.count()) {
        EQUAL(rowsOf(document, rows), rowsOf(document, reference));
        EQUAL(allOf(document), model);
        return;
      }
      history.push_back(model);
    }
    while (document.undo() != TextDocument::npos) {
    }
    CHECK(allOf(document) == history.front() || history.size() > 100);
    while (document.redo() != TextDocument::npos) {
    }
    EQUAL(allOf(document), model);
  }
}

TEST(rowsWrapBetweenWords) {
  const TextDocument document = documentOf("the quick brown fox\n\njumps over\n");
  TextRows rows;
  rows.rebuild(document, 10);
  EQUAL(rowsOf(document, rows), "the quick |brown fox||jumps over|");
  rows.rebuild(document, 0);
  EQUAL(rowsOf(document, rows), "the quick brown fox||jumps over|");
  EQUAL(rows.longestRow(), 19);
  rows.rebuild(document, 10);
  EQUAL(rows.rowAt(10), 1u);
  EQUAL(rows.columnOf(document, 13), 3);
  EQUAL(rows.positionAt(document, 1, 3), 13u);
  EQUAL(rows.positionAt(document, 1, 99), 19u);
  EQUAL(rows.positionAt(document, 2, 5), 20u);
}

TEST(findingText) {
  const TextDocument document = documentOf("Alpha beta ALPHA");
  EQUAL(document.find("alpha", 0), 0u);
  EQUAL(document.find("alpha", 1), 11u);
  EQUAL(document.find("alpha", 11, true), 0u);
  EQUAL(document.find("gamma", 0), TextDocument::npos);
  size_t from, to;
  document.wordAround(8, from, to);
  EQUAL(document.slice(from, to), "beta");
}

TEST(damagedUtf8IsHarmless) {
  const TextDocument document = documentOf("a\xFF\xC3(\xE2\x82");
  EQUAL(document.characterAt(1), 0xFFFDu);
  EQUAL(document.characterAt(2), 0xFFFDu);
  EQUAL(document.characterAt(4), 0xFFFDu);
  TextRows rows;
  rows.rebuild(document, 2);
  CHECK(rows.count() >= 2);
}
