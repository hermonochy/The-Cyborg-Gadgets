#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "../../src/config/Icons.h"
#include "../unit/Check.h"
#include "Robot.h"

using namespace cyborg;
namespace fs = std::filesystem;

namespace {

const fs::path example = "/flash/files/Documents/PDF example.pdf";

bool settle() {
  bool settled = false;
  for (int round = 0; round < 3; ++round) {
    settled = robot::waitFor([] { return !robot::system().deepJobs.isBusy() && !robot::system().fileJobs.isBusy(); }, 20000);
    robot::run(100);
  }
  return settled;
}

uint16_t pixel(int x, int y) { return host::state().screen[static_cast<size_t>(y) * 410 + x]; }
int brightPixels() {
  return static_cast<int>(std::count_if(host::state().screen.begin(), host::state().screen.end(), [](uint16_t value) { return (value >> 5 & 63) > 55; }));
}

}  // namespace

TEST(readingPdfFiles) {
  robot::start();
  CHECK(robot::waitFor([] { return fs::exists(example); }));
  // From the file explorer.
  robot::open("files", "/flash/files/Documents");
  CHECK(robot::waitFor([] { return robot::sees("PDF example"); }));
  robot::tapText("PDF example");
  CHECK(settle());
  robot::screenshot("pdf-first");
  CHECK(robot::sees("1 / 4"));
  CHECK(brightPixels() > 80000);  // White paper
  // Move, and hide the controls.
  robot::drag(205, 400, 205, 100, 300);
  robot::run(1500);
  settle();
  robot::tap(205, 250);
  robot::run(600);
  robot::run(1500);
  robot::screenshot("pdf-second");
  robot::tap(205, 250);
  robot::run(600);
  // Closer, in steps and by tapping twice.
  robot::tapText(icons::zoomIn);
  robot::tapText(icons::zoomIn);
  settle();
  robot::screenshot("pdf-closer");
  robot::drag(300, 300, 100, 250, 200);
  robot::run(1000);
  settle();
  robot::screenshot("pdf-moved");
  robot::tapTwice(200, 250);
  settle();
  robot::screenshot("pdf-tapped-twice");
  // To a page by its number.
  robot::tapText(icons::more);
  robot::screenshot("pdf-menu");
  robot::tapText("Go to page");
  robot::screenshot("pdf-go-to-page");
  robot::pressKeypad("3");
  robot::tapText(icons::check);
  robot::run(300);
  settle();
  robot::screenshot("pdf-third");
  CHECK(robot::sees("3 / 4"));
  robot::turn(ScreenOrientation::LeftEdgeUp);
  settle();
  CHECK(robot::sees("3 / 4"));
  robot::screenshot("pdf-third-wide");
  robot::tapText(icons::more);
  robot::tapText("Fit the page");
  settle();
  robot::screenshot("pdf-third-whole");
  robot::turn(ScreenOrientation::Portrait);
  settle();
  // The contents
  robot::tapText(icons::more);
  robot::tapText("Contents");
  robot::run(300);
  robot::screenshot("pdf-contents");
  robot::tapText("A picture and a table");
  robot::run(500);
  settle();
  CHECK(robot::sees("4 / 4"));
  robot::screenshot("pdf-fourth");
  robot::home();
  // It goes on where the reader was.
  robot::open("pdf", example.string());
  CHECK(settle());
  CHECK(robot::sees("4 / 4"));
  robot::home();
}

TEST(pdfLinksWork) {
  robot::start();
  robot::system().store.save("reading", JsonDocument());
  robot::open("pdf", example.string());
  CHECK(settle());
  robot::tapText(icons::more);
  robot::tapText("Fit the page");
  settle();
  robot::screenshot("pdf-whole");
  // Both links stand in the lower left part, about 71 and 76 percent down.
  const auto place = [](float down) { return static_cast<int>(40 + down * 420); };
  bool followed = false;
  for (float down = 0.66f; down < 0.76f && !followed; down += 0.01f) {
    robot::tap(120, place(down));
    robot::run(700);
    settle();
    followed = robot::sees("3 / 4");
  }
  CHECK(followed);
  robot::home();
}

TEST(brokenPdfFiles) {
  robot::start();
  fs::create_directories("/sdcard/Documents");
  std::stringstream text;
  text << std::ifstream(example, std::ios::binary).rdbuf();
  const std::string whole = text.str();
  std::ofstream("/sdcard/Documents/Cut.pdf", std::ios::binary) << whole.substr(0, whole.size() / 2);
  std::ofstream("/sdcard/Documents/Notes.pdf") << "Only text with the wrong name";
  std::ofstream("/sdcard/Documents/Empty.pdf") << "";
  std::ofstream("/sdcard/Documents/Header.pdf") << "%PDF-1.7\nnothing more";
  robot::open("pdf");
  settle();
  robot::run(500);
  robot::screenshot("pdf-library");
  CHECK(robot::sees("Header") && robot::sees("PDF example"));
  for (const char* name : {"Notes", "Empty", "Header"}) {
    robot::open("pdf", std::string("/sdcard/Documents/") + name + ".pdf");
    CHECK(settle());
    robot::screenshot(std::string("pdf-broken-") + name);
    CHECK(robot::sees("Cannot open this document"));
  }
  robot::open("pdf", "/sdcard/Documents/Cut.pdf");  // What is left of it can be read, or it is refused.
  CHECK(settle());
  robot::screenshot("pdf-broken-Cut");
  robot::open("pdf", "/sdcard/Documents/Gone.pdf");
  CHECK(settle());
  CHECK(robot::sees("Cannot open this document"));
  robot::home();
  fs::remove_all("/sdcard/Documents");
}

TEST(pdfViewerLeavesNothingBehind) {
  robot::start();
  size_t before = 0, beforeElsewhere = 0;
  for (int round = 0; round < 6; ++round) {
    robot::open("pdf", example.string());
    if (round % 2) settle();  // Half of the time it is closed while it still draws.
    robot::home();
    settle();
    if (round == 1) before = robot::interfaceMemory(), beforeElsewhere = robot::otherMemory();
  }
  CHECK(robot::interfaceMemory() <= before + 512);
  CHECK(robot::otherMemory() <= beforeElsewhere + 4096);
}
