#include "../../AppKit.h"
#include "../../services/PrivacyLevel.h"
#include "../../ui/PinPad.h"
#include "SettingsPages.h"

namespace cyborg {

namespace {

const std::vector<std::string> addressRules = {"Factory address, always the same", "One for each network", "New every day", "New for every connection"};
constexpr int lockDelays[] = {0, 30, 60, 300, 900};
const std::vector<std::string> lockDelayNames = {"At once", "After 30 seconds", "After a minute", "After 5 minutes", "After 15 minutes"};

// Asks for a PIN, and once more when it is a new one.
class PinPage : public Page {
 public:
  using Handler = std::function<void(const std::string&)>;
  PinPage(bool isNewPin, Handler whenEntered) : isNew(isNewPin), handler(std::move(whenEntered)) {}
  std::string title() const override { return isNew ? "New PIN" : "PIN"; }

  void build() override {
    lv_obj_t* area = ui::box(content());
    lv_obj_set_size(area, LV_PCT(100), LV_PCT(100));
    pad = std::make_unique<ui::PinPad>(area, isNew ? "4 to 10 digits" : "Enter the present PIN", [this](const std::string& pin) { take(pin); });
  }

 private:
  void take(const std::string& pin) {
    if (!isNew) {
      if (system().lock.isChecking()) return;
      const uint32_t wait = system().lock.secondsToWait();
      if (wait > 0) return pad->setMessage("Too many wrong PINs. Wait " + std::to_string(wait) + " s.", true);
      const std::function<void()> refuse = whileAlive([this] {
        pad->clear();
        pad->setMessage("Wrong PIN", true);
      });
      const std::function<void()> accept = whileAlive([this, pin] { finish(pin); });
      system().lock.tryPin(pin, [refuse, accept](bool isRight) { isRight ? accept() : refuse(); });
      return;
    }
    if (first.empty()) {
      first = pin;
      pad->clear();
      pad->setMessage("Once more");
    } else if (first == pin) {
      finish(pin);
    } else {
      first.clear();
      pad->clear();
      pad->setMessage("They differ. Start again.", true);
    }
  }

  void finish(const std::string& pin) {
    const Handler done = handler;
    back();
    done(pin);
  }

