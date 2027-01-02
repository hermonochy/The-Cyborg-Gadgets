#pragma once

#include <functional>
#include <string>

#include "../../core/App.h"
#include "BrowserStore.h"
#include "SearchProviders.h"
#include "WebLoader.h"

namespace cyborg {

// What the pages of the browser application share while it is open.
struct BrowserSession {
  explicit BrowserSession(System& owner) : system(owner), store(owner), loader(owner, store), search(owner, store.options) {}

  System& system;
  BrowserStore store;
  WebLoader loader;
  SearchProviders search;
  std::string openAddress;  // Of the page in view, to come back to.

  // What someone typed, as an address or as words to look for.
  web::Url destinationFor(const std::string& typed);
  std::string downloadFolder() const;
  void changed();  // After any change of the options.
  // Saves a file under a free name. Makes the folder when it is missing.
  void download(const WebRequest& request, const std::string& folder, const std::string& name, std::function<void(uint32_t id)> whenStarted = nullptr);
};

}  // namespace cyborg
