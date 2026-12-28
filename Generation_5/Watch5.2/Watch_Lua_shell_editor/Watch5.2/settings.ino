// Includes: Settings, tuneButtonVals, Prefs, Debug, save btn vals, chip stats

#include <esp_system.h>
#include <esp_cpu.h>
#include <esp_chip_info.h>
#include <esp_flash.h>
#include <esp_spi_flash.h>
#include <rom/rtc.h>

int *btnRefs[] = {&btn1, &btn2, &btn3, &btn4, &btn5, &btn6, &btn7, &btn8};
const int *defBtnRefs[] = {&defBtn1, &defBtn2, &defBtn3, &defBtn4, &defBtn5, &defBtn6, &defBtn7, &defBtn8};

const char *labels[] = {"Btn 1", "Btn 2", "Btn 3", "Btn 4", "Btn 5", "Btn 6", "Btn 7", "Btn 8"};

void settings() {
  while (true) {
    display.fillScreen(colourBG);
    display.fillRoundRect(5, 5, 3, 10, 1, PURPLE);
    display.setTextSize(1);
    display.setTextColor(colourTEXT);
    display.setCursor(13, 6);
    display.print("SETTINGS");
    display.setTextColor(muted);
    display.setCursor(119, 6);
    display.print("MENU");
    display.fillRoundRect(4, 21, 152, 53, 7, surface);
    display.fillRoundRect(9, 26, 142, 12, 4, surfaceHi);
    display.setTextColor(PURPLE);
    display.setCursor(15, 28);
    display.print("1");
    display.setTextColor(colourTEXT);
    display.setCursor(29, 28);
    display.print("Tune buttons");
    display.setTextColor(muted);
    display.setCursor(15, 41);
    display.print("2 Preferences");
    display.setCursor(91, 41);
    display.print("3 Debug");
    display.setCursor(15, 53);
    display.print("5 Buttons");
    display.setCursor(91, 53);
    display.print("6 Display");
    display.setTextColor(PURPLE);
    display.setCursor(15, 65);
    display.print("4 / 8  BACK");
    display.display();
    delay(50);

    if (button_is_pressed(btn1)) tuneButtonVals();
    else if (button_is_pressed(btn2)) prefs();
    else if (button_is_pressed(btn3)) debug();
    else if (button_is_pressed(btn4)) break;//chipStats();
    else if (button_is_pressed(btn5)) btnSettings();
    else if (button_is_pressed(btn6)) TFTSettings();
    else if (button_is_pressed(btn8, true)) return;
  }
}

// Similar in purpose to buttonOffset, but specific for every button
void tuneButtonVals() {
  // ensure no mis-measurements
  while (a_button_is_pressed()) {}
  const int sampleCount = 175;
  int samples[sampleCount];

  for (int i = 0; i < 8; i++) {
    display.fillScreen(colourBG);
    display.setTextSize(2);
    display.setCursor(0, 30);
    display.print("Push ");
    display.print(labels[i]);
    display.display();
    while (!a_button_is_pressed()) delay(50);

    for (int s = 0; s < sampleCount; s++) {
      samples[s] = analogRead(buttonPin); 
      delay(1); 
    }
    for (int x = 0; x < sampleCount - 1; x++) {
      for (int y = 0; y < sampleCount - x - 1; y++) {
        if (samples[y] > samples[y + 1]) {
          int temp = samples[y];
          samples[y] = samples[y + 1];
          samples[y + 1] = temp;
        }
      }
    }
    *btnRefs[i] = samples[sampleCount/2];

    display.fillScreen(colourBG);
    display.setCursor(0, 30);
    display.print(labels[i]);
    display.print(" Set");
    display.display();

    while(a_button_is_pressed()) delay(50);
  }
}

