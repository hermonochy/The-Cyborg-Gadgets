#pragma once

// For tests that look inside a game: such a test includes the game's .cpp file itself. This header replaces the
// registration, so that the copy does not appear in the list of games a second time.

#include <deque>
#include <functional>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "GameBench.h"

struct NotRegistered {
  explicit NotRegistered(const cyborg::GameInfo&) {}
};
#define GameRegistration NotRegistered
#define private public
