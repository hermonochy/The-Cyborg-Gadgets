// Watch 5.2: 5th gen watch - ESP32C3 with ST7735 OLED display

#include <Adafruit_GFX_Buffer.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ST7735.h>
#include <MacRandomizer.h>
#include <Preferences.h>
#include <WiFi.h>
#include <Wire.h>
#include <time.h>
#include <esp_sleep.h>
#include <driver/gpio.h>
#include <esp_wifi.h>
#include <ctype.h>
#include <math.h>

#define SCREEN_WIDTH 160
#define SCREEN_HEIGHT 80

#define TFT_CS        10
#define TFT_RST        9
#define TFT_DC         8

Adafruit_GFX_Buffer<Adafruit_ST7735> display = Adafruit_GFX_Buffer<Adafruit_ST7735>(SCREEN_HEIGHT, SCREEN_WIDTH,  Adafruit_ST7735(TFT_CS, TFT_DC, TFT_RST));

Preferences preferences;
MacRandomizer macRandom;

#define totalFunctions 13
#define numSettings 4

#define MAX_WIFI_NETWORKS 5
#define MAX_WIFI_SSID 32
#define MAX_WIFI_PASS 64


const char *Functions[] = {"Outputs", "Maths", "Random", "Score", "Games", "Metronome", "Notes", "Calendar", "WiFi Menu", "WiFi Tools","Shell", "Settings", "Sleep"};
const char *settingFuncs[] = {"Button Offset", "Fnc1 Settings", "Fnc2 Settings", "Fnc3 Settings"};

const byte BL_PIN = 0;
// although full power is 4095, there is no noticable difference above 500
int BL_power = 500;

const byte buttonPin = 2;

const int defBtn1 = 800; 
const int defBtn2 = 410;
const int defBtn3 = 202; 
const int defBtn4 = 3140; 
const int defBtn5 = 2280; 
const int defBtn6 = 1445; 
const int defBtn7 = 95; 
const int defBtn8 = 3818; 


int btn1;
int btn2;
int btn3;
int btn4;
int btn5;
int btn6;
int btn7;
int btn8;

// colour format is BGR
uint16_t colourBG   = display.color565(12, 10, 8);
uint16_t colourTEXT = display.color565(250, 249, 246);
uint16_t YELLOW     = display.color565(95, 204, 255);
uint16_t RED        = display.color565(135, 100, 255);
uint16_t GREEN      = display.color565(175, 235, 75);
uint16_t BLUE       = display.color565(255, 205, 70);
uint16_t PURPLE     = display.color565(255, 125, 175);
uint16_t BROWN      = display.color565(120, 150, 180);
uint16_t surface    = display.color565(29, 26, 23);
uint16_t surfaceHi  = display.color565(45, 40, 36);
uint16_t muted      = display.color565(150, 147, 143);

// As power reduces, btn values increase.
// Offset is a temporary fix for this.
int buttonOffset = 0;
// How much button vals are allowed to differ from read value
int buttonValRange = 30;

byte Func1 = 3;
byte Func2 = 20;
byte Func3 = 21;

// blink time in microseconds
int blinkTime1 = 500000;
int blinkTime2 = 1;
int blinkTime3 = 10000;

int selectedFunction = 1;

bool wifiConnected = false;

struct WiFiNetwork {
  char ssid[MAX_WIFI_SSID];
  char password[MAX_WIFI_PASS];
};

WiFiNetwork wifiNetworks[MAX_WIFI_NETWORKS];
int wifiNetworkCount = 0;
int currentWiFiIndex = 0;

unsigned long lastNavTime = 0;
const unsigned long NAV_DEBOUNCE = 120;

bool inverted = false;

bool button_is_pressed(int btnVal, bool onlyOnce = false) {
  int pinVal = analogRead(buttonPin) - buttonOffset;
  int errorVal = pinVal - btnVal;
  int absErrorVal = abs(errorVal);
  
  if (absErrorVal <= buttonValRange) {    
    if (onlyOnce) {
      while (true) {
        delay(10);
        pinVal = analogRead(buttonPin);
        errorVal = pinVal - btnVal;
        absErrorVal = abs(errorVal);
        if (absErrorVal > 10) break;
      }
    }
    return true;
  }
  return false;
}

bool a_button_is_pressed(){
  return (analogRead(buttonPin) < 4000);
}

bool lightSleep(){
  digitalWrite(BL_PIN, LOW);
  while (!a_button_is_pressed()){
    esp_light_sleep_start();
  }
  if (!a_button_is_pressed()) return true;
  else {
    digitalWrite(BL_PIN, HIGH);
    display.initR(INITR_MINI160x80);
    return false;
  }
}

