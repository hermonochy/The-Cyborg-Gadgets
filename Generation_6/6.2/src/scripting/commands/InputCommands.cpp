#include <algorithm>
#include <cmath>

#include "../ScriptSession.h"

namespace cyborg {

namespace {

// ---- Touch ----

void listen(CommandCall& call, std::atomic<int>& place) {
  const int wanted = call.function(0);
  call.session.onStage([](ScriptStage&) {});
  call.session.releaseLater(place.exchange(wanted));
}

const CommandRegistration touch({"touch", "The finger on the script's picture. Functions given here run while the script waits, in time.sleep(), display.show() or app.run().", true, {
    {"is_down", "", "Whether the screen is being touched.", [](CommandCall& call) { call.give(call.session.touch.isDown.load()); }},
    {"position", "", "Where it was touched last, as (x, y).",
     [](CommandCall& call) {
       const ScriptValue place[] = {CommandCall::checked(scriptNewInteger(call.session.touch.x)), CommandCall::checked(scriptNewInteger(call.session.touch.y))};
       call.give(scriptNewTuple(2, place));
     }},
    {"on_press", "function", "Calls function(x, y) when a finger comes down. None ends it.", [](CommandCall& call) { listen(call, call.session.touch.press); }},
    {"on_move", "function", "Calls function(x, y) while it moves.", [](CommandCall& call) { listen(call, call.session.touch.move); }},
    {"on_release", "function", "Calls function(x, y) when it is lifted.", [](CommandCall& call) { listen(call, call.session.touch.release); }},
    {"on_tap", "function", "Calls function(x, y) after a short touch in one place.", [](CommandCall& call) { listen(call, call.session.touch.tap); }},
    {"on_swipe", "function", "Calls function(direction) after a quick stroke \"left\", \"right\", \"up\" or \"down\".", [](CommandCall& call) { listen(call, call.session.touch.swipe); }},
}});

// ---- Motion ----

struct MotionInput {
  MotionService::Stream stream;
  EventBus::Subscription events;
  lv_timer_t* timer = nullptr;
  int moved = -1, gesture = -1, turned = -1;
  float shakes = 0;
  uint32_t gestureAtMs = 0;
  Vector3 before;
  ~MotionInput() {
    if (timer) lv_timer_delete(timer);
  }
};

MotionInput& motionOf(ScriptSession& session) {
  if (!session.sensors) {
    session.onInterface([&] {
      const auto input = std::make_shared<MotionInput>();
      input->stream = session.system.motion.stream();
      session.sensors = input;
    });
    sleepMs(60);  // Until the sensor has measured something.
  }
  return *std::static_pointer_cast<MotionInput>(session.sensors);
}

void giveVector(CommandCall& call, const Vector3& vector) {
  const ScriptValue parts[] = {CommandCall::checked(scriptNewNumber(vector.x)), CommandCall::checked(scriptNewNumber(vector.y)), CommandCall::checked(scriptNewNumber(vector.z))};
  call.give(scriptNewTuple(3, parts));
}

MotionSample sampleOf(ScriptSession& session) {
  motionOf(session);
  MotionSample sample;
  session.onInterface([&] { sample = session.system.motion.latest(); });
  return sample;
}

double inDegrees(double radian) { return radian * 180 / 3.14159265358979; }

void watchMotion(ScriptSession& session, int milliseconds) {
  session.onInterface([&session, milliseconds] {
    auto input = std::static_pointer_cast<MotionInput>(session.sensors);
    if (input->timer) lv_timer_delete(input->timer);
    input->timer = lv_timer_create(
        [](lv_timer_t* timer) {
          auto* owner = static_cast<ScriptSession*>(lv_timer_get_user_data(timer));
          auto known = std::static_pointer_cast<MotionInput>(owner->sensors);
          const MotionSample sample = owner->system.motion.latest();
          owner->post(known->moved, {static_cast<double>(sample.acceleration.x), static_cast<double>(sample.acceleration.y), static_cast<double>(sample.acceleration.z)}, true);
          const float change = std::fabs(sample.acceleration.x - known->before.x) + std::fabs(sample.acceleration.y - known->before.y) + std::fabs(sample.acceleration.z - known->before.z);
          known->before = sample.acceleration;
          known->shakes = known->shakes * 0.85f + (change > 1.2f ? 1.0f : 0.0f);
          if (known->shakes < 2.5f || uptimeMs() - known->gestureAtMs < 1000) return;
          known->gestureAtMs = uptimeMs();
          known->shakes = 0;
          owner->post(known->gesture, {"shake"});
        },
        static_cast<uint32_t>(milliseconds), &session);
  });
}

const CommandRegistration motion({"motion", "The motion sensor. It is switched on by the first command and off when the script ends.", true, {
    {"acceleration", "", "Acceleration in g as (x, y, z). At rest it shows which way is up.", [](CommandCall& call) { giveVector(call, sampleOf(call.session).acceleration); }},
    {"rotation", "", "Turning speed in degrees per second as (x, y, z).", [](CommandCall& call) { giveVector(call, sampleOf(call.session).rotation); }},
    {"pitch", "", "How far the top edge is raised, in degrees.",
     [](CommandCall& call) {
       const Vector3 a = sampleOf(call.session).acceleration;
       call.give(inDegrees(std::atan2(-a.y, std::sqrt(a.x * a.x + a.z * a.z))));
     }},
    {"roll", "", "How far the watch is tilted to the right, in degrees.",
     [](CommandCall& call) {
       const Vector3 a = sampleOf(call.session).acceleration;
       call.give(inDegrees(std::atan2(a.x, -a.z)));
     }},
    {"orientation", "", "Which way the screen is turned: \"portrait\" or \"landscape\".", [](CommandCall& call) { call.give(call.session.stageWidth() > call.session.stageHeight() ? "landscape" : "portrait"); }},
    {"is_moving", "", "Whether the watch is being moved.",
     [](CommandCall& call) {
       const Vector3 first = sampleOf(call.session).acceleration;
       sleepMs(40);
       const Vector3 second = sampleOf(call.session).acceleration;
       call.give(std::fabs(first.x - second.x) + std::fabs(first.y - second.y) + std::fabs(first.z - second.z) > 0.06f);
     }},
    {"on_motion", "function, rate=20", "Calls function(x, y, z) with the acceleration 1 to 50 times a second. None ends it.",
     [](CommandCall& call) {
       const int rate = static_cast<int>(std::clamp<long long>(call.integer(1, 20), 1, 50)), wanted = call.function(0);
       MotionInput& input = motionOf(call.session);
       call.session.releaseLater(input.moved);
       call.session.onInterface([&] { input.moved = wanted; });
       watchMotion(call.session, 1000 / rate);
     }},
    {"on_gesture", "function", "Calls function(name) with \"shake\" when the watch is shaken, or \"raise\" when the wrist is raised.",
     [](CommandCall& call) {
       const int wanted = call.function(0);
       MotionInput& input = motionOf(call.session);
       ScriptSession& session = call.session;
       session.releaseLater(input.gesture);
       session.onInterface([&] {
         input.gesture = wanted;
         input.events = session.system.events.subscribe([&session, wanted](const Event& event) {
           if (event.type == EventType::MotionGesture) session.post(wanted, {"raise"});
         });
       });
       if (!input.timer) watchMotion(session, 40);
     }},
}});

}  // namespace

}  // namespace cyborg
