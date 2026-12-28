#include <filesystem>
#include <fstream>

#include "../../src/config/Icons.h"
#include "../unit/Check.h"
#include "Robot.h"

using namespace cyborg;
namespace fs = std::filesystem;

namespace {

const fs::path card = "/sdcard";

void put(const fs::path& path, const std::string& content) {
  fs::create_directories(path.parent_path());
  std::ofstream(path, std::ios::binary) << content;
}

std::string contentOf(const fs::path& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), {}};
}

void settle() {
  robot::waitFor([] { return !robot::system().fileJobs.isBusy(); });
  robot::run(300);
}

void prepareCard() {
  robot::start();
  for (const auto& entry : fs::directory_iterator(card)) fs::remove_all(entry);
  put(card / "Projects" / "plan.txt", "Step one\nStep two\n");
  put(card / "Projects" / "parts" / "list.csv", "resistor,10\nled,4\n");
  put(card / "Projects" / "data.bin", std::string("\0\1\2", 3));
  put(card / "Backup" / "plan.txt", "Old plan");
  put(card / "readme.md", "# Cyborg gadgets\n\nA watch that runs its own software. This line is long enough to need wrapping on a small round-cornered screen.\n");
  for (int index = 0; index < 60; ++index) put(card / "Many" / ("file " + std::to_string(index) + ".txt"), "text");
}

void openCard() {
  robot::open("files");
  while (!robot::sees("Choose a storage")) robot::back();
  robot::tapText("SD card");
  settle();
}

}  // namespace

TEST(browsingFiles) {
  prepareCard();
  openCard();
  CHECK(robot::sees("Projects"));
  robot::screenshot("files");
  robot::tapText("Many");
  settle();
  robot::drag(200, 400, 200, 150);
  robot::screenshot("files-many");
  CHECK(!robot::sees("file 0.txt"));
  robot::back();
  settle();
  robot::holdText("Projects");
  robot::screenshot("files-menu");
  robot::tapText("Properties");
  settle();
  CHECK(robot::sees("3 files, 1 folder, "));
  robot::screenshot("files-properties");
  robot::back();
  settle();
  robot::tapText("Projects");
  settle();
  robot::tapText("data.bin");
  CHECK(robot::sees("No application opens .bin files."));
  robot::screenshot("files-unsupported");
  robot::home();
}

TEST(copyingWithConflicts) {
  prepareCard();
  openCard();
  robot::tapText("Projects");
  settle();
  robot::holdText("plan.txt");
  robot::tapText("Copy");
  robot::back();
  settle();
  robot::tapText("Backup");
  settle();
  robot::tapText(icons::more);
  robot::screenshot("files-folder-menu");
  robot::tapText("Paste: 1 item");
  robot::waitFor([] { return robot::sees("Already exists"); });
  robot::run(300);
  robot::screenshot("files-conflict");
  EQUAL(contentOf(card / "Backup" / "plan.txt"), "Old plan");
  robot::tapText("Keep both");
  settle();
  EQUAL(contentOf(card / "Backup" / "plan.txt"), "Old plan");
  EQUAL(contentOf(card / "Backup" / "plan (2).txt"), "Step one\nStep two\n");

  robot::tapText(icons::more);
  robot::tapText("Paste: 1 item");
  robot::waitFor([] { return robot::sees("Already exists"); });
  robot::run(300);
  robot::back();  // Dismissing cancels.
  settle();
  EQUAL(contentOf(card / "Backup" / "plan.txt"), "Old plan");
  robot::tapText(icons::more);
  robot::tapText("Paste: 1 item");
  robot::waitFor([] { return robot::sees("Already exists"); });
  robot::run(300);
  robot::tapText("Replace it");
  settle();
  EQUAL(contentOf(card / "Backup" / "plan.txt"), "Step one\nStep two\n");

  // Leaving with the question still open must not leave the file task waiting.
  robot::tapText(icons::more);
  robot::tapText("Paste: 1 item");
  robot::waitFor([] { return robot::sees("Already exists"); });
  robot::home();
  CHECK(robot::waitFor([] { return !robot::system().fileJobs.isWorking(); }));
}