void drawMainUI() {
  const uint16_t accents[] = {BLUE, PURPLE, GREEN, YELLOW, RED};
  uint16_t accent = accents[(selectedFunction - 1) % 5];
  const char* title = Functions[selectedFunction - 1];
  int titleLen = strlen(title);

  display.fillScreen(colourBG);
  display.setTextWrap(false);
  display.fillRoundRect(5, 5, 3, 10, 1, accent);
  display.setTextSize(1);
  display.setTextColor(colourTEXT);
  display.setCursor(13, 6);
  display.print("WATCH");
  display.setTextColor(muted);
  display.setCursor(48, 6);
  display.print("/ 5.2");
  display.fillCircle(123, 10, 3, wifiConnected ? GREEN : surfaceHi);
  display.setTextColor(wifiConnected ? GREEN : muted);
  display.setCursor(131, 6);
  display.print(wifiConnected ? "ON" : "OFF");

  display.fillRoundRect(4, 21, 152, 42, 8, surface);
  display.fillRoundRect(4, 21, 4, 42, 2, accent);
  display.setTextSize(1);
  display.setTextColor(accent);
  display.setCursor(15, 27);
  display.print("APPLICATION");
  display.setTextColor(muted);
  display.setCursor(129, 27);
  if (selectedFunction < 10) display.print('0');
  display.print(selectedFunction);
  display.setTextColor(colourTEXT);
  display.setTextSize(titleLen > 10 ? 1 : 2);
  display.setCursor(15, titleLen > 10 ? 46 : 41);
  display.print(title);
  display.fillCircle(143, 51, 7, accent);
  display.drawLine(140, 51, 146, 51, colourBG);
  display.drawLine(143, 48, 146, 51, colourBG);
  display.drawLine(143, 54, 146, 51, colourBG);

  display.setTextSize(1);
  display.setTextColor(muted);
  display.setCursor(6, 68);
  display.print("<  NEXT");
  display.setTextColor(accent);
  display.setCursor(108, 68);
  display.print("SELECT >");
  display.fillRoundRect(5, 78, 150, 2, 1, surfaceHi);
  display.fillRoundRect(5, 78, selectedFunction * 150 / totalFunctions, 2, 1, accent);
  display.display();
}

void saveBtnVals() {
  preferences.begin("btns", false);
  preferences.putInt("btn1", btn1);
  preferences.putInt("btn2", btn2);
  preferences.putInt("btn3", btn3);
  preferences.putInt("btn4", btn4);
  preferences.putInt("btn5", btn5);
  preferences.putInt("btn6", btn6);
  preferences.putInt("btn7", btn7);
  preferences.putInt("btn8", btn8);

  preferences.end();
}

void loadBtnVals(){
  preferences.begin("btns", true);
  btn1 = preferences.getInt("btn1", defBtn1);
  btn2 = preferences.getInt("btn2", defBtn2);
  btn3 = preferences.getInt("btn3", defBtn3);
  btn4 = preferences.getInt("btn4", defBtn4);
  btn5 = preferences.getInt("btn5", defBtn5);
  btn6 = preferences.getInt("btn6", defBtn6);
  btn7 = preferences.getInt("btn7", defBtn7);
  btn8 = preferences.getInt("btn8", defBtn8);

  preferences.end();
}

int Wheel(int WheelPos) {
  WheelPos = 255 - WheelPos;
  if (WheelPos < 85) {
    return display.color565(255 - WheelPos * 3, 0, WheelPos * 3);
  }
  if (WheelPos < 170) {
    WheelPos -= 85;
    return display.color565(0, WheelPos * 3, 255 - WheelPos * 3);
  }
  WheelPos -= 170;
  return display.color565(WheelPos * 3, 255 - WheelPos * 3, 0);
}

