// Plays all WAV files in a folder of the server through an I2S amplifier such as the MAX98357A. Bluetooth fetches the
// addresses, Wi-Fi brings the sound. Uncompressed stereo sound in CD quality needs 176 KB in a second; if the radio does
// not manage that where you are, the serial monitor says so, and a lower sample rate or mono helps.
//
// For MP3 and other compressed files give the stream, or its url(), to the decoder library of your choice.

#include <CyborgServerStreaming.h>
#include <ESP_I2S.h>

constexpr uint32_t pairingCode = 0;  // Needed for the first time only.
constexpr const char* folder = "/Music";
constexpr int clockPin = 4, wordPin = 5, dataPin = 6;  // BCLK, LRC and DIN of the amplifier.

cyborg::NimbleLink radio;
cyborg::ServerClient server(radio);
cyborg::WifiLink wifi;
cyborg::MediaStream sound(wifi);
I2SClass speaker;

uint32_t read32(const uint8_t* at) { return at[0] | at[1] << 8 | at[2] << 16 | static_cast<uint32_t>(at[3]) << 24; }
uint16_t read16(const uint8_t* at) { return at[0] | at[1] << 8; }

// Goes through the parts of the file up to the samples, and sets the speaker up for them. end is where they end.
bool prepareSpeaker(uint32_t& end) {
  uint8_t head[12], part[8], format[16] = {};
  if (sound.readBytes(head, 12) != 12 || memcmp(head, "RIFF", 4) != 0 || memcmp(head + 8, "WAVE", 4) != 0) return false;
  while (sound.readBytes(part, 8) == 8) {
    const uint32_t length = read32(part + 4);
    end = length < sound.size() - sound.position() ? sound.position() + length : sound.size();
    if (memcmp(part, "data", 4) == 0) break;
    const uint32_t next = sound.position() + length + length % 2;
    if (memcmp(part, "fmt ", 4) == 0) sound.readBytes(format, sizeof(format));
    if (!sound.seek(next)) return false;
  }
  const uint16_t kind = read16(format), channels = read16(format + 2), bits = read16(format + 14);
  const uint32_t rate = read32(format + 4);
  if (kind != 1 || bits != 16 || channels < 1 || channels > 2 || rate < 8'000 || rate > 48'000) return false;
  speaker.end();
  return speaker.begin(I2S_MODE_STD, rate, I2S_DATA_BIT_WIDTH_16BIT, channels == 2 ? I2S_SLOT_MODE_STEREO : I2S_SLOT_MODE_MONO);
}

void play(const cyborg::StreamAddress& address) {
  uint32_t end = 0;
  if (sound.begin(address) != cyborg::Status::Ok || !prepareSpeaker(end)) {
    Serial.printf("  cannot be played: %s\n", cyborg::link::textOf(sound.status()));
    return sound.end();
  }
  for (const uint32_t since = millis(); sound.available() < 24 * 1024 && millis() - since < 2'000;) delay(5);  // Something in hand.
  int gaps = 0;
  static uint8_t samples[2 * 1024];
  while (sound.position() < end && !sound.isOver()) {
    if (sound.available() == 0) ++gaps;
    size_t length = sound.readBytes(samples, std::min<size_t>(sizeof(samples), end - sound.position()));
    // After a gap half a sample may be missing, which would swap left and right.
    while (length % 4 != 0 && sound.position() < end && !sound.isOver()) length += sound.readBytes(samples + length, 4 - length % 4);
    speaker.write(samples, length);  // Waits until the speaker has room, and so keeps the time.
  }
  Serial.printf("  %s, %d gaps\n", cyborg::link::textOf(sound.status()), gaps);
  sound.end();
}

void setup() {
  Serial.begin(115200);
  speaker.setPins(clockPin, wordPin, dataPin);
  cyborg::ConnectOptions options;
  options.gadgetName = "Music player";
  options.pairingCode = pairingCode;
  std::vector<cyborg::RemoteEntry> entries;
  if (server.connect(options) != cyborg::Status::Ok || server.listDirectory(folder, entries) != cyborg::Status::Ok) {
    Serial.println(server.lastError().c_str());
    return;
  }
  for (const cyborg::RemoteEntry& entry : entries) {
    String name = entry.name.c_str();
    name.toLowerCase();
    if (!name.endsWith(".wav")) continue;
    Serial.println(entry.name.c_str());
    cyborg::StreamAddress address;
    if (server.openStream(std::string(folder) + "/" + entry.name, address) != cyborg::Status::Ok) {
      Serial.printf("  %s\n", server.lastError().c_str());
      continue;
    }
    radio.end();  // Leaves the antenna and some memory to the sound. The next request starts Bluetooth again.
    play(address);
  }
  wifi.leave();
}

void loop() {}