int rotation = 3;
void prefs() {
  int settingIndex = 0;
  bool displayOff = false;
  while(!button_is_pressed(btn8, true)){
    display.fillScreen(colourBG);
    display.setTextSize(2);
    display.setCursor(0,0);
    display.print(settingFuncs[settingIndex]);

    display.setTextSize(1);
    display.setCursor(0,20);

    switch(settingIndex) {
      case 0:
        display.print(analogRead(buttonPin));
        display.setCursor(0,36);
        display.print(buttonOffset);
        display.setCursor(0,48);
        display.print(buttonValRange);
        if(button_is_pressed(btn2, false)) {
          buttonOffset++;
        }
        else if(button_is_pressed(btn1, false)) {
          buttonOffset--;
        }
        if(button_is_pressed(btn5, false)) {
          buttonValRange++;
        }
        else if(button_is_pressed(btn4, false)) {
          buttonValRange--;
        }
        else if(button_is_pressed(btn4)) buttonOffset = 0;
        break;
      case 1:
        display.print("Blk 1: ");
        display.print(blinkTime1);
        display.print("us");
        display.setCursor(0,40);
        display.print("Func1: ");
        display.print(Func1);
        if(button_is_pressed(btn1)) {
          blinkTime1 *= 2;
          if(blinkTime1 > 5000000) blinkTime1 = 5000000;
        }
        if(button_is_pressed(btn2)) {
          blinkTime1 /= 2;
          if(blinkTime1 < 1) blinkTime1 = 1;
        }
        if(button_is_pressed(btn4)) {
          Func1--;
          if(Func1 < 0) Func1 = 10;
        }
        if(button_is_pressed(btn4, true)) {
          Func1++;
          if(Func1 > 10) Func1 = 0;
        }
        break;
      case 2:
        display.print("Blk 2: ");
        display.print(blinkTime2);
        display.print("us");
        display.setCursor(0,40);
        display.print("Func2: ");
        display.print(Func2);
        if(button_is_pressed(btn1)) {
          blinkTime2 *= 2;
          if(blinkTime2 > 5000000) blinkTime2 = 5000000;
        }
        if(button_is_pressed(btn2)) {
          blinkTime2 /= 2;
          if(blinkTime2 < 1) blinkTime2 = 1;
        }
        if(button_is_pressed(btn4)) {
        Func2--;
        if(Func2 < 0) Func1 = 10;
      }
      if(button_is_pressed(btn4, true)) {
        Func2++;
        if(Func2 > 10) Func2 = 0;
      }
        break;
      case 3:
      display.print(Func3);
      if(button_is_pressed(btn1)) {
        Func3--;
        if(Func3 < 0) Func3 = 10;
      }
      if(button_is_pressed(btn2, true)) {
        Func3++;
        if(Func3 > 10) Func3 = 0;
      }
        break;
    }
    display.display();
    delay(100);
    if(button_is_pressed(btn4, true)) {
      settingIndex = (settingIndex + 1) % numSettings;
    }
  }
}

