#include <cstdlib>
#include <filesystem>

#include "../../src/config/Icons.h"
#include "../../src/media/ImageScaler.h"
#include "../unit/Check.h"
#include "Robot.h"

using namespace cyborg;
namespace fs = std::filesystem;

// Present when the address sanitizer is on.
extern "C" __attribute__((weak)) size_t __sanitizer_get_current_allocated_bytes();

namespace {

size_t allocatedBytes() { return __sanitizer_get_current_allocated_bytes ? __sanitizer_get_current_allocated_bytes() : 0; }

void copyFixtures(const char* folder, std::initializer_list<const char*> names) {
  robot::start();
  fs::remove_all(fs::path("/sdcard") / folder);
  fs::create_directories(fs::path("/sdcard") / folder);
  for (const char* name : names) fs::copy_file(fs::path(MEDIA_FOLDER) / name, fs::path("/sdcard") / folder / name);
}

bool settle() {
  const bool settled = robot::waitFor([] { return !robot::system().workJobs.isBusy() && !robot::system().fileJobs.isBusy(); }, 20000);
  robot::run(300);
  return settled;
}

}  // namespace

TEST(pictures) {
  copyFixtures("Pictures", {"baseline.jpg", "large.jpg", "rotated.jpg", "palette.png", "progressive.jpg", "cut.jpg", "rgb24.bmp"});
  robot::open("images");
  settle();
  CHECK(robot::sees("baseline"));
  robot::screenshot("images-library");
  robot::tapText("large");
  settle();
  settle();
  robot::screenshot("image-large");
  robot::tapText(icons::zoomIn);
  robot::tapText(icons::zoomIn);
  robot::tapText(icons::zoomIn);
  robot::tap(205, 250);  // Hides the controls.
  robot::drag(250, 250, 100, 200);
  robot::screenshot("image-zoomed");
  robot::tap(205, 250);
  robot::tapText(icons::rotate);
  robot::screenshot("image-turned");
  robot::tapText(icons::zoomIn);
  robot::screenshot("image-turned-zoomed");
  for (int step = 0; step < 8; ++step) {
    robot::tapText(icons::next);
    settle();
    robot::screenshot("image-" + std::to_string(step));
  }
  robot::home();
}

TEST(musicKeepsPlaying) {
  copyFixtures("Music", {"cbr.mp3", "vbr.mp3", "stereo16.wav", "truncated.mp3"});
  System& system = robot::system();
  robot::open("music", "/sdcard/Music/cbr.mp3");
  CHECK(robot::waitFor([&] { return system.media.state() == PlaybackState::Playing; }));
  robot::runRealTime(600);
  robot::screenshot("music");
  const uint32_t before = system.media.positionMs();
  CHECK(before > 200 && before < 1500);
  EQUAL(system.media.trackCount(), 4u);
  robot::home();
  robot::runRealTime(400);
  CHECK(system.media.positionMs() > before);  // Still playing without its application.
  robot::system().shell.toggleQuickPanel();
  robot::runRealTime(300);
  robot::screenshot("quickpanel-music");
  robot::back();
  system.media.pause();
  const uint32_t paused = system.media.positionMs();
  robot::runRealTime(300);
  NEAR(system.media.positionMs(), paused, 40);
  system.media.resume();
  system.media.next();
  robot::waitFor([&] { return system.media.state() == PlaybackState::Playing; });
  EQUAL(paths::name(system.media.path()), "stereo16.wav");
  // Runs into the end of the track and on to the next one by itself.
  system.media.seek(system.media.track().durationMs - 300);
  for (int step = 0; step < 40 && paths::name(system.media.path()) == "stereo16.wav"; ++step) robot::runRealTime(100);
  CHECK(paths::name(system.media.path()) != "stereo16.wav");
  // A file that is playing cannot be deleted.
  FileProgress progress;
  const FileError error = system.files.perform(FileAction::Delete, {system.media.path()}, "", progress, nullptr);
  EQUAL(std::string(describe(error)), std::string(describe(FileError::InUse)));
  system.media.stop();
  EQUAL(static_cast<int>(system.media.state()), static_cast<int>(PlaybackState::Stopped));
}

TEST(videoWithSound) {
  copyFixtures("Videos", {"pcm.avi", "mp3.avi", "silent.avi", "converted.avi", "cut.avi", "wrongcodec.avi"});
  System& system = robot::system();
  for (const char* name : {"pcm.avi", "mp3.avi", "silent.avi", "converted.avi"}) {
    robot::open("video", std::string("/sdcard/Videos/") + name);
    CHECK(robot::waitFor([&] { return system.video.state() == VideoState::Playing; }));
    const uint32_t start = system.video.positionMs();
    const auto from = std::chrono::steady_clock::now();
    robot::runRealTime(900);
    const auto passed = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - from).count();
    NEAR(system.video.positionMs() - start, passed, 150);
    CHECK(system.video.statistics().shown > 5);
    robot::screenshot(std::string("video-") + name);
    robot::tapText(icons::pause);
    EQUAL(static_cast<int>(system.video.state()), static_cast<int>(VideoState::Paused));
    system.video.seek(1000);
    robot::runRealTime(300);
    NEAR(system.video.positionMs(), 1000, 120);
    system.video.resume();
    for (int step = 0; step < 60 && system.video.state() == VideoState::Playing; ++step) robot::runRealTime(100);
    EQUAL(static_cast<int>(system.video.state()), static_cast<int>(VideoState::Ended));
    robot::home();
  }
  robot::open("video", "/sdcard/Videos/wrongcodec.avi");
  robot::waitFor([&] { return system.video.state() == VideoState::Failed; });
  robot::run(300);
  robot::screenshot("video-unsupported");
  CHECK(robot::sees("Cannot play this video"));
  robot::home();
}

