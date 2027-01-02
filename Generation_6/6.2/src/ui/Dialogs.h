#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "../core/CivilTime.h"
#include "Widgets.h"

// Views that cover the current page until they are answered. Leaving a page closes the ones it opened, so their
// callbacks never outlive it.
namespace cyborg::ui::dialogs {

bool closeTop();  // The back button. False when nothing is open.
void closeAll();  // Counts as dismissing each one.
bool isOpen();

void onDismissal(Action action);  // Runs when the dialog opened last goes away without an answer.

void message(const std::string& title, const std::string& text);
void confirm(const std::string& title, const std::string& text, const std::string& confirmText, bool isDangerous, Action whenConfirmed);

struct Choice {
  const char* icon;
  std::string text;
  Action action;
  bool isDangerous = false;
};
struct ChooseOptions {
  std::string text = "";                   // Explains the choice.
  std::string toggleText = "";             // Adds a switch whose state is kept in toggled.
  std::shared_ptr<bool> toggled = nullptr;
  Action whenDismissed = nullptr;          // For choices that need an answer; otherwise dismissing does nothing.
};
void choose(const std::string& title, std::vector<Choice> choices, const ChooseOptions& options = {});
// Picks one of a list, with the current one marked.
void pick(const std::string& title, const std::vector<std::string>& options, int selected, std::function<void(int)> whenPicked);

struct TextOptions {
  std::string initial;
  std::string placeholder;
  bool isPassword = false;
  size_t longest = 120;
};
void enterText(const std::string& title, const TextOptions& options, std::function<void(const std::string&)> whenEntered);

struct NumberOptions {
  double initial = 0;
  double lowest = 0;
  double highest = 100;
  int decimals = 0;
  std::string unit;
};
void enterNumber(const std::string& title, const NumberOptions& options, std::function<void(double)> whenEntered);

void enterTime(const std::string& title, int hour, int minute, bool use24Hour, std::function<void(int hour, int minute)> whenEntered);
void enterDuration(const std::string& title, uint32_t seconds, std::function<void(uint32_t seconds)> whenEntered);
void enterDate(const std::string& title, int year, int month, int day, std::function<void(int year, int month, int day)> whenEntered);

// Stays open until close() is called. The back button asks to cancel.
class Progress {
 public:
  Progress(const std::string& title, Action whenCancelled);
  void update(const std::string& text, int percent);
  void close();

 private:
  lv_obj_t* root;
  lv_obj_t* detail;
  lv_obj_t* bar;
};

}  // namespace cyborg::ui::dialogs
