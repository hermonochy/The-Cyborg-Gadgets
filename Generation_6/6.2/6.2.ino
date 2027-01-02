#include "src/core/System.h"

// The interface runs on Arduino's loop task. LVGL and the applications need more stack than its usual 8 KB.
SET_LOOP_TASK_STACK_SIZE(18 * 1024);

void setup() {
  Serial.begin(115200);
  if (!psramFound()) {
    for (;;) {
      Serial.println("PSRAM not found. Choose Tools > PSRAM > OPI PSRAM and upload again.");
      delay(2000);
    }
  }
  cyborg::System::instance().begin();
}

void loop() { cyborg::System::instance().run(); }
