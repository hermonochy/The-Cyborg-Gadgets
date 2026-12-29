#include <filesystem>

#include "../../src/media/ImageDecoder.h"
#include "../unit/Check.h"
#include "Robot.h"

using namespace cyborg;
namespace fs = std::filesystem;

namespace {

void prepareCard() {
  robot::start();
  for (const char* folder : {"/sdcard/Drawings", "/sdcard/Recordings", "/sdcard/Pictures"}) fs::remove_all(folder);
  fs::create_directories("/sdcard/Pictures");
}

bool jobsDone() {
  const bool settled = robot::waitFor([] { return !robot::system().workJobs.isBusy() && !robot::system().fileJobs.isBusy(); }, 20000);
  robot::run(200);
  return settled;
}

DecodedImage load(const std::string& path) {
  DecodedImage image;
  const std::atomic<bool> cancelled{false};
  CHECK(decodeImage(robot::system().files, path, image, cancelled) == ImageError::None);
  return image;
}

std::string onlyFileIn(const char* folder) {
  std::string found;
  int count = 0;
  std::error_code missing;
  for (const auto& entry : fs::directory_iterator(folder, missing)) found = entry.path().string(), ++count;
  EQUAL(count, 1);
  return found;
}

void pickTool(const char* name) {
  // The button shows the present tool, so it is found by its place.
  robot::tap(101, 462);
  CHECK(robot::tapText(name));
}

}  // namespace

TEST(drawingAndSaving) {
  prepareCard();
  robot::open("drawing");
  robot::tapText("New, upright");
  robot::drag(60, 160, 350, 170, 300);
  robot::drag(80, 300, 300, 220, 200);
  pickTool("Ellipse");
  robot::drag(120, 220, 300, 340, 200);
  pickTool("Rectangle");
  robot::drag(60, 130, 350, 390, 200);
  pickTool("Fill");
  robot::tap(205, 150);
  robot::screenshot("drawing");
  // Turning keeps the drawing and its shape.
  robot::turn(ScreenOrientation::LeftEdgeUp);
  robot::screenshot("drawing-wide");
  robot::turn(ScreenOrientation::Portrait);

  robot::back();
  CHECK(robot::sees("Save the drawing?"));
  robot::screenshot("drawing-leave");
  robot::tapText(std::string(icons::save) + " Save");
  CHECK(robot::sees("Save here"));
  robot::tapText("Save here");
  CHECK(jobsDone());
  CHECK(robot::sees("New, upright"));  // Back in the menu, because leaving was what the user wanted.
  const std::string saved = onlyFileIn("/sdcard/Drawings");
  const DecodedImage image = load(saved);
  EQUAL(image.width, 410);
  EQUAL(image.height, 502);
  // The stroke is on it, the buttons are not.
  CHECK(image.pixels[165 * 410 + 200] != 0);
  EQUAL(image.pixels[40 * 410 + 205], 0);
  EQUAL(image.pixels[462 * 410 + 205], 0);

  // From the file manager, through the picture viewer's menu entry.
  robot::open("files", "/sdcard/Drawings");
  jobsDone();
  robot::holdText("Drawing 2026");
  robot::screenshot("files-edit");
  CHECK(robot::tapText("Edit"));
  jobsDone();
  EQUAL(std::string(robot::system().apps.currentId()), std::string("drawing"));
  pickTool("Line");
  robot::drag(60, 420, 350, 420, 200);
  robot::home();  // Without saving: a draft has to remain.
  CHECK(jobsDone());
  robot::open("drawing");
  CHECK(jobsDone());
  robot::screenshot("drawing-recovered");
  robot::tapText(icons::more);
  CHECK(robot::sees(paths::name(saved)));
  robot::tapText(std::string(icons::save) + " Save");
  CHECK(jobsDone());
  CHECK(load(saved).pixels[420 * 410 + 200] != 0);
  robot::home();
}

