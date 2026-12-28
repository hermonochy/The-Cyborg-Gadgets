#include "WavRecorder.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>

#include "ByteOrder.h"

namespace cyborg {

namespace {

constexpr TaskConfig writerTask{"recorder", 6144, 4, Core::System};
constexpr size_t bufferSamples = 131072;  // About three seconds.
constexpr size_t blockSamples = 4096;
constexpr size_t headerBytes = 44;

void fillHeader(uint8_t* header, uint32_t dataBytes) {
  std::memcpy(header, "RIFF....WAVEfmt ", 16);
  writeLittle32(header + 4, dataBytes + headerBytes - 8);
  writeLittle32(header + 16, 16);
  writeLittle16(header + 20, 1);
  writeLittle16(header + 22, 1);
  writeLittle32(header + 24, AudioCodec::sampleRate);
  writeLittle32(header + 28, AudioCodec::sampleRate * 2);
  writeLittle16(header + 32, 2);
  writeLittle16(header + 34, 16);
  std::memcpy(header + 36, "data", 4);
  writeLittle32(header + 40, dataBytes);
}

}  // namespace

struct WavRecorder::State {
  OpenFile file;
  FileService::Lease lease;
  RingBuffer<int16_t> buffer;
  std::atomic<bool> finishing{false};
  std::atomic<uint32_t> samples{0};
  std::atomic<int> peak{0};
  Signal written;
};

bool WavRecorder::start(const std::string& path) {
  if (state) return false;
  auto created = std::make_shared<State>();
  created->file = files.open(path, true);
  uint8_t header[headerBytes];
  fillHeader(header, 0);
  if (!created->file || !created->file.write(header, sizeof(header)) || !created->buffer.allocate(bufferSamples)) return false;
  created->lease = files.lease(path);
  const bool capturing = audio.startCapture([created](const int16_t* frames, size_t count) {
    int16_t mono[256];
    int peak = 0;
    for (size_t index = 0; index < count && index < 256; ++index) {
      mono[index] = static_cast<int16_t>((frames[index * 2] + frames[index * 2 + 1]) / 2);
      peak = std::max(peak, std::abs(static_cast<int>(mono[index])));
    }
    created->buffer.write(mono, std::min<size_t>(count, 256));
    created->peak = peak * 100 / 32768;
  });
  if (!capturing) return false;
  state = created;
  return startTask(writerTask, [created] { write(created); });
}

void WavRecorder::write(const std::shared_ptr<State>& state) {
  const HeapArray<int16_t> block = allocateFast<int16_t>(blockSamples);
  while (block) {
    const bool last = state->finishing;
    const size_t count = state->buffer.available() >= blockSamples || last ? state->buffer.read(block.get(), blockSamples) : 0;
    if (count > 0) {
      if (!state->file.write(block.get(), count * sizeof(int16_t))) break;
      state->samples += static_cast<uint32_t>(count);
    } else if (last) {
      break;
    } else {
      sleepMs(20);
    }
  }
  uint8_t header[headerBytes];
  fillHeader(header, state->samples * sizeof(int16_t));
  state->file.seek(0);
  state->file.write(header, sizeof(header));
  state->file.close();
  state->written.give();
}

void WavRecorder::stop() {
  if (!state) return;
  audio.stopCapture();
  state->finishing = true;
  state->written.take(5000);
  state.reset();
}

uint32_t WavRecorder::recordedMs() const { return state ? static_cast<uint32_t>(static_cast<uint64_t>(state->samples) * 1000 / AudioCodec::sampleRate) : 0; }

int WavRecorder::level() const { return state ? state->peak.load() : 0; }

}  // namespace cyborg
