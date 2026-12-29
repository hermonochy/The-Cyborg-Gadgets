#include "GameInsides.h"
#undef GameRegistration
#undef private

namespace {
// Keeps the example out of the list of games, but looks at what it registers.
const cyborg::GameInfo* exampleInfo = nullptr;
struct ExampleRegistration {
  explicit ExampleRegistration(cyborg::GameInfo info) { exampleInfo = new cyborg::GameInfo(std::move(info)); }
};
}  // namespace
#define GameRegistration ExampleRegistration
#include "../../docs/CatchGame.cpp"
#undef GameRegistration

using namespace cyborg;

TEST(exampleGameFromTheGuideWorks) {
  CHECK(exampleInfo != nullptr);
  GameBench bench(*exampleInfo, 3);
  bench.session.start();
  bench.run(4);
  CHECK(!bench.game().isOver());
  bench.playAtRandom(200);
  CHECK(bench.game().isOver());
  bench.draw();
}
