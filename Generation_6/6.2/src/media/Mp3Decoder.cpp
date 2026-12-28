#include "Mp3Decoder.h"

#include <mp3dec.h>

#include <algorithm>
#include <cstring>

#include "ByteOrder.h"

namespace cyborg {

namespace {

constexpr size_t tagHeaderBytes = 10;
constexpr size_t longestTagText = 256;
constexpr int framesToSettle = 2;  // Layer III frames borrow bits from earlier ones, so the first after a jump are incomplete.
constexpr int attemptsToSync = 40;

uint32_t readSyncSafe32(const uint8_t* data) {
  return static_cast<uint32_t>(data[0] & 0x7F) << 21 | static_cast<uint32_t>(data[1] & 0x7F) << 14 |
         static_cast<uint32_t>(data[2] & 0x7F) << 7 | (data[3] & 0x7F);
}

void appendUtf8(std::string& text, uint32_t codePoint) {
  if (codePoint == 0) return;
  if (codePoint < 0x80) {
    text += static_cast<char>(codePoint);
  } else if (codePoint < 0x800) {
    text += static_cast<char>(0xC0 | codePoint >> 6);
    text += static_cast<char>(0x80 | (codePoint & 0x3F));
  } else {
    text += static_cast<char>(0xE0 | codePoint >> 12);
    text += static_cast<char>(0x80 | (codePoint >> 6 & 0x3F));
    text += static_cast<char>(0x80 | (codePoint & 0x3F));
  }
}

std::string decodeTagText(const uint8_t* data, size_t length) {
  std::string text;
  if (length < 2) return text;
  const uint8_t encoding = data[0];
  ++data;
  --length;
  if (encoding == 0) {
    for (size_t index = 0; index < length && data[index]; ++index) appendUtf8(text, data[index]);
  } else if (encoding == 3) {
    text.assign(reinterpret_cast<const char*>(data), strnlen(reinterpret_cast<const char*>(data), length));
  } else {
    bool bigEndian = encoding == 2;
    size_t index = 0;
    if (encoding == 1 && length >= 2) {
      bigEndian = data[0] == 0xFE;
      index = 2;
    }
    for (; index + 1 < length; index += 2) {
      const uint32_t unit = bigEndian ? data[index] << 8 | data[index + 1] : data[index + 1] << 8 | data[index];
      if (unit == 0) break;
      if (unit < 0xD800 || unit > 0xDFFF) appendUtf8(text, unit);
    }
  }
  return text;
}

}  // namespace

bool looksLikeMp3(const uint8_t* data, size_t length) {
  if (length >= 3 && std::memcmp(data, "ID3", 3) == 0) return true;
  return length >= 2 && data[0] == 0xFF && (data[1] & 0xE6) == 0xE2;  // Frame sync with Layer III.
}

void Mp3FrameDecoder::release() {
  if (handle) MP3FreeDecoder(handle);
  handle = nullptr;
}

bool Mp3FrameDecoder::reset() {
  release();
  handle = MP3InitDecoder();
  return handle != nullptr;
}

Mp3FrameDecoder::Result Mp3FrameDecoder::decode(uint8_t*& data, size_t& length, int16_t* samples) {
  Result result;
  while (handle && length > 4) {
    const int offset = MP3FindSyncWord(data, static_cast<int>(length));
    if (offset < 0) {
      data += length - 1;
      length = 1;
      return result;
    }
    data += offset;
    length -= offset;

    MP3FrameInfo info = {};
    if (MP3GetNextFrameInfo(handle, &info, data) != ERR_MP3_NONE || info.layer != 3 || info.samprate == 0) {
      ++data;
      --length;
      continue;
    }
    unsigned char* position = data;
    int left = static_cast<int>(length);
    const int error = MP3Decode(handle, &position, &left, samples, 0);
    if (error == ERR_MP3_INDATA_UNDERFLOW) return result;
    if (error == ERR_MP3_NONE || error == ERR_MP3_MAINDATA_UNDERFLOW) {
      data = position;
      length = static_cast<size_t>(left);
      if (error != ERR_MP3_NONE) continue;
      MP3GetLastFrameInfo(handle, &info);
      result.channels = static_cast<uint8_t>(info.nChans);
      result.frames = info.nChans > 0 ? info.outputSamps / info.nChans : 0;
      result.sampleRate = static_cast<uint32_t>(info.samprate);
      result.bitsPerSecond = static_cast<uint32_t>(info.bitrate);
      return result;
    }
    ++data;
    --length;
  }
  return result;
}

bool Mp3Decoder::open(OpenFile source) {
  file = std::move(source);
  buffer = allocateLarge<uint8_t>(bufferBytes);
  if (!buffer || !decoder.reset()) return false;
  readTags();
  return readFirstFrame() && seek(0);
}

void Mp3Decoder::readTags() {
  uint8_t header[tagHeaderBytes];
  file.seek(0);
  if (file.read(header, sizeof(header)) != sizeof(header) || std::memcmp(header, "ID3", 3) != 0) return;
  const uint8_t version = header[3];
  const uint32_t end = tagHeaderBytes + readSyncSafe32(header + 6);
  audioStart = std::min(end, file.size());
  if (version != 3 && version != 4) return;
  uint32_t position = tagHeaderBytes;
  while (position + tagHeaderBytes < end && (details.title.empty() || details.artist.empty())) {
    uint8_t frame[tagHeaderBytes];
    if (!file.seek(position) || file.read(frame, sizeof(frame)) != sizeof(frame) || frame[0] == 0) return;
    const uint32_t length = version == 4 ? readSyncSafe32(frame + 4) : readBig32(frame + 4);
    if (length == 0 || length > end - position) return;
    std::string* target = std::memcmp(frame, "TIT2", 4) == 0 ? &details.title : std::memcmp(frame, "TPE1", 4) == 0 ? &details.artist : nullptr;
    if (target) {
      uint8_t text[longestTagText];
      *target = decodeTagText(text, file.read(text, std::min<size_t>(length, sizeof(text))));
    }
    position += tagHeaderBytes + length;
  }
}

bool Mp3Decoder::readFirstFrame() {
  file.seek(audioStart);
  cursor = buffer.get();
  remaining = file.read(buffer.get(), bufferBytes);
  const HeapArray<int16_t> samples = allocateLarge<int16_t>(maximumBlockFrames * 2);
  if (!samples) return false;

  // Two consecutive frames that agree rule out a stray sync word in other data.
  for (int attempt = 0; attempt < attemptsToSync && remaining > 4; ++attempt) {
    const int offset = MP3FindSyncWord(cursor, static_cast<int>(remaining));
    if (offset < 0) return false;
    cursor += offset;
    remaining -= offset;
    const uint8_t* frame = cursor;
    const size_t frameLimit = remaining;
    const Mp3FrameDecoder::Result first = decoder.decode(cursor, remaining, samples.get());
    const Mp3FrameDecoder::Result second = decoder.decode(cursor, remaining, samples.get());
    if (first.frames == 0) return false;
    if (second.frames != 0 && (second.sampleRate != first.sampleRate || second.channels != first.channels)) continue;
    details.sampleRate = first.sampleRate;
    details.channels = first.channels;
    details.bitsPerSecond = second.frames ? second.bitsPerSecond : first.bitsPerSecond;
    if (details.bitsPerSecond > 0) {
      details.durationMs = static_cast<uint32_t>(static_cast<uint64_t>(file.size() - audioStart) * 8000 / details.bitsPerSecond);
    }
    readVariableRateHeader(frame, frameLimit, first.sampleRate, (frame[1] & 0x18) == 0x18, (frame[3] & 0xC0) == 0xC0);
    return true;
  }
  return false;
}

void Mp3Decoder::readVariableRateHeader(const uint8_t* frame, size_t length, uint32_t sampleRate, bool isMpeg1, bool isMono) {
  const size_t sideInfo = isMpeg1 ? (isMono ? 17 : 32) : (isMono ? 9 : 17);
  const uint8_t* header = frame + 4 + sideInfo;
  if (length < 4 + sideInfo + 120) return;
  if (std::memcmp(header, "Xing", 4) != 0 && std::memcmp(header, "Info", 4) != 0) return;
  const uint32_t flags = readBig32(header + 4);
  const uint8_t* field = header + 8;
  if (flags & 1) {
    const uint32_t frames = readBig32(field);
    field += 4;
    details.durationMs = static_cast<uint32_t>(static_cast<uint64_t>(frames) * (isMpeg1 ? 1152 : 576) * 1000 / sampleRate);
    if (details.durationMs > 0) {
      details.bitsPerSecond = static_cast<uint32_t>(static_cast<uint64_t>(file.size() - audioStart) * 8000 / details.durationMs);
    }
  }
  if (flags & 2) field += 4;
  if (flags & 4) {
    std::memcpy(seekTable, field, sizeof(seekTable));
    hasSeekTable = true;
  }
}

bool Mp3Decoder::refill() {
  std::memmove(buffer.get(), cursor, remaining);
  cursor = buffer.get();
  const size_t received = file.read(buffer.get() + remaining, bufferBytes - remaining);
  remaining += received;
  return received > 0;
}

size_t Mp3Decoder::decode(int16_t* samples) {
  bool moreData = true;
  while (moreData || remaining > 4) {
    if (remaining < 2 * Mp3FrameDecoder::longestFrame) moreData = refill();
    const Mp3FrameDecoder::Result result = decoder.decode(cursor, remaining, samples);
    if (result.frames > 0 && result.sampleRate == details.sampleRate && result.channels == details.channels) return result.frames;
    if (result.frames == 0 && !moreData) return 0;
  }
  return 0;
}

bool Mp3Decoder::seek(uint32_t milliseconds) {
  const uint32_t audioBytes = file.size() - audioStart;
  uint32_t offset = 0;
  if (milliseconds > 0 && details.durationMs > 0) {
    const float percent = std::min(99.0f, 100.0f * milliseconds / details.durationMs);
    if (hasSeekTable) {
      const int index = static_cast<int>(percent);
      const float from = seekTable[index], to = index < 99 ? seekTable[index + 1] : 256.0f;
      offset = static_cast<uint32_t>((from + (to - from) * (percent - index)) / 256.0f * audioBytes);
    } else {
      offset = static_cast<uint32_t>(percent / 100.0f * audioBytes);
    }
  }
  if (!file.seek(audioStart + offset) || !decoder.reset()) return false;
  cursor = buffer.get();
  remaining = 0;
  if (offset > 0) {
    const HeapArray<int16_t> discarded = allocateLarge<int16_t>(maximumBlockFrames * 2);
    for (int count = 0; discarded && count < framesToSettle; ++count) decode(discarded.get());
  }
  return true;
}

}  // namespace cyborg