void debug() {
  int posY;
  while (true) {
    display.fillScreen(colourBG);
    display.setTextSize(1);
    display.setCursor(0, 0);
    display.print("ADC: ");
    display.print(analogRead(buttonPin));
    for (int i = 0; i < 8;i++) {
      posY = 12 + i*8;
      display.setCursor(0, posY);
      display.print(labels[i]);
      display.print(": ");
      display.print(*btnRefs[i]);
      display.setCursor(90, posY);
      display.print("(");
      if (*defBtnRefs[i]-*btnRefs[i] > 0) display.print("+"); 
      display.print(*defBtnRefs[i]-*btnRefs[i]);
      display.print(")");
    }
    display.display();
    // TODO: an alternative needs to be found here:
    if (button_is_pressed(btn8, true)) {
      return;
    }
    delay(100);
  }
}
/*
void chipStats() {
  char lines[12][36];
  int n = 0;
  snprintf(lines[n++], 36, "ESP32C3 Chip Info:");
  snprintf(lines[n++], 36, "Board: %s", ARDUINO_BOARD);
  snprintf(lines[n++], 36, "CPU MHz: %d", getCpuFrequencyMhz());
  snprintf(lines[n++], 36, "Flash: %luKB", ESP.getFlashChipSize() / 1024);
  snprintf(lines[n++], 36, "Sketch: %luKB", ESP.getSketchSize() / 1024);
  snprintf(lines[n++], 36, "Free Sketch: %luKB", ESP.getFreeSketchSpace() / 1024);

  uint64_t mac64 = ESP.getEfuseMac();
  snprintf(lines[n++], 36,
    "MAC: %02X:%02X:%02X:%02X:%02X:%02X",
    (uint8_t)(mac64>>40), (uint8_t)(mac64>>32), (uint8_t)(mac64>>24),
    (uint8_t)(mac64>>16), (uint8_t)(mac64>>8), (uint8_t)mac64);

  snprintf(lines[n++], 36, "Heap: %lu", ESP.getFreeHeap());
  snprintf(lines[n++], 36, "Min Heap: %lu", ESP.getMinFreeHeap());
  snprintf(lines[n++], 36, "Chip Rev: %d", ESP.getChipRevision());
  snprintf(lines[n++], 36, "SDK: %s", ESP.getSdkVersion());

  int scroll = 0;
  while (true) {
    display.fillScreen(colourBG);
    display.setTextSize(1);
    for (int i = 0; i < 5 && i + scroll < n; i++) {
      int y = 8 + i * 12;
      if (y >= 10 && y < 18) y = 20; // skip gap
      display.setCursor(0, y);
      display.print(lines[i + scroll]);
    }
    display.setCursor(0, 0); display.print("System Info");
    display.display();
    if (button_is_pressed(btn1)) { if (scroll > 0) scroll--; delay(120); }
    else if (button_is_pressed(btn2)) { if (scroll < n - 5) scroll++; delay(120); }
    else if (button_is_pressed(btn4)) runtimeStats();
    else if (button_is_pressed(btn8, true)) break;
    delay(40);
  }
}

void runtimeStats() {
  while (true) {
    unsigned long seconds = millis() / 1000;
    unsigned long days = seconds / 86400;
    unsigned long hrs = (seconds % 86400) / 3600;
    unsigned long mins = (seconds % 3600) / 60;
    unsigned long secs = seconds % 60;

    display.fillScreen(colourBG);
    display.setTextSize(1);
    int y=8;
    display.setCursor(0,0); display.print("ESP32-C3 Runtime");
    display.setCursor(0,y); display.printf("Uptime: %lud %luh%lum%lus", days, hrs, mins, secs); y+=12;
    if (y >= 10 && y < 18) y = 20;
    display.setCursor(0,y); display.printf("Heap: %lu", ESP.getFreeHeap()); y+=12;
    if (y >= 10 && y < 18) y = 20;
    display.setCursor(0,y); display.printf("MinHeap: %lu", ESP.getMinFreeHeap()); y+=12;
    if (y >= 10 && y < 18) y = 20;
    display.setCursor(0,y); display.printf("CPU MHz: %d", getCpuFrequencyMhz()); y+=12;
    if (y >= 10 && y < 18) y = 20;
    display.setCursor(0,y); display.print("Sketch: ");
    display.print(ESP.getSketchSize()/1024); display.print("KB");
    y+=12; if (y >= 10 && y < 18) y = 20;
    display.setCursor(0,y); display.print("SketchFree: ");
    display.print(ESP.getFreeSketchSpace()/1024); display.print("KB");
    display.display();

    unsigned long ref = millis();
    while (millis() - ref < 950) {
      if (button_is_pressed(btn8, true)) return;
      delay(20);
    }
  }
}
*/
void btnSettings(){
  display.fillScreen(colourBG);
  display.setCursor(5, 20);
  display.print("1. Save Btn Vals");
  display.setCursor(5, 30);
  display.print("2. Revert Btn Vals");
  display.display();
  while(true) {
    if (button_is_pressed(btn1)) { 
      saveBtnVals();
      return;
    }
    else if (button_is_pressed(btn2)) {
      for (int i = 0; i < 6; i++){
        *btnRefs[i] = *defBtnRefs[i];
      }
      return;
    }
    else if (button_is_pressed(btn8, true)) return;
  }
}

void TFTSettings() {
  while(!button_is_pressed(btn8, true)){

    display.fillScreen(colourBG);
    display.setCursor(5, 10);
    display.print("Rotation: ");
    display.print(rotation%4);
    display.setCursor(5, 20);
    display.print("BL Pin: ");
    display.print(BL_power);
    if (button_is_pressed(btn2, true)) {
      rotation ++;
    }
    else if (button_is_pressed(btn1)) BL_power+=5;
    else if (button_is_pressed(btn5)) BL_power-=5;
    else if (button_is_pressed(btn3, true)) {
      if (inverted) {
        display.invertDisplay(false);
        inverted = false;
      }
      else {
        display.invertDisplay(true);
        inverted = true;
      }
    }

    else if (button_is_pressed(btn4)){
      for (int i = 0; i <= 255; i+=1) {
        display.fillScreen(Wheel(i));
        display.display();
        delay(10);
      }
    }

    display.setCursor(0, 62);
    display.print("1/5: +/-  2: rotate       3: invert 4: wheel");

    BL_power = constrain(BL_power, 0, 4095);

    display.setRotation(rotation%4);
    analogWrite(BL_PIN, BL_power);

    delay(50);
    display.display();
  }
}