TEST(photosAreEditedAsCopies) {
  prepareCard();
  fs::copy_file(fs::path(MEDIA_FOLDER) / "baseline.jpg", "/sdcard/Pictures/photo.jpg");
  robot::open("drawing", "/sdcard/Pictures/photo.jpg");
  CHECK(jobsDone());
  robot::drag(100, 250, 300, 260, 200);
  robot::screenshot("drawing-photo");
  robot::tapText(icons::undo);
  robot::tapText(icons::redo);
  robot::tapText(icons::more);
  robot::tapText(std::string(icons::save) + " Save");
  CHECK(robot::sees("photo edited.png"));
  robot::tapText("Save here");
  CHECK(jobsDone());
  EQUAL(load("/sdcard/Pictures/photo edited.png").width, 641);
  CHECK(fs::file_size("/sdcard/Pictures/photo.jpg") == fs::file_size(fs::path(MEDIA_FOLDER) / "baseline.jpg"));
  robot::home();
}

TEST(drawingWithoutACard) {
  prepareCard();
  robot::open("drawing");
  robot::tapText("New, wide");
  robot::drag(60, 200, 300, 260, 200);
  host::state().cardInserted = false;
  for (int probe = 0; probe < 4; ++probe) robot::system().fileJobs.submit([] { robot::system().files.pollCard(); });
  jobsDone();
  CHECK(!robot::system().files.isCardAvailable());
  robot::tapText(icons::more);
  robot::tapText(std::string(icons::save) + " Save");
  CHECK(robot::sees("/flash/files/Drawings"));
  robot::tapText("Save here");
  CHECK(jobsDone());
  CHECK(fs::exists("/flash/files/Drawings") && !fs::is_empty("/flash/files/Drawings"));
  host::state().cardInserted = true;
  robot::system().fileJobs.submit([] { robot::system().files.pollCard(); });
  jobsDone();
  robot::home();
}

TEST(recordingInTheBackground) {
  prepareCard();
  System& system = robot::system();
  host::state().fastAudio = false;
  robot::open("recorder");
  jobsDone();
  robot::screenshot("recorder");
  robot::tapText(icons::record);
  EQUAL(static_cast<int>(system.recorder.state()), static_cast<int>(RecorderState::Recording));
  robot::runRealTime(900);
  robot::screenshot("recorder-running");
  // Other applications, a full-screen page and a dark screen in between.
  robot::home();
  robot::runRealTime(200);
  robot::screenshot("recorder-home");
  CHECK(system.power.sleepObstacle() != nullptr);
  system.power.turnScreenOff();
  robot::runRealTime(300);
  system.power.turnScreenOn();
  robot::runRealTime(100);
  EQUAL(static_cast<int>(system.recorder.state()), static_cast<int>(RecorderState::Recording));
  robot::tap(205, 20);  // The indicator leads back.
  robot::run(300);
  EQUAL(std::string(system.apps.currentId()), std::string("recorder"));
  robot::tapText(icons::pause);
  EQUAL(static_cast<int>(system.recorder.state()), static_cast<int>(RecorderState::Paused));
  const uint32_t paused = system.recorder.elapsedMs();
  robot::runRealTime(300);
  NEAR(system.recorder.elapsedMs(), paused, 100);
  robot::tapText(icons::record, 1);
  robot::runRealTime(200);
  robot::tapText(icons::stop);
  robot::screenshot("recorder-saved");
  CHECK(robot::sees("Saved to /sdcard/Recordings"));
  robot::tapText("Rename");
  for (int step = 0; step < 40; ++step) robot::pressKeypad(icons::backspace);
  robot::typeText("Idea");
  robot::pressKeypad(icons::enter);
  robot::run(300);
  CHECK(fs::exists("/sdcard/Recordings/Idea.wav"));
  robot::tapText("Done");
  robot::tapText(icons::list);
  jobsDone();
  CHECK(robot::sees("Idea"));
  robot::screenshot("recorder-list");
  robot::tapText("Idea");
  robot::tapText("Play");
  CHECK(robot::waitFor([&] { return system.media.state() == PlaybackState::Playing; }));
  EQUAL(std::string(system.apps.currentId()), std::string("music"));
  CHECK(system.media.track().durationMs > 1200);
  system.media.stop();
  robot::open("recorder");
  robot::tapText(icons::tune);
  robot::screenshot("recorder-settings");
  robot::home();
}
