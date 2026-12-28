#include "AudioCodec.h"

#include <Arduino.h>
#include <driver/i2s_std.h>

#include "../config/Board.h"
#include "../core/Log.h"

namespace cyborg {

namespace {

// 0xBF is 0 dB. Software gain sets the volume, so full-scale audio never clips in the codec.
constexpr uint8_t speakerOutputLevel = 0xBF;
constexpr uint8_t microphoneGain = 0x10 | 10;  // 30 dB with the input stage enabled.

// Register values follow Waveshare's 08_ES8311 example for a 256 x fs master clock at 44.1 kHz.
constexpr uint8_t speakerStart[][2] = {
    {0x00, 0x1F}, {0x00, 0x00}, {0x00, 0x80},                // Reset, then power on as an I2S slave.
    {0x01, 0x3F}, {0x02, 0x00}, {0x03, 0x10}, {0x04, 0x10},  // Clocks from the MCLK pin.
    {0x05, 0x00}, {0x06, 0x03}, {0x07, 0x00}, {0x08, 0xFF},
    {0x09, 0x0C}, {0x0A, 0x0C},                              // 16-bit I2S in and out.
    {0x0D, 0x01}, {0x0E, 0x02}, {0x12, 0x00}, {0x13, 0x10},  // Analogue supply, DAC and output driver.
    {0x1C, 0x6A}, {0x37, 0x08}, {0x32, speakerOutputLevel},
};

// Espressif's esp_codec_dev suspend sequence for the ES8311.
constexpr uint8_t speakerStop[][2] = {
    {0x32, 0x00}, {0x17, 0x00}, {0x0E, 0xFF}, {0x12, 0x02}, {0x14, 0x00}, {0x0D, 0xFA}, {0x15, 0x00}, {0x02, 0x10},
    {0x00, 0x00}, {0x00, 0x1F}, {0x01, 0x30}, {0x01, 0x00}, {0x45, 0x00}, {0x0D, 0xFC}, {0x02, 0x00},
};

// Espressif's es7210 component, set for plain stereo I2S: microphones 1 and 2 on the first data line.
constexpr uint8_t microphoneStart[][2] = {
    {0x00, 0xFF}, {0x00, 0x32}, {0x09, 0x30}, {0x0A, 0x30}, {0x23, 0x2A}, {0x22, 0x0A}, {0x21, 0x2A}, {0x20, 0x0A},
    {0x11, 0x60}, {0x12, 0x00}, {0x40, 0xC3}, {0x41, 0x70}, {0x42, 0x70},
    {0x43, microphoneGain}, {0x44, microphoneGain}, {0x45, 0x00}, {0x46, 0x00},
    {0x47, 0x08}, {0x48, 0x08}, {0x49, 0xFF}, {0x4A, 0xFF},
    {0x07, 0x20}, {0x02, 0xC1}, {0x04, 0x01}, {0x05, 0x00}, {0x06, 0x04}, {0x4B, 0x0F}, {0x4C, 0xFF}, {0x00, 0x71}, {0x00, 0x41},
};

constexpr uint8_t microphoneStop[][2] = {
    {0x47, 0xFF}, {0x48, 0xFF}, {0x49, 0xFF}, {0x4A, 0xFF}, {0x4B, 0xFF}, {0x4C, 0xFF}, {0x40, 0xC0}, {0x01, 0x7F}, {0x06, 0x07},
};

template <size_t length>
constexpr size_t countOf(const uint8_t (&)[length][2]) {
  return length;
}

}  // namespace

bool AudioCodec::writeSequence(uint8_t address, const uint8_t (*sequence)[2], size_t length) {
  LockGuard guard(bus.mutex());
  for (size_t index = 0; index < length; ++index) {
    if (!bus.write(address, sequence[index][0], sequence[index][1])) return false;
  }
  return true;
}

bool AudioCodec::begin() {
  pinMode(board::audioAmplifier, OUTPUT);
  digitalWrite(board::audioAmplifier, LOW);
  speakerPresent = bus.isPresent(board::speakerCodecAddress);
  microphonesPresent = bus.isPresent(board::microphoneCodecAddress);
  if (speakerPresent) writeSequence(board::speakerCodecAddress, speakerStop, countOf(speakerStop));
  if (microphonesPresent) writeSequence(board::microphoneCodecAddress, microphoneStop, countOf(microphoneStop));
  if (!speakerPresent) logError("audio", "ES8311 did not answer");
  if (!microphonesPresent) logError("audio", "ES7210 did not answer");
  return speakerPresent;
}

bool AudioCodec::openBus() {
  if (output) return true;
  i2s_chan_config_t channels = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
  channels.auto_clear = true;  // Underruns play silence instead of repeating the last buffer.
  channels.dma_desc_num = dmaBuffers;
  channels.dma_frame_num = dmaFrames;
  i2s_std_config_t config = {
      .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(sampleRate),
      .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO),
      .gpio_cfg = {},
  };
  config.gpio_cfg.mclk = static_cast<gpio_num_t>(board::audioMasterClock);
  config.gpio_cfg.bclk = static_cast<gpio_num_t>(board::audioBitClock);
  config.gpio_cfg.ws = static_cast<gpio_num_t>(board::audioWordSelect);
  config.gpio_cfg.dout = static_cast<gpio_num_t>(board::audioDataOut);
  config.gpio_cfg.din = static_cast<gpio_num_t>(board::audioDataIn);
  if (i2s_new_channel(&channels, &output, &input) != ESP_OK) {
    logError("audio", "no I2S channel available");
    output = input = nullptr;
    return false;
  }
  if (i2s_channel_init_std_mode(output, &config) != ESP_OK || i2s_channel_init_std_mode(input, &config) != ESP_OK ||
      i2s_channel_enable(output) != ESP_OK) {
    logError("audio", "I2S configuration was rejected");
    closeBus();
    return false;
  }
  return true;
}

