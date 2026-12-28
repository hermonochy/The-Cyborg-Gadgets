#pragma once

#include <functional>
#include <string>

#include "../../core/App.h"

namespace cyborg {

// A single line for typing formulas, with keypads made for them.
class FormulaField {
 public:
  explicit FormulaField(lv_obj_t* parent);

  std::string text() const { return lv_textarea_get_text(area); }
  void setText(const std::string& text);
  void insert(const char* text) { lv_textarea_add_text(area, text); }
  void backspace();  // Removes a whole function name at once.
  void moveCursor(int step);
  void placeCursorAtByte(size_t offset);
  lv_obj_t* root() const { return area; }

  void press(const std::string& key);
  // The next key begins a new formula, or continues from "Ans" when it is an operator.
  void finish() { isFinished = true; }

 private:
  lv_obj_t* area;
  bool isFinished = false;
};

enum class KeypadKind : uint8_t { Calculator, Function, Equation, Inequality };

// Two pages of keys: numbers with common operations, and functions. With whenEquals, "=" calls it instead of being typed.
lv_obj_t* formulaKeypad(lv_obj_t* parent, KeypadKind kind, FormulaField& field, std::function<void()> whenEquals = nullptr);

// A page to enter one formula. check returns what is wrong with it, or nothing.
class FormulaPage : public Page {
 public:
  using Check = std::function<std::string(const std::string&, size_t& errorPosition)>;

  FormulaPage(std::string pageTitle, std::string initialText, KeypadKind keypadKind, Check checkText, std::function<void(const std::string&)> entered)
      : name(std::move(pageTitle)), initial(std::move(initialText)), kind(keypadKind), check(std::move(checkText)), whenEntered(std::move(entered)) {}

  std::string title() const override { return name; }
  void build() override;

 private:
  void submit();

  std::string name;
  std::string initial;
  KeypadKind kind;
  Check check;
  std::function<void(const std::string&)> whenEntered;
  std::unique_ptr<FormulaField> field;
  lv_obj_t* problem = nullptr;
};

}  // namespace cyborg
