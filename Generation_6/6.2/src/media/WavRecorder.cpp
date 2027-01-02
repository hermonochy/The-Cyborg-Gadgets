#include "WavRecorder.h"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>

#include "ByteOrder.h"
#include "HalfRate.h"
#include "RingBuffer.h"

namespace cyborg {

namespace {

constexpr TaskConfig writerTask{"recorder", 8192, 4, Core::System, true};
constexpr size_t bufferSamples = 262144;  // Three seconds in the largest format.
constexpr size_t blockSamples = 4096;
constexpr size_t captureFrames = 256;
constexpr size_t headerBytes = 44;
constexpr uint32_t headerUpdateMs = 4000;
constexpr size_t peakHistory = 256;
constexpr uint32_t peaksPerSecond = 20;
constexpr float directCurrentPole = 0.9985f;  // Removes the microphones' constant offset, below about 10 Hz.

constexpr RecordingFormat formats[recordingQualityCount] = {
    {"Low", "11 kHz, speech only", AudioCodec::sampleRate / 4, 1},
    {"Standard", "22 kHz, clear speech", AudioCodec::sampleRate / 2, 1},
    {"High", "44.1 kHz, both microphones mixed", AudioCodec::sampleRate, 1},
    {"Stereo", "44.1 kHz, one microphone per side", AudioCodec::sampleRate, 2},
};

void fillHeader(uint8_t* header, const RecordingFormat& format, uint32_t dataBytes) {
  std::memcpy(header, "RIFF....WAVEfmt ", 16);
  writeLittle32(header + 4, dataBytes + headerBytes - 8);
  writeLittle32(header + 16, 16);
  writeLittle16(header + 20, 1);
  writeLittle16(header + 22, format.channels);
  writeLittle32(header + 24, format.sampleRate);
  writeLittle32(header + 28, format.bytesPerSecond());
  writeLittle16(header + 32, static_cast<uint16_t>(format.channels * 2));
  writeLittle16(header + 34, 16);
  std::memcpy(header + 36, "data", 4);
  writeLittle32(header + 40, dataBytes);
}

}  // namespace

const RecordingFormat& formatOf(RecordingQuality quality) { return formats[std::min<int>(static_cast<int>(quality), recordingQualityCount - 1)]; }

struct WavRecorder::State {
  OpenFile file;
  FileService::Lease lease;
  RecordingFormat format;
  uint64_t largestBytes = 0;
  Ended ended;
  RingBuffer<int16_t> buffer;
  std::atomic<bool> isPaused{false};
  std::atomic<bool> finishing{false};
  std::atomic<uint32_t> samples{0};  // Of all channels.
  Signal written;

  // Only used by the capture task.
  HalfRate halves[2];
  float offsetInput[2] = {}, offsetOutput[2] = {};
  int blockPeak = 0;
  uint32_t framesInPeak = 0;

  std::array<std::atomic<uint8_t>, peakHistory> peaks{};
  std::atomic<uint32_t> peakCount{0};