void AudioCodec::closeBus() {
  if (!output) return;
  i2s_channel_disable(output);
  i2s_del_channel(output);
  i2s_del_channel(input);
  output = input = nullptr;
}

bool AudioCodec::configureSpeaker() { return writeSequence(board::speakerCodecAddress, speakerStart, countOf(speakerStart)); }

bool AudioCodec::configureMicrophones() {
  return writeSequence(board::microphoneCodecAddress, microphoneStart, countOf(microphoneStart));
}

bool AudioCodec::start() {
  if (running) return true;
  if (!speakerPresent || !openBus()) return false;
  if (!configureSpeaker()) {
    logError("audio", "speaker codec rejected its configuration");
    if (!capturing) closeBus();
    return false;
  }
  digitalWrite(board::audioAmplifier, HIGH);
  running = true;
  return true;
}

void AudioCodec::stop() {
  if (!running) return;
  // The amplifier goes first so that powering down the codec is not audible.
  digitalWrite(board::audioAmplifier, LOW);
  writeSequence(board::speakerCodecAddress, speakerStop, countOf(speakerStop));
  running = false;
  if (!capturing) closeBus();
}

bool AudioCodec::write(const int16_t* frames, size_t count) {
  if (!running) return false;
  size_t written = 0;
  const size_t bytes = count * 2 * sizeof(int16_t);
  return i2s_channel_write(output, frames, bytes, &written, 1000) == ESP_OK && written == bytes;
}

bool AudioCodec::startCapture() {
  if (capturing) return true;
  if (!microphonesPresent || !openBus()) return false;
  if (!configureMicrophones() || i2s_channel_enable(input) != ESP_OK) {
    logError("audio", "microphones did not start");
    if (!running) closeBus();
    return false;
  }
  capturing = true;
  return true;
}

void AudioCodec::stopCapture() {
  if (!capturing) return;
  i2s_channel_disable(input);
  writeSequence(board::microphoneCodecAddress, microphoneStop, countOf(microphoneStop));
  capturing = false;
  if (!running) closeBus();
}

size_t AudioCodec::read(int16_t* frames, size_t count, uint32_t timeoutMs) {
  if (!capturing) return 0;
  size_t received = 0;
  i2s_channel_read(input, frames, count * 2 * sizeof(int16_t), &received, timeoutMs);
  return received / (2 * sizeof(int16_t));
}

}  // namespace cyborg
