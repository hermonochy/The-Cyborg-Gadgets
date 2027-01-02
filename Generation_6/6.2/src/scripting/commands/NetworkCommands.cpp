#include <algorithm>

#include "../ScriptSession.h"

namespace cyborg {

namespace {

constexpr size_t largestAnswer = 1024 * 1024;

std::string lowerCased(std::string text) {
  std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return text;
}

HttpRequest requestFrom(CommandCall& call, size_t address, size_t headers, size_t timeout) {
  HttpRequest request;
  request.url = call.text(address);
  const std::string scheme = lowerCased(request.url.substr(0, 8));
  if (scheme.rfind("https://", 0) != 0 && scheme.rfind("http://", 0) != 0) throw ScriptError{ScriptValueError, "url must start with https:// or http://"};
  request.timeoutMs = static_cast<uint32_t>(std::clamp(call.number(timeout, 15), 1.0, 120.0) * 1000);
  request.largestBody = largestAnswer;
  request.acceptsPacked = true;
  if (call.has(headers)) {
    ScriptValue key, item;
    if (scriptTypeOf(call.value(headers)) != ScriptDict) throw ScriptError{ScriptTypeError, "headers must be a dictionary"};
    for (size_t index = 0; index < scriptCount(call.value(headers)); ++index) {
      if (!scriptEntry(call.value(headers), index, &key, &item)) continue;
      size_t keyLength = 0, itemLength = 0;
      const char *name = scriptText(key, &keyLength), *value = scriptText(item, &itemLength);
      if (!name || !value) throw ScriptError{ScriptTypeError, "headers must hold texts"};
      const std::string content(value, itemLength);
      if (content.find_first_of("\r\n") != std::string::npos) throw ScriptError{ScriptValueError, "a header cannot contain line breaks"};
      request.headers.emplace_back(std::string(name, keyLength), content);
    }
  }
  return request;
}

void exchange(CommandCall& call, HttpRequest request, bool isBinary) {
  ScriptSession& session = call.session;
  const std::string host = request.url.substr(0, request.url.find('/', 8));
  session.require(ScriptPermission::Internet, host);
  struct Exchange {
    WebResponse response;
    WebService::Ticket ticket;
  };
  const auto exchange = session.waitFor<Exchange>([&](std::shared_ptr<Exchange> result, std::function<void()> done) {
    session.onInterface([&] {
      result->ticket = session.system.web.get(std::move(request), [result = std::weak_ptr<Exchange>(result), done](const WebResponse& response) {
        if (const auto waiting = result.lock()) waiting->response = response;
        done();
      });
    });
  });
  const WebResponse& response = exchange->response;
  if (response.error != WebError::None && response.error != WebError::HttpStatus) throw ScriptError{ScriptOsError, describe(response.error)};
  const ScriptValue result = CommandCall::checked(scriptNewDictionary());
  scriptPut(result, "status", CommandCall::checked(scriptNewInteger(response.status)));
  scriptPut(result, "type", CommandCall::checked(scriptNewText(response.headers.contentType.data(), response.headers.contentType.size())));
  scriptPut(result, "body", CommandCall::checked(isBinary ? scriptNewBytes(response.body.data(), response.body.size()) : scriptNewText(response.body.data(), response.body.size())));
  call.give(result);
}

const CommandRegistration net({"net", "Wi-Fi and the internet. The first request of a script asks for permission. The json module reads answers.", true, {
    {"is_connected", "", "Whether the watch is on Wi-Fi, or rests its radio until a request needs it.", [](CommandCall& call) {
       bool isConnected = false;
       call.session.onInterface([&] { isConnected = call.session.system.wifi.isAvailable(); });
       call.give(isConnected);
     }},
    {"info", "", "A dictionary with the network's name, the address of the watch and the signal in dBm; None without a connection or while the radio rests.", [](CommandCall& call) {
       std::string name, address;
       int signal = 0;
       bool isConnected = false;
       call.session.onInterface([&] {
         const WifiService& wifi = call.session.system.wifi;
         isConnected = wifi.isConnected();
         name = wifi.linkInfo().name;
         address = wifi.linkInfo().address;
         signal = wifi.linkInfo().signal;
       });
       if (!isConnected) return;
       const ScriptValue result = CommandCall::checked(scriptNewDictionary());
       scriptPut(result, "name", CommandCall::checked(scriptNewText(name.data(), name.size())));
       scriptPut(result, "address", CommandCall::checked(scriptNewText(address.data(), address.size())));
       scriptPut(result, "signal", CommandCall::checked(scriptNewInteger(signal)));
       call.give(result);
     }},
    {"get", "url, headers=None, timeout=15, binary=False", "Fetches an address. Returns a dictionary with status, type and body. Certificates are checked.", [](CommandCall& call) { exchange(call, requestFrom(call, 0, 1, 2), call.flag(3)); }},
    {"post", "url, data, headers=None, timeout=15, binary=False", "Sends text or bytes, or a dictionary as a form.", [](CommandCall& call) {
       HttpRequest request = requestFrom(call, 0, 2, 3);
       request.isPost = true;
       const bool hasType = std::any_of(request.headers.begin(), request.headers.end(), [](const auto& header) { return lowerCased(header.first) == "content-type"; });
       const ScriptValue data = call.value(1);
       std::string type = "text/plain; charset=utf-8";
       if (scriptTypeOf(data) == ScriptDict) {
         type = "application/x-www-form-urlencoded";
         ScriptValue key, item;
         for (size_t index = 0; index < scriptCount(data); ++index) {
           size_t keyLength = 0, itemLength = 0;
           if (!scriptEntry(data, index, &key, &item) || scriptTypeOf(key) != ScriptText || scriptTypeOf(item) != ScriptText) throw ScriptError{ScriptTypeError, "a form must hold texts"};
           const char *name = scriptText(key, &keyLength), *value = scriptText(item, &itemLength);
           request.body += (request.body.empty() ? "" : "&") + urlEncode(std::string(name, keyLength)) + "=" + urlEncode(std::string(value, itemLength));
         }
       } else {
         request.body = call.text(1);
         if (!request.body.empty() && (request.body[0] == '{' || request.body[0] == '[')) type = "application/json";
       }
       if (!hasType) request.headers.emplace_back("Content-Type", type);
       exchange(call, std::move(request), call.flag(4));
     }},
    {"download", "url, path", "Saves an address as a file and waits until it is complete. Large files go straight to the storage.", [](CommandCall& call) {
       ScriptSession& session = call.session;
       HttpRequest request = requestFrom(call, 0, 98, 99);
       const std::string path = session.pathOf(call.text(1), true);
       session.require(ScriptPermission::Internet, request.url.substr(0, request.url.find('/', 8)));
       if (session.kindOfPath(path) != 0) throw ScriptError{ScriptOsError, paths::name(path) + " exists already"};
       uint32_t id = 0;
       session.onInterface([&] { id = session.system.downloads.start(std::move(request), path); });
       DownloadService::Item item;
       do {
         sleepMs(60);
         session.onInterface([&] {
           for (const DownloadService::Item& known : session.system.downloads.items()) {
             if (known.id == id) item = known;
           }
           if (session.isStopping()) session.system.downloads.cancel(id);
         });
       } while (item.state < DownloadService::State::Done && !session.isStopping());
       if (item.state != DownloadService::State::Done) throw ScriptError{ScriptOsError, item.problem};
       call.give(static_cast<long long>(item.received));
     }},
}});

// ---- Bluetooth ----

struct Gadgets {
  EventBus::Subscription events;
  int received = -1;
};

const CommandRegistration ble({"ble", "Bluetooth Low Energy: devices nearby, and messages with another watch or gadget that is connected in the settings. Asks for permission.", true, {
    {"is_on", "", "Whether Bluetooth is switched on.", [](CommandCall& call) {
       bool isOn = false;
       call.session.onInterface([&] { isOn = call.session.system.bluetooth.isEnabled(); });
       call.give(isOn);
     }},
    {"scan", "", "Looks for devices for eight seconds. Returns a list of dictionaries with name, address and signal.", [](CommandCall& call) {
       ScriptSession& session = call.session;
       session.require(ScriptPermission::Bluetooth);
       bool isReady = false;
       session.onInterface([&] {
         isReady = session.system.bluetooth.isReady();
         if (isReady) session.system.bluetooth.scan();
       });
       if (!isReady) throw ScriptError{ScriptOsError, "Bluetooth is switched off"};
       std::vector<BleDevice> devices;
       const uint32_t started = uptimeMs();
       bool isScanning = true;
       while (isScanning && !session.isStopping() && uptimeMs() - started < 12000) {
         sleepMs(100);
         session.onInterface([&] {
           isScanning = session.system.bluetooth.isScanning();
           devices = session.system.bluetooth.devices();
         });
       }
       const ScriptValue list = CommandCall::checked(scriptNewList());
       for (const BleDevice& device : devices) {
         const ScriptValue entry = CommandCall::checked(scriptNewDictionary());
         scriptPut(entry, "name", CommandCall::checked(scriptNewText(device.name.data(), device.name.size())));
         scriptPut(entry, "address", CommandCall::checked(scriptNewText(device.address.data(), device.address.size())));
         scriptPut(entry, "signal", CommandCall::checked(scriptNewInteger(device.signal)));
         scriptAppend(list, entry);
       }
       call.give(list);
     }},
    {"is_linked", "", "Whether another device is connected.", [](CommandCall& call) {
       bool isLinked = false;
       call.session.onInterface([&] { isLinked = call.session.system.bluetooth.isLinked(); });
       call.give(isLinked);
     }},
    {"send", "message", "Sends text or bytes to the connected device.", [](CommandCall& call) {
       const std::string message = call.text(0);
       call.session.require(ScriptPermission::Bluetooth);
       bool isSent = false;
       call.session.onInterface([&] { isSent = call.session.system.bluetooth.send(std::vector<uint8_t>(message.begin(), message.end())); });
       if (!isSent) throw ScriptError{ScriptOsError, "nothing is connected, or the message is too long"};
     }},
    {"on_message", "function", "Calls function(text) for every message that arrives.", [](CommandCall& call) {
       ScriptSession& session = call.session;
       const int wanted = call.function(0);
       session.require(ScriptPermission::Bluetooth);
       session.onInterface([&] {
         const auto gadgets = std::make_shared<Gadgets>();
         gadgets->received = wanted;
         gadgets->events = session.system.events.subscribe([&session, wanted](const Event& event) {
           std::vector<uint8_t> message;
           if (event.type != EventType::BluetoothMessage || !session.system.bluetooth.takeMessage(message)) return;
           session.post(wanted, {std::string(message.begin(), message.end())});
         });
         session.gadgets = gadgets;
       });
     }},
}});

}  // namespace

}  // namespace cyborg
