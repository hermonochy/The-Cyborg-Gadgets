#include "PacketDecoder.h"

#include <algorithm>
#include <cstring>

#include "../core/Rtos.h"
#include "../vendor/helix-aac/aacdec.h"
#include "../vendor/memory.h"
#include "../vendor/opus/include/opus.h"
#include "../vendor/single/pl_mpeg_stream.h"
#include "ByteOrder.h"
#include "Mp3Decoder.h"

extern "C" {
extern char* global_stack;  // The working memory that Opus shares between all its decoders.
extern char* scratch_ptr;
}

namespace cyborg {

namespace {

constexpr size_t pcmFrames = 1024;

class PcmPackets : public PacketDecoder {
 public:
  explicit PcmPackets(const AudioFormat& description) : format(description), samples(pcmFrames * 2) {}
  void decode(uint8_t* data, size_t length, const Sink& sink) override {
    const WaveFormat& wave = format.wave;
    if (format.isBigEndian) turnBytes(data, length, wave.bitsPerSample / 8);
    for (size_t frames = length / wave.blockAlign; frames > 0;) {
      const size_t count = std::min(frames, pcmFrames);
      convertPcm(wave, data, count, samples.data());
      if (!sink({samples.data(), count, wave.sampleRate, static_cast<uint8_t>(wave.channels)})) return;
      data += count * wave.blockAlign;
      frames -= count;
    }
  }

 private:
  static void turnBytes(uint8_t* data, size_t length, int width) {
    if (width == 1) {
      for (size_t index = 0; index < length; ++index) data[index] ^= 0x80;  // These files store signed bytes.
      return;
    }
    for (size_t index = 0; index + width <= length; index += width) std::reverse(data + index, data + index + width);
  }

  AudioFormat format;
  LargeVector<int16_t> samples;
};

class ImaPackets : public PacketDecoder {
 public:
  explicit ImaPackets(const WaveFormat& wave) : format(wave), samples(imaFramesPerBlock(wave) * wave.channels) {}
  void decode(uint8_t* data, size_t length, const Sink& sink) override {
    for (; length >= format.blockAlign; data += format.blockAlign, length -= format.blockAlign) {
      decodeImaBlock(format, data, samples.data());
      if (!sink({samples.data(), imaFramesPerBlock(format), format.sampleRate, static_cast<uint8_t>(format.channels)})) return;
    }
  }

 private:
  WaveFormat format;
  LargeVector<int16_t> samples;
};

// AVI files cut the stream anywhere, so what is left of a frame waits for the next packet.
class Mp3Packets : public PacketDecoder {
 public:
  Mp3Packets() : held(8192), samples(1152 * 2) { frames.reset(); }
  void decode(uint8_t* data, size_t length, const Sink& sink) override {
    while (length > 0) {
      const size_t count = std::min(length, held.size() - heldBytes);
      std::memcpy(held.data() + heldBytes, data, count);
      heldBytes += count;
      data += count;
      length -= count;
      uint8_t* cursor = held.data();
      size_t remaining = heldBytes;
      bool goesOn = true;
      while (goesOn) {
        const Mp3FrameDecoder::Result result = frames.decode(cursor, remaining, samples.data());
        if (result.frames == 0) break;
        goesOn = sink({samples.data(), result.frames, result.sampleRate, result.channels});
      }
      std::memmove(held.data(), cursor, remaining);
      heldBytes = remaining == held.size() ? 0 : remaining;
      if (!goesOn) return;
    }
  }
  void reset() override {
    heldBytes = 0;
    frames.reset();
  }

 private:
  Mp3FrameDecoder frames;
  LargeVector<uint8_t> held;
  LargeVector<int16_t> samples;
  size_t heldBytes = 0;
};

class Mp2Packets : public PacketDecoder {
 public:
  Mp2Packets() : samples(PLM_AUDIO_SAMPLES_PER_FRAME * 2) { reset(); }
  ~Mp2Packets() override { release(); }
  bool isReady() const { return decoder != nullptr; }

  void decode(uint8_t* data, size_t length, const Sink& sink) override {
    if (held.size() + length > 16384) held.clear();
    held.insert(held.end(), data, data + length);
    // The library keeps whatever settings it finds first, so it only gets frames that are followed by another.
    size_t at = 0;
    while (held.size() - at > 4) {
      const size_t frame = frameBytes(held.data() + at);
      if (frame == 0) {
        ++at;
        continue;
      }
      if (held.size() - at < frame + 4) break;
      if (frameBytes(held.data() + at + frame) == 0) {
        ++at;
        continue;
      }
      plm_buffer_write(buffer, held.data() + at, frame);
      at += frame;
      while (const plm_samples_t* sound = plm_audio_decode(decoder)) {
        for (size_t index = 0; index < samples.size(); ++index) samples[index] = static_cast<int16_t>(std::clamp(sound->interleaved[index], -1.0f, 1.0f) * 32767);
        if (!sink({samples.data(), sound->count, static_cast<uint32_t>(plm_audio_get_samplerate(decoder)), 2})) return;
      }
    }
    held.erase(held.begin(), held.begin() + static_cast<std::ptrdiff_t>(at));
  }
  void reset() override {
    release();
    held.clear();
    buffer = plm_buffer_create_with_capacity(8192);
    decoder = plm_audio_create_with_buffer(buffer, 1);
  }

 private:
  void release() {
    if (decoder) plm_audio_destroy(decoder);
    decoder = nullptr;
  }

