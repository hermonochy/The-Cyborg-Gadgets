// Everything a gadget can do on the server's card, by commands over the serial port. "help" lists them. Also a tool for
// trying a server out.

#include <CyborgServerClient.h>

cyborg::NimbleLink radio;
cyborg::ServerClient server(radio);

String word(String& rest) {
  rest.trim();
  const int end = rest.indexOf(' ');
  const String first = end < 0 ? rest : rest.substring(0, end);
  rest = end < 0 ? "" : rest.substring(end + 1);
  rest.trim();
  return first;
}

void report(cyborg::Status status) {
  if (status == cyborg::Status::Ok) {
    Serial.println("Done");
  } else {
    Serial.printf("Failed: %s\n", server.lastError().c_str());
  }
}

void showProgress(uint64_t done, uint64_t total) {
  static uint32_t shownAt = 0;
  if (millis() - shownAt < 500 && done != total) return;
  shownAt = millis();
  Serial.printf("  %llu of %llu\n", done, total);
}

// Writes and reads back a file of made-up contents, and tells how fast that went.
void measure(uint32_t size) {
  const auto contents = [](uint32_t offset, uint8_t* buffer, size_t length) {
    for (size_t index = 0; index < length; ++index) buffer[index] = static_cast<uint8_t>((offset + index) * 31 >> 3);
    return length;
  };
  uint32_t startedAt = millis();
  cyborg::Status status = server.upload("/speed.tmp", size, contents, cyborg::overwrite, showProgress, millis());
  report(status);
  if (status != cyborg::Status::Ok) return;
  Serial.printf("Written with %.1f KB/s\n", size / 1.024 / (millis() - startedAt));
  startedAt = millis();
  report(server.download("/speed.tmp", [](const uint8_t*, size_t) { return true; }, showProgress));
  Serial.printf("Read with %.1f KB/s\n", size / 1.024 / (millis() - startedAt));
  server.deleteFile("/speed.tmp");
}

void run(String line) {
  const String command = word(line), first = word(line), second = line;
  if (command == "help") {
    Serial.println(
        "connect [CODE]   disconnect   info   time   services   gadgets\n"
        "ls PATH   cat PATH   put PATH TEXT   add PATH TEXT   rm PATH   mkdir PATH   rmdir PATH   rmtree PATH\n"
        "mv FROM TO   cp FROM TO   stat PATH   df   sum PATH   speed BYTES\n"
        "networks   scan   settings   set KEY VALUE");
  } else if (command == "connect") {
    cyborg::ConnectOptions options;
    options.gadgetName = "File manager";
    options.gadgetKind = ARDUINO_BOARD;
    options.pairingCode = first.toInt();
    report(server.connect(options));
  } else if (command == "disconnect") {
    server.disconnect();
  } else if (command == "info") {
    cyborg::ServerReport info;
    report(server.getReport(info));
    Serial.printf("%s, version %s, up %u s, %u bytes free, card state %u\n", info.name.c_str(), info.firmware.c_str(), static_cast<unsigned>(info.uptimeSeconds),
                  static_cast<unsigned>(info.freeMemory), static_cast<unsigned>(info.storage));
  } else if (command == "time") {
    cyborg::ServerTime now;
    report(server.getTime(now));
    Serial.printf("%lld s, set %u s ago, off by up to %u ms, round trip %u ms\n", static_cast<long long>(now.utcUs / 1000000), static_cast<unsigned>(now.secondsSinceSync),
                  static_cast<unsigned>(now.errorMs), static_cast<unsigned>(now.roundTripUs / 1000));
  } else if (command == "services") {
    std::vector<cyborg::ServiceSummary> services;
    report(server.listServices(services));
    for (const auto& item : services) Serial.printf("  %u  %s, version %u, %u operations\n", item.id, item.name.c_str(), item.version, item.operations);
  } else if (command == "gadgets") {
    std::vector<cyborg::TrustedPeer> gadgets;
    report(server.listGadgets(gadgets));
    for (const auto& item : gadgets) Serial.printf("  %u  %s%s%s\n", item.id, item.name.c_str(), item.access == cyborg::link::Access::Owner ? ", owner" : "", item.isThisGadget ? ", this one" : "");
  } else if (command == "ls") {
    report(server.listDirectory(first.isEmpty() ? "/" : first.c_str(), [](const cyborg::RemoteEntry& entry) {
      Serial.printf("  %10u  %s%s\n", static_cast<unsigned>(entry.size), entry.name.c_str(), entry.isFolder ? "/" : "");
      return true;
    }));
  } else if (command == "cat") {
    report(server.download(first.c_str(), [](const uint8_t* data, size_t length) { return Serial.write(data, length) == length; }));
  } else if (command == "put") {
    report(server.writeFile(first.c_str(), second.c_str(), cyborg::overwrite | cyborg::makeFolders));
  } else if (command == "add") {
    const String text = second + "\n";
    report(server.appendFile(first.c_str(), text.c_str(), text.length(), cyborg::makeFolders));
  } else if (command == "rm") {
    report(server.deleteFile(first.c_str()));
  } else if (command == "mkdir") {
    report(server.makeDirectory(first.c_str(), true));
  } else if (command == "rmdir" || command == "rmtree") {
    report(server.removeDirectory(first.c_str(), command == "rmtree"));
  } else if (command == "mv") {
    report(server.move(first.c_str(), second.c_str()));
  } else if (command == "cp") {
    report(server.copy(first.c_str(), second.c_str(), {}, showProgress));
  } else if (command == "stat") {
    cyborg::RemoteEntry entry;
    report(server.stat(first.c_str(), entry));
    Serial.printf("  %s, %u bytes, changed %u\n", entry.isFolder ? "folder" : "file", static_cast<unsigned>(entry.size), static_cast<unsigned>(entry.modifiedUtc));
  } else if (command == "df") {
    cyborg::RemoteSpace space;
    report(server.getSpace(space));
    Serial.printf("  %llu of %llu MB free\n", space.free >> 20, space.total >> 20);
  } else if (command == "sum") {
    uint32_t crc = 0;
    report(server.checksum(first.c_str(), crc));
    Serial.printf("  CRC-32 %08x\n", static_cast<unsigned>(crc));
  } else if (command == "speed") {
    measure(first.isEmpty() ? 200000 : first.toInt());
  } else if (command == "networks") {
    std::vector<cyborg::RemoteNetwork> networks;
    report(server.listNetworks(networks));
    for (const auto& item : networks) Serial.printf("  %s, priority %d\n", item.name.c_str(), item.priority);
  } else if (command == "scan") {
    std::vector<cyborg::VisibleNetwork> networks;
    report(server.scanNetworks(networks));
    for (const auto& item : networks) Serial.printf("  %4d dBm  %s\n", item.signal, item.name.c_str());
  } else if (command == "settings") {
    std::vector<cyborg::RemoteSetting> settings;
    report(server.listSettings(settings));
    for (const auto& item : settings) Serial.printf("  %-16s %s\n", item.key.c_str(), item.value.c_str());
  } else if (command == "set") {
    report(server.changeSetting(first.c_str(), second.c_str()));
  } else if (!command.isEmpty()) {
    Serial.println("Unknown. \"help\" lists the commands.");
  }
}

void setup() {
  Serial.begin(115200);
  Serial.setTimeout(50);
}

void loop() {
  static String line;
  while (Serial.available()) {
    const char character = Serial.read();
    if (character == '\n') {
      run(line);
      line = "";
    } else if (character != '\r') {
      line += character;
    }
  }
  server.poll(20);
}
