#pragma once

#include <lvgl.h>

#include <functional>
#include <string>

#include "../../src/AppKit.h"
#include "../host/HostState.h"

// Drives the whole system the way a person would: with taps, swipes and buttons, looking at the screen.
namespace robot {

void start();  // Starts the system once; later calls only return to the watch face.
cyborg::System& system();

void run(int milliseconds);  // Simulated time, much faster than real time.
void runRealTime(int milliseconds);  // For anything timed by the sound output.
bool waitFor(const std::function<bool()>& condition, int longestMs = 5000);

void turn(cyborg::ScreenOrientation orientation);  // Holds the watch with that edge up.

void tap(int x, int y);  // Positions count in the picture as it is seen, however the watch is held.
void tapTwice(int x, int y);
void hold(int x, int y, int milliseconds = 700);
void drag(int fromX, int fromY, int toX, int toY, int milliseconds = 200);
void carry(int fromX, int fromY, int toX, int toY);  // Holds first until it can be moved.
bool tapText(const std::string& text, int occurrence = 0);  // Scrolls to it when needed. False when it is not there.
bool holdText(const std::string& text);
void tapObject(lv_obj_t* object);
lv_obj_t* findText(const std::string& text, int occurrence = 0);
bool sees(const std::string& text);  // Whole label or part of one, visible or scrolled out of view.
void typeText(const std::string& text);    // On the on-screen keyboard.
void pressKeypad(const std::string& key);  // Any visible button matrix.

void open(const std::string& appId, const std::string& path = "");
void back();
void home();
void screenshot(const std::string& name);  // To the folder in CYBORG_SCREENSHOTS, when set.

size_t interfaceMemory();  // Bytes in use on LVGL's heap.
size_t otherMemory();      // Bytes in use elsewhere, known when the address sanitizer is on.

}  // namespace robot
