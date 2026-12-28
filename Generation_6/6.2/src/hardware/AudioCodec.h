#pragma once

#include <cstddef>
#include <cstdint>

#include "I2cBus.h"

struct i2s_channel_obj_t;

namespace cyborg {

// ES8311 speaker codec and ES7210 microphone converter on one I2S bus. Both directions share a clock,
// so everything runs at one rate and players resample to it.
class AudioCodec {
 public:
  static constexpr uint32_t sampleRate = 44100;
  static constexpr size_t dmaFrames = 256;
  static constexpr size_t dmaBuffers = 6;
  static constexpr uint32_t latencyFrames = dmaFrames * dmaBuffers;

  explicit AudioCodec(I2cBus& i2cBus) : bus(i2cBus) {}

  bool begin();  // Checks for the chips and leaves them powered down.
  bool start();  // Powers the speaker path.
  void stop();
  bool isRunning() const { return running; }

  // Blocks until the interleaved stereo frames are queued for DMA.
  bool write(const int16_t* frames, size_t count);

  bool startCapture();
  void stopCapture();
  size_t read(int16_t* frames, size_t count, uint32_t timeoutMs);  // Left is microphone 1, right is microphone 2.

 private:
  bool writeSequence(uint8_t address, const uint8_t (*sequence)[2], size_t length);
  bool openBus();
  void closeBus();
  bool configureSpeaker();
  bool configureMicrophones();

  I2cBus& bus;
  i2s_channel_obj_t* output = nullptr;
  i2s_channel_obj_t* input = nullptr;
  bool speakerPresent = false;
  bool microphonesPresent = false;
  bool running = false;
  bool capturing = false;
};

}  // namespace cyborg
