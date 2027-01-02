#pragma once

#include <cstdint>
#include <memory>
#include <mutex>
#include <string>

#include "core/MainLoop.h"
#include "core/Message.h"
#include "hardware/BleRadio.h"
#include "hardware/SdCard.h"
#include "hardware/SleepControl.h"
#include "hardware/TouchButton.h"
#include "hardware/WifiRadio.h"
#include "power/ButtonReader.h"
#include "power/LightSignals.h"
#include "power/PowerPolicy.h"
#include "server/Desk.h"
#include "services/FileService.h"
#include "services/FirmwareService.h"
#include "services/GadgetService.h"
#include "services/SavedNetworks.h"
#include "services/ServerClock.h"
#include "services/Settings.h"
#include "services/SettingsService.h"
#include "services/StreamService.h"
#include "services/SystemService.h"
#include "services/TimeFetcher.h"
#include "services/TimeService.h"
#include "services/TrustedGadgets.h"
#include "services/WifiManager.h"
#include "services/WifiService.h"

namespace cyborg {

// Puts the parts together and decides, turn by turn, what happens next.
class ServerApp {
 public:
  ServerApp();
  void begin();
  void runOnce();

  // Another service, for example one of your own. Before begin().
  void add(Service& service) { desk.add(service); }

  void discover();                 // As a short touch does.
  void setMaintenance(bool isOn);  // As a long touch does.
  void openPairing(uint32_t seconds);
  void restartSoon(uint32_t inMs = 1'000);

  MainLoop loop;
  Settings settings;
  ServerClock clock;
  SdCard card;
  Volume volume{card};
  MessagePool pool;
  BleRadio ble;
  WifiRadio wifiRadio;
  SavedNetworks networks;
  TrustedGadgets gadgets;
  Sessions sessions{loop, pool, ble};
  Desk desk{sessions, pool};
  WifiManager wifi{loop, wifiRadio, networks, clock, settings};
  TimeFetcher timeFetcher{loop, clock, settings};
  LightSignals signals{loop};

  SystemService system{{desk, sessions, settings, clock, volume, wifi, gadgets}};
  TimeService time{desk, clock};
  FileService files{desk, volume};
  WifiService wifiService{desk, networks, wifi, wifiRadio};
  FirmwareService firmware{desk, volume, files.locks, settings};
  SettingsService settingsService{settings};
  GadgetService gadgetService{gadgets, sessions};
  StreamService streams{desk, volume, files.locks, networks, wifi, wifiRadio, settings};

 private:
  void connectParts();
  void startRadio();
  void wokeUp(WakeReason reason);
  void attend();
  uint64_t quietMs() const;
  void readButton();
  void refreshAccess();
  void linkSecured(uint16_t connection);
  void sessionEnded(uint32_t number);
  void gadgetSeen(const NearbyGadget& gadget);
  void keepLinks();
  void keepSchedule();
  void keepAdvertising();
  void updateInfo();
  PowerFacts facts() const;
  void enter(PowerState state);
  void sleep(const PowerDecision& decision);

  TouchButton touchButton;
  ButtonReader button;
  std::mutex infoGuard;
  std::string info;  // Read by the Bluetooth task.
  Advertisement shown;
  Deadline window;  // Of being awake between two naps.
  Deadline trial;   // Of a new firmware. It has to work for so long before it stays.
  Deadline eager;   // Somebody is probably looking for the server.
  Deadline unreported;  // For a connection that says nothing at all.
  int maintenanceTimer = 0, restartTimer = 0;
  bool isConfirmed = false;
};

}  // namespace cyborg