  void capture(const int16_t* frames, size_t count);
  void notePeak(int peak, size_t frames);
  bool updateHeader();
};

void WavRecorder::State::notePeak(int peak, size_t frames) {
  blockPeak = std::max(blockPeak, peak);
  framesInPeak += static_cast<uint32_t>(frames);
  if (framesInPeak < AudioCodec::sampleRate / peaksPerSecond) return;
  framesInPeak = 0;
  peaks[peakCount % peakHistory] = static_cast<uint8_t>(std::min(255, blockPeak >> 7));
  ++peakCount;
  blockPeak = 0;
}

void WavRecorder::State::capture(const int16_t* frames, size_t count) {
  if (isPaused) return;
  int16_t output[captureFrames * 2];
  count = std::min(count, captureFrames);
  int peak = 0;
  for (size_t index = 0; index < count; ++index) {
    float cleaned[2];
    for (int side = 0; side < 2; ++side) {
      const auto input = static_cast<float>(frames[index * 2 + side]);
      offsetOutput[side] = input - offsetInput[side] + directCurrentPole * offsetOutput[side];
      offsetInput[side] = input;
      cleaned[side] = offsetOutput[side];
    }
    const auto store = [&](size_t position, float value) {
      output[position] = static_cast<int16_t>(std::clamp(value, -32768.0f, 32767.0f));
      peak = std::max(peak, std::abs(static_cast<int>(output[position])));
    };
    if (format.channels == 2) {
      store(index * 2, cleaned[0]);
      store(index * 2 + 1, cleaned[1]);
    } else {
      store(index, (cleaned[0] + cleaned[1]) / 2);
    }
  }
  notePeak(peak, count);
  size_t length = count * format.channels;
  if (format.sampleRate <= AudioCodec::sampleRate / 2) length = halves[0].process(output, length, output);
  if (format.sampleRate <= AudioCodec::sampleRate / 4) length = halves[1].process(output, length, output);
  if (buffer.space() >= length) buffer.write(output, length);  // All or nothing keeps the sides from swapping.
}

bool WavRecorder::State::updateHeader() {
  uint8_t header[headerBytes];
  const uint32_t bytes = samples * sizeof(int16_t);
  fillHeader(header, format, bytes);
  return file.seek(0) && file.write(header, sizeof(header)) && file.seek(headerBytes + bytes) && file.flush();
}

bool WavRecorder::start(const std::string& path, RecordingQuality quality, uint64_t largestBytes, Ended whenEnded) {
  if (state) return false;
  waitUntilWritten();
  auto created = std::make_shared<State>();
  created->format = formatOf(quality);
  created->largestBytes = std::min<uint64_t>(largestBytes, 0xF0000000u);  // WAV files end at 4 GB.
  created->ended = std::move(whenEnded);
  created->file = files.open(path, true);
  if (!created->file || !created->updateHeader() || !created->buffer.allocate(bufferSamples)) return false;
  created->lease = files.lease(path);
  if (!audio.startCapture([created](const int16_t* frames, size_t count) { created->capture(frames, count); })) return false;
  if (!startTask(writerTask, [created] { write(created); })) {
    audio.stopCapture();
    return false;
  }
  state = created;
  return true;
}

void WavRecorder::write(const std::shared_ptr<State>& state) {
  const HeapArray<int16_t> block = allocateFast<int16_t>(blockSamples);
  const char* problem = block ? nullptr : "Not enough memory";
  uint32_t headerWrittenAt = uptimeMs();
  while (block) {
    const bool isLast = state->finishing;
    const size_t count = state->buffer.available() >= blockSamples || isLast ? state->buffer.read(block.get(), blockSamples) : 0;
    if (count > 0) {
      if ((state->samples + count) * sizeof(int16_t) + headerBytes > state->largestBytes) {
        problem = "The storage is full";
        break;
      }
      if (!state->file.write(block.get(), count * sizeof(int16_t))) {
        problem = "The storage is full or was removed";
        break;
      }
      state->samples += static_cast<uint32_t>(count);
    } else if (isLast) {
      break;
    } else {
      sleepMs(20);
    }
    if (uptimeMs() - headerWrittenAt > headerUpdateMs) {
      state->updateHeader();
      headerWrittenAt = uptimeMs();
    }
  }
  state->updateHeader();
  state->file.close();
  state->lease.release();
  if (state->ended) state->ended(problem);
  state->written.give();
}

void WavRecorder::setPaused(bool paused) {
  if (state) state->isPaused = paused;
}

void WavRecorder::stop() {
  if (!state) return;
  audio.stopCapture();
  state->finishing = true;
  finishing = state;
  state.reset();
}

void WavRecorder::waitUntilWritten() {
  if (const std::shared_ptr<State> last = finishing.lock()) last->written.take(5000);
  finishing.reset();
}

uint32_t WavRecorder::recordedMs() const {
  return state ? static_cast<uint32_t>(static_cast<uint64_t>(state->samples) * 1000 / (state->format.sampleRate * state->format.channels)) : 0;
}

int WavRecorder::level() const {
  if (!state || state->peakCount == 0) return 0;
  return state->peaks[(state->peakCount - 1) % peakHistory] * 100 / 255;
}

std::vector<uint8_t> WavRecorder::recentPeaks(size_t count) const {
  std::vector<uint8_t> result;
  if (!state) return result;
  const uint32_t total = state->peakCount, wanted = std::min<uint32_t>({static_cast<uint32_t>(count), total, peakHistory - 1});
  for (uint32_t index = total - wanted; index < total; ++index) result.push_back(state->peaks[index % peakHistory]);
  return result;
}

}  // namespace cyborg