  bool isNew;
  Handler handler;
  std::string first;
  std::unique_ptr<ui::PinPad> pad;
};

}  // namespace

void PrivacyPage::build() { addList(); }
void PrivacyPage::onShow() { rebuild(); }

void PrivacyPage::onEvent(const Event& event) {
  if (event.type == EventType::WifiChanged) refreshDetails();
}

// Rows cannot be replaced while one of them is being answered.
std::function<void()> PrivacyPage::later(std::function<void()> action) {
  return [this, action = std::move(action)] { system().loop.post(whileAlive(action)); };
}

void PrivacyPage::rebuild() {
  const int position = lv_obj_get_scroll_y(list);
  forgetDetails();
  lv_obj_clean(list);
  const auto choose = [this](Change apply) {
    return [this, apply = std::move(apply)](SystemSettings& s, int value) {
      apply(s, value);
      later([this] { rebuild(); })();
    };
  };
  std::vector<std::string> levels = {"Open", "Balanced", "Strict"};
  const PrivacyLevel level = privacyOf(settings());
  if (level == PrivacyLevel::Custom) levels.push_back("Your own choice");
  addChoice(icons::shield, "Level", levels, static_cast<int>(level), choose([](SystemSettings& s, int index) { applyPrivacy(s, static_cast<PrivacyLevel>(index)); }));
  ui::paragraph(list,
                level == PrivacyLevel::Strict     ? "A new address for every connection, Wi-Fi only while something needs it, and no name lookup by the network."
                : level == PrivacyLevel::Balanced ? "A new address every day, no names given away, and encrypted name lookup."
                : level == PrivacyLevel::Open     ? "Like most devices of this kind: one address for life, and a name that every network learns."
                                                  : "A mixture of the levels.",
                fonts::caption);

  ui::sectionLabel(list, "Wi-Fi");
  addChoice(icons::shuffle, "Address (MAC)", addressRules, static_cast<int>(settings().wifiAddress), choose([](SystemSettings& s, int index) { s.wifiAddress = static_cast<WifiAddressRule>(index); }));
  addRow(icons::wifi, "In use now", [this]() -> std::string {
    if (!system().wifi.isConnected()) return "Not connected";
    const std::string address = system().wifi.linkInfo().hardwareAddress;
    return address.empty() ? "..." : address + (isMadeUp(address) ? ", random" : ", factory");
  }, [this] {
    ui::dialogs::confirm("New addresses?", "Networks cannot connect the old addresses with the new ones. The watch leaves the network for a moment.", "New addresses", false, [this] {
      system().identity.renew();
      system().wifi.restart();
      system().shell.toast("New addresses from now on");
    });
  });
  addToggle(icons::watch, "Give its name", settings().tellsNetworksName, choose([](SystemSettings& s, int on) { s.tellsNetworksName = on; }));
  addToggle(icons::hand, "Silent search", settings().scansQuietly, choose([](SystemSettings& s, int on) { s.scansQuietly = on; }));
  addToggle(icons::lockOpen, "Auto-join open", settings().joinsOpenNetworks, choose([](SystemSettings& s, int on) { s.joinsOpenNetworks = on; }));
  addToggle(icons::moon, "Only when needed", settings().wifiOnlyWhenNeeded, choose([](SystemSettings& s, int on) { s.wifiOnlyWhenNeeded = on; }));
  ui::paragraph(list,
                "Networks that are joined learn the watch's name only if you say so. A silent search listens instead of calling out. Open networks can be imitated by anyone. When Wi-Fi works only as needed, it "
                "rests a minute after the last use.",
                fonts::caption);

  ui::sectionLabel(list, "Bluetooth");
  addToggle(icons::bluetooth, "Always findable", settings().isAlwaysDiscoverable, choose([](SystemSettings& s, int on) { s.isAlwaysDiscoverable = on; }));
  ui::paragraph(list, "Otherwise others find the watch only while the Gadgets page is open.", fonts::caption);

  ui::sectionLabel(list, "Internet");
  addChoice(icons::search, "Name lookup", {"By the network, readable", "Encrypted, Quad9", "Encrypted, Digitale Gesellschaft"}, static_cast<int>(settings().nameLookup),
            choose([](SystemSettings& s, int index) { s.nameLookup = static_cast<NameLookup>(index); }));
  if (const LookupProvider* provider = providerOf(settings().nameLookup)) {
    ui::paragraph(list, provider->description, fonts::caption);
    addToggle(icons::help, "Else ask network", settings().asksNetworkInstead, choose([](SystemSettings& s, int on) { s.asksNetworkInstead = on; }));
  }
  addToggle(icons::partlyCloudy, "Exact weather spot", settings().preciseWeather, choose([](SystemSettings& s, int on) { s.preciseWeather = on; }));

  ui::sectionLabel(list, "On the watch");
  ui::listRow(list, icons::lock, "Screen lock", system().lock.hasPin() ? "On" : "Off", [this] { app().show<LockPage>(); });
  ui::listRow(list, icons::eraser, "Erase traces", "What was looked at and looked for", [this] {
    ui::dialogs::confirm("Erase traces?",
                         "Browser history, searches, cookies and saved pages, words looked up, reading places, calculations, recent applications and files, addresses you wrote to, notifications and the "
                         "clipboard. Your files, bookmarks, favourites, notes and settings stay.",
                         "Erase", true, [this] {
                           system().shell.toast("Traces erased");
                           system().eraseTraces();
                         });
  });
  ui::listRow(list, icons::eye, "What stays visible", "What no setting can hide", [this] { app().show<VisibilityPage>(); });
  lv_obj_update_layout(list);
  lv_obj_scroll_to_y(list, position, LV_ANIM_OFF);
}

void VisibilityPage::build() {
  addList();
  struct Limit {
    const char *icon, *title, *text;
  };
  for (const Limit& limit : {
           Limit{icons::wifi, "The radio itself", "A receiver nearby notices that something is sending. The way in which it sends, and when, can single out a device whatever its address."},
           Limit{icons::world, "The place on the internet", "Websites and mail servers see the internet address of the network. It leads to its owner and roughly to a town."},
           Limit{icons::link, "Where connections go", "The network and its provider see which servers the watch talks to, and mostly their names, though not what is said."},
           Limit{icons::users, "Accounts", "Whoever you sign in to knows who you are, however often the addresses change."},
           Limit{icons::database, "The memory", "The PIN keeps people out of the screen. Files, passwords and mail are not encrypted in the memory chip or on the card."},
       }) {
    lv_obj_t* card = ui::card(list);
    ui::label(card, std::string(limit.icon) + "  " + limit.title);
    ui::paragraph(card, limit.text, fonts::caption);
  }
  ui::paragraph(list, "These settings make the watch harder to follow. They do not make anybody anonymous.", fonts::caption);
}

void LockPage::build() { addList(); }
void LockPage::onShow() { rebuild(); }

void LockPage::rebuild() {
  forgetDetails();
  lv_obj_clean(list);
  if (!system().lock.hasPin()) {
    ui::emptyState(list, icons::lockOpen, "No PIN", "With one, the watch shows only its face until the PIN is typed. Alarms still ring and can be stopped.");
    lv_obj_set_width(ui::button(list, "Set a PIN", ui::ButtonLook::Primary, [this] { choosePin(); }, icons::lock), LV_PCT(100));
  } else {
    int selected = 0;
    for (size_t index = 0; index < lockDelayNames.size(); ++index) {
      if (lockDelays[index] == settings().lockAfterSeconds) selected = static_cast<int>(index);
    }
    addChoice(icons::clock, "After the screen went off", lockDelayNames, selected, [](SystemSettings& s, int index) { s.lockAfterSeconds = static_cast<uint16_t>(lockDelays[index]); });
    addToggle(icons::bell, "Show titles", settings().showsMessagesWhenLocked, [](SystemSettings& s, int on) { s.showsMessagesWhenLocked = on; });
    ui::paragraph(list, "Of notifications and events, on the locked watch.", fonts::caption);
    ui::listRow(list, icons::lock, "Lock now", "", [this] { system().lock.lock(); });
    ui::listRow(list, icons::edit, "Change the PIN", "", [this] {
      app().show<PinPage>(false, [this](const std::string&) { system().loop.post(whileAlive([this] { choosePin(); })); });
    });
    ui::listRow(list, icons::lockOpen, "Remove the PIN", "", [this] {
      app().show<PinPage>(false, [this](const std::string&) {
        system().lock.removePin();
        rebuild();
      });
    });
  }
  ui::paragraph(list, "The PIN stops someone who picks up the watch. It does not encrypt the memory. A forgotten PIN can only be removed by erasing the watch.", fonts::caption);
}

void LockPage::choosePin() {
  app().show<PinPage>(true, [this](const std::string& pin) {
    system().lock.setPin(pin, whileAlive([this] {
      system().shell.toast("The PIN is set");
      rebuild();
    }));
  });
}

}  // namespace cyborg