  static size_t frameBytes(const uint8_t* header) {  // Zero when there is no MPEG-1 Layer II frame here.
    static constexpr uint16_t bitRates[] = {0, 32, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 384, 0};
    static constexpr uint32_t sampleRates[] = {44100, 48000, 32000, 0};
    if (header[0] != 0xFF || (header[1] & 0xFE) != 0xFC) return 0;
    const uint32_t bits = bitRates[header[2] >> 4], rate = sampleRates[header[2] >> 2 & 3];
    return bits == 0 || rate == 0 ? 0 : 144000 * bits / rate + (header[2] >> 1 & 1);
  }

  LargeVector<int16_t> samples;
  LargeVector<uint8_t> held;
  plm_buffer_t* buffer = nullptr;
  plm_audio_t* decoder = nullptr;
};

class AacPackets : public PacketDecoder {
 public:
  explicit AacPackets(const AudioFormat& description) : format(description), samples(2048 * 2) { reset(); }
  ~AacPackets() override { release(); }
  bool isReady() const { return handle != nullptr; }

  void decode(uint8_t* data, size_t length, const Sink& sink) override {
    if (!handle) return;
    auto remaining = static_cast<int>(length);
    unsigned char* cursor = data;
    while (remaining > 0) {
      if (AACDecode(handle, &cursor, &remaining, samples.data()) != ERR_AAC_NONE) return reset();
      AACFrameInfo info;
      AACGetLastFrameInfo(handle, &info);
      if (info.outputSamps <= 0 || info.nChans < 1 || info.nChans > 2) return;
      if (!sink({samples.data(), static_cast<size_t>(info.outputSamps / info.nChans), static_cast<uint32_t>(info.sampRateOut), static_cast<uint8_t>(info.nChans)})) return;
      if (!isStream()) return;  // One frame per packet.
    }
  }

  void reset() override {
    release();
    handle = AACInitDecoder();
    if (!handle || isStream()) return;
    AACFrameInfo info = {};
    info.nChans = format.wave.channels;
    info.sampRateCore = static_cast<int>(format.wave.sampleRate);
    info.profile = AAC_PROFILE_LC;
    AACSetRawBlockParams(handle, 0, &info);
  }

 private:
  bool isStream() const { return format.setup.empty(); }  // Every frame brings its own header.
  void release() {
    if (handle) AACFreeDecoder(handle);
    handle = nullptr;
  }

  AudioFormat format;
  LargeVector<int16_t> samples;
  HAACDecoder handle = nullptr;
};

class OpusPackets : public PacketDecoder {
 public:
  explicit OpusPackets(const AudioFormat& description) : channels(description.wave.channels), samples(longestFrame * 2) {
    LockGuard guard(sharedMemory());
    ++users();
    int error = 0;
    decoder = opus_decoder_create(48000, channels, &error);
    if (decoder && description.setup.size() >= 18) opus_decoder_ctl(decoder, OPUS_SET_GAIN(static_cast<int16_t>(readLittle16(description.setup.data() + 16))));
  }
  ~OpusPackets() override {
    LockGuard guard(sharedMemory());
    if (decoder) opus_decoder_destroy(decoder);
    if (--users() > 0) return;
    vendorFree(global_stack);
    global_stack = scratch_ptr = nullptr;
  }
  bool isReady() const { return decoder != nullptr; }

  void decode(uint8_t* data, size_t length, const Sink& sink) override {
    int frames;
    {
      LockGuard guard(sharedMemory());
      frames = opus_decode(decoder, data, static_cast<opus_int32>(length), samples.data(), longestFrame, 0);
    }
    if (frames > 0) sink({samples.data(), static_cast<size_t>(frames), 48000, static_cast<uint8_t>(channels)});
  }
  void reset() override {
    LockGuard guard(sharedMemory());
    opus_decoder_ctl(decoder, OPUS_RESET_STATE);
  }

 private:
  static constexpr int longestFrame = 5760;
  static Mutex& sharedMemory() {
    static Mutex mutex;
    return mutex;
  }
  static int& users() {
    static int count = 0;
    return count;
  }

  int channels;
  LargeVector<int16_t> samples;
  OpusDecoder* decoder = nullptr;
};

template <typename Decoder>
std::unique_ptr<PacketDecoder> whenReady(std::unique_ptr<Decoder> decoder) {
  if (!decoder->isReady()) return nullptr;
  return decoder;
}

}  // namespace

std::unique_ptr<PacketDecoder> createPacketDecoder(const AudioFormat& format) {
  const WaveFormat& wave = format.wave;
  try {
    switch (format.coding) {
      case AudioCoding::Pcm:
        return isPlayablePcm(wave) ? std::make_unique<PcmPackets>(format) : nullptr;
      case AudioCoding::Ima:
        return isPlayableIma(wave) ? std::make_unique<ImaPackets>(wave) : nullptr;
      case AudioCoding::Mp3:
        return std::make_unique<Mp3Packets>();
      case AudioCoding::Mp2:
        return whenReady(std::make_unique<Mp2Packets>());
      case AudioCoding::Aac:
        return whenReady(std::make_unique<AacPackets>(format));
      case AudioCoding::Opus:
        return wave.channels == 1 || wave.channels == 2 ? whenReady(std::make_unique<OpusPackets>(format)) : nullptr;
      case AudioCoding::None:
        break;
    }
  } catch (const std::bad_alloc&) {
  }
  return nullptr;
}

}  // namespace cyborg
