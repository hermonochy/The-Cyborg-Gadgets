#include "../unit/Check.h"
#include "Robot.h"

using namespace cyborg;

namespace {
void hear(float frequency) {
  host::state().soundAround = frequency;
  robot::runRealTime(900);
}
}  // namespace

TEST(tunerShowsNotes) {
  robot::start();
  host::state().soundAround = 0;
  robot::open("tuner");
  hear(0);
  robot::screenshot("tuner-quiet");
  CHECK(robot::sees("Play a single note"));
  hear(440);
  robot::screenshot("tuner-in-tune");
  CHECK(robot::sees("In tune") && robot::sees("440.0") && robot::sees("Chromatic, A4 = 440 Hz"));
  hear(452);
  robot::screenshot("tuner-sharp");
  CHECK(robot::sees("Too high  +47 cents"));
  robot::turn(ScreenOrientation::LeftEdgeUp);
  hear(452);
  robot::screenshot("tuner-wide");
  robot::turn(ScreenOrientation::Portrait);

  robot::tapText(icons::settings);
  robot::tapText("Instrument");
  robot::tapText("Violin");
  robot::back();
  hear(655);
  robot::screenshot("tuner-violin");
  CHECK(robot::sees("Target 660.00 Hz") && robot::sees("Too low"));
  robot::tapText(icons::settings);
  robot::screenshot("tuner-settings");
  robot::tapText("Instrument");
  robot::tapText("Clarinet in B♭");
  robot::back();
  hear(466.16f);
  robot::screenshot("tuner-clarinet");
  CHECK(robot::sees("Sounds B♭4") && robot::sees("In tune"));

  // The microphones rest while a tone sounds, and as soon as the tuner is left.
  robot::tapText(icons::volume);
  robot::screenshot("tuner-tone");
  CHECK(!robot::system().audio.isCapturing());
  robot::tapText(icons::play);
  robot::runRealTime(300);
  CHECK(robot::system().audio.isActive(AudioChannel::Media));
  CHECK(!robot::system().audio.isCapturing());
  robot::back();
  robot::runRealTime(1200);
  CHECK(!robot::system().audio.isActive(AudioChannel::Media));
  CHECK(robot::system().audio.isCapturing());
  robot::home();
  robot::run(200);
  CHECK(!robot::system().audio.isCapturing());
  host::state().soundAround = 440;
}
