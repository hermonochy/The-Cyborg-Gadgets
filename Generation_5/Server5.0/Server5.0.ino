// Server 5.0 of The Cyborg Gadgets: storage, time and more for other gadgets, over BLE

#include "src/Console.h"
#include "src/ServerApp.h"

SET_LOOP_TASK_STACK_SIZE(12 * 1024);

static cyborg::ServerApp& server() {
  static cyborg::ServerApp app;
  return app;
}

static cyborg::Console& console() {
  static cyborg::Console console(server());
  return console;
}

void setup() {
#if ARDUINO_USB_CDC_ON_BOOT
  Serial.setTxTimeoutMs(5);  // Nobody may be reading.
#endif
  Serial.begin(115200);
  server().begin();
}

void loop() {
  console().poll();
  server().runOnce();
}
