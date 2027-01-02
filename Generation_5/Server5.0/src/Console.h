#pragma once

#include <functional>
#include <string>

#include "ServerApp.h"

namespace cyborg {

// Commands over the USB cable, for setting the server up before any gadget knows it. "help" lists them.
class Console {
 public:
  explicit Console(ServerApp& app) : app(app) {}
  void poll();
  void run(const std::string& line);  // Also used by the tests.

 private:
  using Answer = void (Console::*)(const std::string&);

  void help();
  void info();
  void listGadgets();
  void listNetworks();
  void listSettings();
  void listTime();
  void wifi(const std::string& rest);
  void nameEntered(const std::string& text);
  void passwordEntered(const std::string& text);
  void set(const std::string& rest);
  void gadget(const std::string& rest);
  void ask(const char* question, Answer answer);
  void say(const char* format, ...) __attribute__((format(printf, 2, 3)));

  ServerApp& app;
  std::string line, networkName;
  Answer expected = nullptr;
};

}  // namespace cyborg