void timeSyncAndUI() {
  if (wifiNetworkCount == 0) {
    delay(2000);
    return;
  }

  int totalSteps = 100;
  int currentStep = 0;
  unsigned long startTime = millis();
  unsigned long timeout = 10000;

  for (int wifiIndex = 0; wifiIndex < wifiNetworkCount; wifiIndex++) {
    if (WiFi.status() == WL_CONNECTED) {
      configTime(0, 0, "pool.ntp.org", "time.nist.gov");
      break;
    }

    WiFi.begin(wifiNetworks[wifiIndex].ssid, wifiNetworks[wifiIndex].password);
    
    int attempts = 0;
    while (WiFi.status() != WL_CONNECTED && attempts < 20) {
      // Skip button allows early exit
      if (button_is_pressed(btn8, true)) {
        delay(1000);
        WiFi.disconnect();
        return;
      }

      delay(500);
      attempts++;
      currentStep = min(totalSteps - 10, (int)((millis() - startTime) * totalSteps / timeout));

      display.fillScreen(colourBG);
      display.setTextSize(1);
      display.setTextColor(colourTEXT);
      
      display.setCursor(34, 5);
      display.print("WATCH 5.2");
      
      display.setCursor(25, 22);
      display.print("INITIALIZING");
      
      int dotCount = (attempts / 2) % 4;
      display.setCursor(96, 22);
      for (int i = 0; i < dotCount; i++) display.print(".");
      
      int barWidth = (currentStep * (SCREEN_WIDTH - 10)) / totalSteps;
      display.drawRect(5, 40, SCREEN_WIDTH - 10, 8, colourTEXT);
      display.fillRect(6, 41, barWidth, 6, colourTEXT);
      
      display.setCursor(5, 52);
      display.print(currentStep);
      display.print("%");
      
      display.display();
    }

    if (WiFi.status() == WL_CONNECTED) {
      wifiConnected = true; 
      configTime(0, 0, "pool.ntp.org", "time.nist.gov");
      break;
    }
  }
  // This needs to be programmed more cleanly:
  display.fillScreen(colourBG);
  display.setTextSize(1);
  display.setTextColor(colourTEXT);
  
  display.setCursor(35, 5);
  display.print("WATCH 5.2");
  
  display.setCursor(25, 22);
  display.print("INITIALIZING");
  display.print(".");
  
  int barWidth = SCREEN_WIDTH - 12;
  display.drawRect(5, 40, SCREEN_WIDTH - 10, 8, colourTEXT);
  display.fillRect(6, 41, barWidth, 6, colourTEXT);
  
  display.setCursor(5, 52);
  display.print("100%");
  
  display.display();
  delay(500);
  
  for (int i = 0; i <= 255; i+=10) {
    display.fillScreen(Wheel(i));
    display.display();
  }

  wifiConnected = false;
  WiFi.disconnect();
}

void setup() {

  pinMode(buttonPin, INPUT_PULLUP);
  pinMode(BL_PIN, OUTPUT);
  pinMode(Func1, OUTPUT);
  pinMode(Func2, OUTPUT);
  pinMode(Func3, OUTPUT);

  digitalWrite(BL_PIN, HIGH);
  digitalWrite(Func1, LOW);
  digitalWrite(Func2, LOW);
  digitalWrite(Func3, LOW);

  esp_sleep_enable_timer_wakeup(100000); // 100ms

  loadBtnVals();
  
  randomSeed(analogRead(1));

  display.initR(INITR_MINI160x80);
  display.setRotation(3);
  display.invertDisplay(inverted);

  Serial.begin(115200);
  
  macRandom.begin();
  
  initializeNotesNVS(); 
  loadWiFiNetworksFromNVS();


  // Sync time and display startup message
  timeSyncAndUI();
    
  // If any button is pressed, enter button tuning
  if (a_button_is_pressed()) {
    display.fillScreen(colourBG);
    display.display();
    tuneButtonVals();
  }
}

void loop() {
  
  if (Serial.available()) {
    char cmd = Serial.peek();
    if (cmd == 'w' || cmd == 'W') {
      Serial.read();
      serialWiFiMenu();
    } 
    else if (cmd == 'n' || cmd == 'N') {
      Serial.read();
      serialNotesMenu();
    } 
    else if (cmd == 'c' || cmd == 'C') {
      Serial.read();
      serialCalendarMenu();
    } 
    else {
      Serial.read();
    }
  }
  
  checkCalendarAlarms();
  drawMainUI();

  unsigned long now = millis();
  
  if (button_is_pressed(btn3) && (now - lastNavTime) > NAV_DEBOUNCE) {
    selectedFunction++;
    if (selectedFunction > totalFunctions) selectedFunction = 1;
    lastNavTime = now;
  } 
  else if (button_is_pressed(btn2) && (now - lastNavTime) > NAV_DEBOUNCE) {
    selectedFunction--;
    if (selectedFunction < 1) selectedFunction = totalFunctions;
    lastNavTime = now;
  } 
  else if (button_is_pressed(btn4) && (now - lastNavTime) > NAV_DEBOUNCE) {
    selectedFunction+=2;
    if (selectedFunction > totalFunctions) selectedFunction = 1;
    lastNavTime = now;
  } 
  else if (button_is_pressed(btn1) && (now - lastNavTime) > NAV_DEBOUNCE) {
    selectedFunction-=2;
    if (selectedFunction < 1) selectedFunction = totalFunctions;
    lastNavTime = now;
  } 
  else if (button_is_pressed(btn8, true)) {
    while(a_button_is_pressed()) {}
    switch (selectedFunction) {
      case 1:
        watchFuncs();
        break;
      case 2:
        maths();
        break;
      case 3:
        randomNum();
        break;
      case 4:
        counter();
        break;
      case 5:
        games();
        break;
      case 6:
        metronome();
        break;
      case 7:
        notesFunction();
        break;
      case 8:
        calendar();
        break;
      case 9:
        wifiMenu();
        break;
      case 10:
        wifiFuncs();
        break;
      case 11:
        shell();
        break;
      case 12 :
        settings();
        break;
      case 13:
        delay(500);
        while (lightSleep()){}
        break;
    }
    while(a_button_is_pressed()) {}
  }
}
