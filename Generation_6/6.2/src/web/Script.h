#pragma once

#include <atomic>
#include <memory>
#include <string>
#include <utility>

#include "../core/Rtos.h"
#include "Document.h"
#include "Layout.h"
#include "Url.h"

namespace cyborg::web {

// What the scripts of a page may ask of the browser around them, and all they can reach beyond the page itself. Called
// on the task that runs them.
class ScriptHost {
 public:
  struct Request {
    int number = 0;
    Url url;
    std::string method;
    std::string headers;       // One in each line.
    std::string body;
    bool hasBody = false;
    bool sendsCookies = true;
  };
  struct Box {
    int x = 0, y = 0, width = 0, height = 0;  // In CSS pixels from the top of the window.
  };

  virtual ~ScriptHost() = default;
  virtual void fetch(Request request) = 0;                          // Answered with PageScripts::answer().
  virtual void loadScript(NodeId element, const Url& url) = 0;      // Followed by run() and scriptDone().
  virtual void loadSheet(NodeId element, const Url& url) = 0;
  virtual void navigate(const Url& url, bool replaces) = 0;
  virtual void goBack(int steps) = 0;
  virtual void rename(const Url& url) = 0;                          // A new address for the same page.
  virtual void setTitle(const std::string& title) = 0;
  virtual void click(NodeId element) = 0;                           // Does what a click on it does without scripts.
  virtual void submit(NodeId form, NodeId button) = 0;
  virtual void resetForm(NodeId form) = 0;
  virtual void wake(uint32_t milliseconds) = 0;                     // Asks for runTimers() after that time.
  virtual void scrollTo(int top) = 0;
  virtual void log(bool isError, const std::string& text) = 0;
  virtual void tell(const std::string& text) = 0;                   // A message for the reader.
  virtual std::string cookies() = 0;
  virtual void setCookie(const std::string& text) = 0;
  virtual bool boxOf(NodeId element, Box& box) = 0;                 // False when it is nowhere to be seen.
  virtual int scrollTop() = 0;
  virtual int pageHeight() = 0;
  virtual std::string styleOf(NodeId element, std::string_view property) = 0;
  virtual bool pictureSize(NodeId image, ImageSize& size) = 0;
  virtual std::string valueOf(NodeId control) = 0;
  virtual void setValue(NodeId control, const std::string& value) = 0;
  virtual bool isChecked(NodeId control) = 0;
  virtual void setChecked(NodeId control, bool isOn) = 0;
};

struct ScriptLimits {
  size_t memory = 2048 * 1024;
  size_t stack = 60 * 1024;       // Of the calling task's.
  uint32_t longestRunMs = 3000;   // For one script, event or timer.
  uint32_t budgetMs = 15000;      // For all of them together until the reader touches the page again.
  uint32_t mostNodes = 45000;
  std::string userAgent;
};

// Runs the scripts of one page in an interpreter of their own. They see the document and what ScriptHost offers, and
// nothing of the watch. Everything has to be called on one task, whose stack must be large. Changes to the document are
// made while guard is held, because others read it meanwhile.
class PageScripts {
 public:
  struct Engine;
  enum Listening : uint32_t { click = 1, input = 2, change = 4, submit = 8, scroll = 16, key = 32 };

  // Whatever is running ends soon after isCancelled has become true.
  PageScripts(Document& page, Mutex& guard, ScriptHost& browser, const ScriptLimits& scriptLimits, const std::atomic<bool>& isCancelled);
  ~PageScripts();
  PageScripts(const PageScripts&) = delete;
  PageScripts& operator=(const PageScripts&) = delete;

  bool start(const Url& address, const Url& base, const StyleEnvironment& environment);  // False without enough memory.
  void run(NodeId element, std::string_view source, const std::string& name, bool isModule);
  void scriptDone(NodeId element, bool isFine);  // Of one that a script has added.
  void parsed();
  void loaded();
  bool dispatch(NodeId target, const char* type, const std::string& key = "");  // Whether a listener prevented what usually follows.
  void runTimers();
  void answer(int number, const std::string& problem, int status, const std::string& address, const std::string& type, std::string_view text);
  void renew();                                  // The reader is there, so there is time to spend again.

  bool takeChanges() { return std::exchange(hasChanged, false); }
  bool takeStyleChanges() { return std::exchange(hasNewStyles, false); }
  bool isListening(uint32_t events) const { return (listening & events) != 0; }  // Safe on any task.
  size_t bytes() const;

  static bool isRunnable(std::string_view type, bool& isModule);

 private:
  Document& document;
  Mutex& lock;
  ScriptHost& host;
  const ScriptLimits limits;
  const std::atomic<bool>& cancelled;
  std::unique_ptr<Engine> engine;
  bool hasChanged = false, hasNewStyles = false;
  std::atomic<uint32_t> listening{0};
};

}  // namespace cyborg::web