// The most likely source of trouble on a device with little memory: does anything stay behind?
TEST(applicationsLeaveNothingBehind) {
  copyFixtures("Pictures", {"baseline.jpg", "palette.png"});
  copyFixtures("Videos", {"pcm.avi"});
  System& system = robot::system();
  const auto visitAll = [&] {
    for (const AppDescriptor& descriptor : AppRegistration::all()) {
      robot::open(descriptor.id);
      settle();
      robot::home();
    }
    robot::open("images", "/sdcard/Pictures/baseline.jpg");
    settle();
    robot::open("notepad", "/sdcard/readme.md");
    settle();
    robot::open("video", "/sdcard/Videos/pcm.avi");
    robot::runRealTime(300);
    robot::home();
    robot::system().shell.openLauncher();
    robot::run(300);
    robot::home();
    settle();
  };
  visitAll();
  visitAll();
  const size_t before = robot::interfaceMemory(), heapBefore = allocatedBytes();
  const uint32_t objects = lv_obj_get_child_count_by_type(lv_layer_top(), &lv_obj_class);
  for (int round = 0; round < 5; ++round) visitAll();
  const size_t after = robot::interfaceMemory(), heapAfter = allocatedBytes();
  printf("  after five more rounds: interface memory %zu bytes, was %zu; other memory %zu KB, was %zu\n", after, before, heapAfter / 1024, heapBefore / 1024);
  CHECK(after <= before + 512);
  CHECK(heapAfter <= heapBefore + 16 * 1024);
  EQUAL(lv_obj_get_child_count_by_type(lv_layer_top(), &lv_obj_class), objects);
  CHECK(system.apps.isHome());
}

TEST(videoKeepsItsShape) {
  copyFixtures("Videos", {"pcm.avi", "anamorphic.avi", "tall.avi"});
  System& system = robot::system();
  const auto shape = [&] {
    const VideoFrame frame = system.video.currentFrame();
    return frame.height > 0 ? static_cast<double>(frame.width) / frame.height : 0.0;
  };
  for (const auto& [name, expected] : {std::pair{"pcm.avi", 16.0 / 9}, std::pair{"anamorphic.avi", 16.0 / 9}, std::pair{"tall.avi", 9.0 / 16}}) {
    robot::open("video", std::string("/sdcard/Videos/") + name);
    robot::waitFor([&] { return system.video.state() == VideoState::Playing; });
    robot::runRealTime(400);
    NEAR(shape(), expected, 0.02);
    robot::screenshot(std::string("video-shape-") + name);
    // Turning the watch must neither restart the video nor change its shape.
    const uint32_t before = system.video.positionMs();
    robot::turn(ScreenOrientation::LeftEdgeUp);
    robot::runRealTime(300);
    CHECK(system.video.positionMs() > before);
    NEAR(shape(), expected, 0.02);
    robot::screenshot(std::string("video-wide-") + name);
    robot::turn(ScreenOrientation::Portrait);
    robot::home();
  }
  // The view also changes while the video stands still, and a locked view ends with the page.
  robot::open("video", "/sdcard/Videos/pcm.avi");
  robot::waitFor([&] { return system.video.state() == VideoState::Playing; });
  robot::runRealTime(400);
  robot::tapText(icons::pause);
  const int narrow = system.video.currentFrame().width;
  robot::tapText(icons::rotate);
  robot::runRealTime(300);
  CHECK(isLandscape(system.orientation.current()));
  CHECK(system.video.currentFrame().width > narrow);
  EQUAL(static_cast<int>(system.video.state()), static_cast<int>(VideoState::Paused));
  robot::tapText(icons::more);
  robot::tapText("Picture: fit");
  robot::tapText("Fill: no black bars");
  robot::runRealTime(300);
  EQUAL(system.video.currentFrame().width, layout::width);
  EQUAL(system.video.currentFrame().height, layout::height);
  robot::screenshot("video-fill");
  robot::back();
  CHECK(!isLandscape(system.orientation.current()));
  robot::home();
}

TEST(turningPictures) {
  const uint16_t source[] = {1, 2, 3, 4, 5, 6};  // 3 wide, 2 high
  const auto flat = [&](int degrees, int width, int height) {
    const auto turned = resizeImage(source, 3, 2, degrees, width, height);
    std::string text;
    for (int index = 0; index < width * height; ++index) text += static_cast<char>('0' + turned[static_cast<size_t>(index)]);
    return text;
  };
  EQUAL(flat(0, 3, 2), "123456");
  EQUAL(flat(90, 2, 3), "415263");
  EQUAL(flat(180, 3, 2), "654321");
  EQUAL(flat(270, 2, 3), "362514");
}
