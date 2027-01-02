#include "MpegReader.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "../core/Rtos.h"

namespace cyborg {

namespace {

constexpr uint8_t pictureCode = 0x00, sequenceCode = 0xB3, extensionCode = 0xB5, groupCode = 0xB8;
constexpr uint8_t packCode = 0xBA, systemCode = 0xBB, privateCode = 0xBD, endCode = 0xB9;
constexpr size_t largestBacklog = 512 * 1024;
constexpr uint32_t tailBytes = 256 * 1024;
constexpr double frameRates[] = {0, 24000 / 1001.0, 24, 25, 30000 / 1001.0, 30, 50, 60000 / 1001.0, 60};
constexpr double pixelHeights[] = {0, 1, 0.6735, 0.7031, 0.7615, 0.8055, 0.8437, 0.8935, 0.9157, 0.9815, 1.0255, 1.0695, 1.0950, 1.1575, 1.2015};
constexpr double unknownTime = -1;

double readStamp(const uint8_t* data) {
  const uint64_t ticks = static_cast<uint64_t>(data[0] >> 1 & 7) << 30 | static_cast<uint64_t>(data[1]) << 22 | static_cast<uint64_t>(data[2] >> 1) << 15 |
                         static_cast<uint64_t>(data[3]) << 7 | data[4] >> 1;
  return static_cast<double>(ticks) / 90;
}

// The next 00 00 01 xx at or after from; npos when there is none.
size_t findCode(const LargeVector<uint8_t>& data, size_t from) {
  for (size_t at = from; at + 4 <= data.size(); ++at) {
    if (data[at + 2] > 1) {
      at += 2;
    } else if (data[at] == 0 && data[at + 1] == 0 && data[at + 2] == 1) {
      return at;
    }
  }
  return std::string::npos;
}

}  // namespace

MovieError MpegReader::open(OpenFile source) {
  file = std::make_unique<FileSource>(std::move(source));
  input = std::make_unique<BufferedSource>(*file, 8192);
  uint8_t start[4];
  if (!input->readExactly(start, sizeof(start)) || start[0] != 0 || start[1] != 0 || start[2] != 1) return MovieError::NotMovie;
  isPlain = start[3] == sequenceCode;
  if (!isPlain && start[3] != packCode) return MovieError::NotMovie;
  restart(0);
  details.container = "MPEG";

  bool hasVideo = false, hasSound = false;
  for (int count = 0; count < 400 && !(hasVideo && hasSound); ++count) {
    Kind kind;
    double time;
    if (!nextPart(kind, part, time)) break;
    if (time >= 0 && (firstTimeMs < 0 || time < firstTimeMs)) firstTimeMs = time;
    if (kind == Kind::Audio && !hasSound) {
      for (size_t at = 0; at + 4 <= part.size() && !hasSound; ++at) {
        // An MPEG audio frame of Layer II or III.
        if (part[at] != 0xFF || (part[at + 1] & 0xF8) != 0xF8) continue;
        const int layer = 4 - (part[at + 1] >> 1 & 3), rate = part[at + 2] >> 2 & 3, bits = part[at + 2] >> 4;
        if ((layer != 2 && layer != 3) || rate == 3 || bits == 0 || bits == 15) continue;
        static constexpr uint32_t rates[] = {44100, 48000, 32000};
        details.audio.coding = layer == 2 ? AudioCoding::Mp2 : AudioCoding::Mp3;
        details.audio.wave.sampleRate = rates[rate];
        details.audio.wave.channels = part[at + 3] >> 6 == 3 ? 1 : 2;
        hasSound = true;
      }
    } else if (kind == Kind::Video && !hasVideo) {
      pictures.insert(pictures.end(), part.begin(), part.end());
      for (size_t at = findCode(pictures, 0); at != std::string::npos; at = findCode(pictures, at + 4)) {
        if (pictures[at + 3] == extensionCode) isMpeg2 = true;
        if (pictures[at + 3] == pictureCode && details.width > 0) hasVideo = true;
        if (pictures[at + 3] != sequenceCode || at + 8 > pictures.size() || details.width > 0) continue;
        details.width = pictures[at + 4] << 4 | pictures[at + 5] >> 4;
        details.height = (pictures[at + 5] & 15) << 8 | pictures[at + 6];
        const size_t aspect = pictures[at + 7] >> 4, rate = pictures[at + 7] & 15;
        details.framesPerSecond = rate < std::size(frameRates) ? frameRates[rate] : 0;
        if (aspect > 0 && aspect < std::size(pixelHeights)) details.pixelAspect = 1 / pixelHeights[aspect];
      }
    }
    if (isPlain && count > 60) break;
  }
  if (isMpeg2) return MovieError::UnsupportedVideo;
  if (!hasVideo || details.framesPerSecond <= 0) return MovieError::NoVideo;
  details.video = VideoCoding::Mpeg1;
  if (firstTimeMs < 0) firstTimeMs = 0;
  if (!isPlain) {
    const double last = lastTime();
    if (last > firstTimeMs) details.durationMs = static_cast<uint32_t>(last - firstTimeMs + 1000 / details.framesPerSecond);
  }
  restart(0);
  return MovieError::None;
}

void MpegReader::restart(uint32_t position) {
  input->seek(position);
  pictures.clear();
  searchedTo = given = 0;
  atEnd = false;
  stamps.clear();
  hasGroupTime = position == 0;
  groupStartMs = 0;
  highestNumber = -1;
  soundFromMs = 0;
  needsKey = position > 0;
}

double MpegReader::lastTime() {
  double last = 0;
  input->seek(file->size() > tailBytes ? file->size() - tailBytes : 0);
  Kind kind;
  double time;
  while (nextPart(kind, part, time)) last = std::max(last, time);
  return last;
}

bool MpegReader::nextPart(Kind& kind, LargeVector<uint8_t>& payload, double& timeMs) {
  kind = Kind::None;
  timeMs = unknownTime;
  payload.clear();
  if (isPlain) {
    payload.resize(4096);
    payload.resize(input->read(payload.data(), payload.size()));
    kind = Kind::Video;
    return !payload.empty();
  }
  uint32_t window = 0xFFFFFFFF;
  uint32_t scanned = 0;
  for (;;) {
    uint8_t value;
    if (input->read(&value, 1) != 1) return false;
    if (++scanned % 4096 == 0) breathe();
    window = window << 8 | value;
    if (window >> 8 != 1) continue;
    if (value == endCode) return false;
    if (value < privateCode && value != systemCode) continue;  // Pack headers are skipped byte by byte.
    uint8_t size[2];
    if (!input->readExactly(size, sizeof(size))) return false;
    const uint32_t length = static_cast<uint32_t>(size[0]) << 8 | size[1];
    const bool isVideo = value >= 0xE0 && value <= 0xEF, isAudio = value >= 0xC0 && value <= 0xDF;
    if (!isVideo && !isAudio) {
      if (!input->skip(length)) return false;
      window = 0xFFFFFFFF;
      continue;
    }
    payload.resize(length);
    const size_t received = input->read(payload.data(), length);
    payload.resize(received);
    size_t at = 0;
    if (received > 0 && (payload[0] & 0xC0) == 0x80 && received >= 9) {  // MPEG-2 packets around the data.
      if (payload[1] & 0x80 && received >= 14) timeMs = readStamp(payload.data() + 9);
      at = 9u + payload[8];
    } else {
      while (at < received && payload[at] == 0xFF) ++at;
      if (at < received && (payload[at] & 0xC0) == 0x40) at += 2;
      if (at + 5 <= received && ((payload[at] & 0xF0) == 0x20 || (payload[at] & 0xF0) == 0x30)) {
        timeMs = readStamp(payload.data() + at);
        at += (payload[at] & 0xF0) == 0x20 ? 5 : 10;
      } else {
        ++at;
      }
    }
    payload.erase(payload.begin(), payload.begin() + static_cast<std::ptrdiff_t>(std::min(at, received)));
    kind = isVideo ? Kind::Video : Kind::Audio;
    return true;
  }
}

// Whether the backlog holds one whole picture with the headers before it, and how long it is.
bool MpegReader::completePicture(size_t& length) {
  bool hasPicture = false;
  for (size_t at = findCode(pictures, searchedTo); at != std::string::npos; at = findCode(pictures, at + 4)) {
    const uint8_t code = pictures[at + 3];
    if (code != pictureCode && code != sequenceCode && code != groupCode) continue;
    // Headers belong to the picture that follows them.
    hasPicture = false;
    for (size_t before = findCode(pictures, 0); before < at; before = findCode(pictures, before + 4)) hasPicture = hasPicture || pictures[before + 3] == pictureCode;
    if (hasPicture) {
      length = at;
      return true;
    }
    searchedTo = at + 4;
  }
  searchedTo = std::max(searchedTo, pictures.size() > 3 ? pictures.size() - 3 : 0);
  if (!atEnd || pictures.empty()) return false;
  length = pictures.size();
  return true;
}

void MpegReader::drop(size_t length) {
  pictures.erase(pictures.begin(), pictures.begin() + static_cast<std::ptrdiff_t>(length));
  for (Stamp& stamp : stamps) stamp.from = stamp.from > length ? stamp.from - length : 0;
  given = searchedTo = 0;
}

MoviePacket MpegReader::next() {
  MoviePacket packet;
  if (given > 0) drop(given);
  readOffset = 0;
  for (;;) {
    size_t length;
    if (completePicture(length)) {
      size_t picture = findCode(pictures, 0);
      bool startsGroup = false;
      while (picture < length && pictures[picture + 3] != pictureCode) {
        startsGroup = startsGroup || pictures[picture + 3] == groupCode;
        picture = findCode(pictures, picture + 4);
      }
      if (picture >= length || picture + 6 > pictures.size()) {
        drop(length);
        if (atEnd && pictures.empty()) return packet;
        continue;
      }
      const double frameMs = 1000 / details.framesPerSecond;
      const int number = pictures[picture + 4] << 2 | pictures[picture + 5] >> 6, type = pictures[picture + 5] >> 3 & 7;
      if (!stamps.empty() && picture >= stamps.front().from) {
        groupStartMs = stamps.front().timeMs - firstTimeMs - number * frameMs;
        stamps.erase(stamps.begin());
        hasGroupTime = true;
      } else if (startsGroup) {  // Not every group brings a time stamp. This one follows straight after the last.
        groupStartMs += (highestNumber + 1) * frameMs;
      }
      highestNumber = startsGroup ? number : std::max(highestNumber, number);
      given = length;
      currentIsVideo = true;
      packet.kind = PacketKind::Video;
      packet.isKey = type == 1;
      packet.length = static_cast<uint32_t>(length);
      packet.timeMs = static_cast<uint32_t>(std::max(0.0, std::round(groupStartMs + number * frameMs)));
      if (needsKey && (!packet.isKey || !hasGroupTime)) {
        drop(length);
        continue;
      }
      needsKey = false;
      return packet;
    }
    if (atEnd) return packet;
    Kind kind;
    double time;
    if (!nextPart(kind, part, time)) {
      atEnd = true;
      continue;
    }
    if (kind == Kind::Video) {
      if (pictures.size() + part.size() > largestBacklog) drop(pictures.size());
      if (time >= 0) stamps.push_back({pictures.size() > 3 ? pictures.size() - 3 : 0, time});
      pictures.insert(pictures.end(), part.begin(), part.end());
    } else if (kind == Kind::Audio && details.hasAudio()) {
      const double soundMs = time - firstTimeMs;
      if (soundFromMs > 0 && (time < 0 || soundMs < soundFromMs)) continue;  // Sound comes earlier in the file than the picture it belongs to.
      std::swap(soundPart, part);
      currentIsVideo = false;
      packet.kind = PacketKind::Audio;
      packet.length = static_cast<uint32_t>(soundPart.size());
      packet.timeMs = time >= 0 ? static_cast<uint32_t>(std::max(0.0, time - firstTimeMs)) : 0;
      return packet;
    }
  }
}

size_t MpegReader::read(uint8_t* buffer, size_t capacity) {
  const LargeVector<uint8_t>& data = currentIsVideo ? pictures : soundPart;
  const size_t end = currentIsVideo ? given : soundPart.size();
  const size_t count = std::min(capacity, end - std::min(end, readOffset));
  std::memcpy(buffer, data.data() + readOffset, count);
  readOffset += count;
  return count;
}

uint32_t MpegReader::seek(uint32_t milliseconds, uint32_t) {
  if (milliseconds == 0 || details.durationMs == 0) {
    restart(0);
    return 0;
  }
  double fraction = static_cast<double>(milliseconds) / details.durationMs;
  uint32_t reached = 0;
  // The first guess is rarely further off than a second or two; a second one corrects for a changing bit rate.
  for (int attempt = 0; attempt < 3; ++attempt) {
    const auto position = static_cast<uint32_t>(std::clamp(fraction, 0.0, 0.999) * file->size());
    restart(position);
    MoviePacket packet = next();
    while (packet.kind == PacketKind::Audio) packet = next();
    if (packet.kind != PacketKind::Video) {
      fraction -= 0.05;
      continue;
    }
    reached = packet.timeMs;
    const double error = static_cast<double>(reached) - milliseconds;
    if (std::fabs(error) < 1500 || attempt == 2) {
      // Leave the picture to be delivered again.
      given = 0;
      searchedTo = 0;
      hasGroupTime = true;
      soundFromMs = reached;
      return reached;
    }
    fraction -= error / details.durationMs;
  }
  restart(0);
  return 0;
}

}  // namespace cyborg
