// Connects to a Server 5.0, asks for the time, and writes, reads and lists files.
//
// The first time, hold the server's button for two seconds and enter its pairing code below. The server prints it on
// its serial port when asked with "code". Afterwards the two know each other, and the code is no longer needed.

#include <CyborgServerClient.h>

constexpr uint32_t pairingCode = 0;  // Six digits.

cyborg::NimbleLink radio;
cyborg::ServerClient server(radio);

bool worked(const char* what, cyborg::Status status) {
  Serial.printf("%s: %s\n", what, status == cyborg::Status::Ok ? "done" : server.lastError().c_str());
  return status == cyborg::Status::Ok;
}

void setup() {
  Serial.begin(115200);
  delay(2000);

  cyborg::ConnectOptions options;
  options.gadgetName = "First steps";
  options.gadgetKind = ARDUINO_BOARD;
  options.pairingCode = pairingCode;
  if (!worked("Connect", server.connect(options))) return;
  Serial.printf("This is \"%s\"\n", server.server().name.c_str());

  cyborg::ServerTime time;
  if (worked("Time", server.getTime(time))) {
    const timeval now{static_cast<time_t>(time.utcUs / 1000000), static_cast<suseconds_t>(time.utcUs % 1000000)};
    settimeofday(&now, nullptr);
    Serial.printf("%s, off by up to %u ms\n", time.state == cyborg::link::TimeState::Valid ? "valid" : "uncertain", static_cast<unsigned>(time.errorMs));
  }

  worked("Write", server.writeFile("/Examples/hello.txt", "Hello from another gadget\n", cyborg::overwrite | cyborg::makeFolders));

  std::string text;
  if (worked("Read", server.readFile("/Examples/hello.txt", text))) Serial.print(text.c_str());

  worked("List", server.listDirectory("/", [](const cyborg::RemoteEntry& entry) {
    Serial.printf("  %s%s  %u bytes\n", entry.name.c_str(), entry.isFolder ? "/" : "", static_cast<unsigned>(entry.size));
    return true;  // false would stop here.
  }));

  // The same through the interface that SD and LittleFS have.
  fs::FS card = cyborg::remoteFileSystem(server);
  if (File file = card.open("/Examples/hello.txt")) {
    while (file.available()) Serial.write(file.read());
    file.close();
  }

  server.disconnect();
}

void loop() {}