TEST(deletingNeedsConfirmation) {
  prepareCard();
  openCard();
  robot::holdText("Projects");
  robot::tapText("Delete");
  settle();
  CHECK(robot::sees("With everything inside: 3 files"));
  robot::screenshot("files-delete");
  robot::tapText("Cancel");
  settle();
  CHECK(fs::exists(card / "Projects" / "plan.txt"));
  robot::holdText("Projects");
  robot::tapText("Delete");
  settle();
  robot::tapText("Delete everything");
  settle();
  CHECK(!fs::exists(card / "Projects"));
  CHECK(!robot::sees("Projects"));

  // Several at once, moved with cut and paste.
  robot::tapText("Many");
  settle();
  robot::holdText("file 2.txt");
  robot::tapText("Select");
  robot::tapText("file 3.txt");
  robot::screenshot("files-selecting");
  CHECK(robot::sees("2 selected"));
  robot::tapText(icons::more);
  robot::tapText("Cut");
  robot::back();
  settle();
  robot::tapText("Backup");
  settle();
  robot::tapText(icons::more);
  robot::tapText("Move here: 2 items");
  settle();
  CHECK(fs::exists(card / "Backup" / "file 3.txt"));
  CHECK(!fs::exists(card / "Many" / "file 3.txt"));
  robot::home();
}

TEST(namingAndSearching) {
  prepareCard();
  openCard();
  robot::tapText(icons::more);
  robot::tapText("New folder");
  robot::typeText("Photos");
  robot::tapText(icons::check);
  settle();
  CHECK(fs::is_directory(card / "Photos"));
  robot::tapText(icons::search);
  robot::typeText("list");
  robot::tapText(icons::check);
  settle();
  CHECK(robot::sees("list.csv"));
  robot::screenshot("files-search");
  robot::tapText("list.csv");
  settle();
  settle();
  CHECK(robot::sees("• ") || robot::sees("list.csv"));
  EQUAL(std::string(robot::system().apps.currentId()), "notepad");
  robot::back();
  settle();
  EQUAL(std::string(robot::system().apps.currentId()), "files");
  CHECK(robot::sees("/sdcard/Projects/parts"));
  robot::home();
}

TEST(cardRemoval) {
  prepareCard();
  openCard();
  robot::tapText("Projects");
  settle();
  host::state().cardInserted = false;
  robot::run(16000);
  settle();
  CHECK(robot::sees("Choose a storage"));
  host::state().cardInserted = true;
  robot::system().power.noteActivity();  // Cards are only looked for while the screen is on.
  robot::run(9000);
  settle();
  CHECK(robot::sees("SD card"));
  robot::home();
}

TEST(editingText) {
  prepareCard();
  robot::open("notepad", "/sdcard/readme.md");
  settle();
  robot::screenshot("notepad-reading");
  robot::tap(250, 113);
  robot::typeText(" OS");
  robot::screenshot("notepad-typing");
  CHECK(robot::sees("• read"));
  robot::tapText(icons::undo);
  robot::tapText(icons::redo);
  robot::hold(120, 180);
  robot::screenshot("notepad-selection");
  robot::tapText(icons::cut);
  robot::tapText(icons::check);
  robot::back();
  CHECK(robot::sees("Save changes?"));
  robot::screenshot("notepad-leave");
  EQUAL(contentOf(card / "readme.md").substr(0, 16), "# Cyborg gadgets");
  robot::tapText("Save", 1);
  settle();
  settle();
  const std::string saved = contentOf(card / "readme.md");
  CHECK(saved.find(" OS") != std::string::npos);
  CHECK(robot::system().apps.isHome());
}

TEST(newNoteSurvivesTheHomeButton) {
  prepareCard();
  robot::open("notepad");
  robot::screenshot("notepad");
  robot::tapText("New note");
  robot::typeText("Buy solder");
  robot::home();
  settle();
  robot::open("notepad");
  settle();
  CHECK(robot::sees("• New note"));
  robot::tapText(icons::more);
  robot::tapText("Save", 1);
  robot::run(300);
  CHECK(robot::sees("Buy solder.txt"));
  settle();
  robot::screenshot("notepad-save-as");
  robot::tapText("Save here");
  settle();
  settle();
  EQUAL(contentOf(card / "Buy solder.txt"), "Buy solder");
  CHECK(robot::sees("Buy solder.txt"));
  robot::back();
  robot::home();
}

TEST(largeAndBinaryFilesAreReadOnly) {
  prepareCard();
  std::string big;
  while (big.size() < 1300 * 1024) big += "Line " + std::to_string(big.size()) + " of a very long log file\n";
  put(card / "big.log", big);
  robot::open("notepad", "/sdcard/big.log");
  settle();
  robot::run(3000);
  robot::tapText(icons::more);
  CHECK(!robot::sees("Save as"));
  robot::tapText("Next part");
  settle();
  robot::run(300);
  robot::screenshot("notepad-large");
  robot::tap(200, 200);
  CHECK(!robot::sees(icons::undo));
  EQUAL(contentOf(card / "big.log").size(), big.size());
  robot::home();
}
