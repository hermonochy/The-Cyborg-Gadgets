#include "MatroskaReader.h"

#include <algorithm>
#include <cstring>

#include "CodecSetup.h"

namespace cyborg {

namespace {

enum : uint32_t {
  segmentId = 0x18538067, infoId = 0x1549A966, timescaleId = 0x2AD7B1, durationId = 0x4489, titleId = 0x7BA9, tracksId = 0x1654AE6B, trackId = 0xAE,
  trackNumberId = 0xD7, trackTypeId = 0x83, codecId = 0x86, codecSetupId = 0x63A2, videoId = 0xE0, widthId = 0xB0, heightId = 0xBA, displayWidthId = 0x54B0,
  displayHeightId = 0x54BA, frameLengthId = 0x23E383, soundId = 0xE1, rateId = 0xB5, channelsId = 0x9F, bitsId = 0x6264, cuesId = 0x1C53BB6B, cueId = 0xBB,
  cueTimeId = 0xB3, cuePlacesId = 0xB7, cueTrackId = 0xF7, cueClusterId = 0xF1, seekHeadId = 0x114D9B74, seekId = 0x4DBB, seekTargetId = 0x53AB,
  seekPlaceId = 0x53AC, clusterId = 0x1F43B675, clusterTimeId = 0xE7, simpleBlockId = 0xA3, blockGroupId = 0xA0, blockId = 0xA1, referenceId = 0xFB,
};

constexpr uint64_t unknownSize = UINT64_MAX;
constexpr uint32_t cueSpacingMs = 1000;

}  // namespace

bool MatroskaReader::readSize(uint64_t& value, int& bytes) {
  uint8_t first;
  if (input->read(&first, 1) != 1 || first == 0) return false;
  bytes = 1;
  while (!(first & 0x80 >> (bytes - 1))) ++bytes;
  value = first & (0xFF >> bytes);
  bool isUnknown = value == static_cast<uint64_t>(0xFF >> bytes);
  for (int index = 1; index < bytes; ++index) {
    uint8_t next;
    if (input->read(&next, 1) != 1) return false;
    value = value << 8 | next;
    isUnknown = isUnknown && next == 0xFF;
  }
  if (isUnknown) value = unknownSize;
  return true;
}

bool MatroskaReader::nextElement(uint32_t from, uint32_t limit, Element& element) {
  if (from + 2 > limit || !input->seek(from)) return false;
  uint8_t first;
  if (input->read(&first, 1) != 1 || first < 0x10) return false;
  element.id = first;
  for (int mask = 0x80; !(first & mask); mask >>= 1) {
    uint8_t next;
    if (input->read(&next, 1) != 1) return false;
    element.id = element.id << 8 | next;
  }
  uint64_t size;
  int bytes;
  if (!readSize(size, bytes)) return false;
  element.start = input->position();
  element.end = static_cast<uint32_t>(std::min<uint64_t>(limit, size == unknownSize ? limit : element.start + size));
  return element.start <= limit;
}

#define FOR_EACH_ELEMENT(child, parent) \
  for (Element child; nextElement(child.end ? child.end : (parent).start, (parent).end, child);)

uint64_t MatroskaReader::readNumber(const Element& element) {
  uint8_t data[8];
  const size_t length = std::min<size_t>(sizeof(data), element.end - element.start);
  if (!input->seek(element.start) || !input->readExactly(data, length)) return 0;
  uint64_t value = 0;
  for (size_t index = 0; index < length; ++index) value = value << 8 | data[index];
  return value;
}

double MatroskaReader::readFloat(const Element& element) {
  const uint64_t bits = readNumber(element);
  if (element.end - element.start == 4) {
    float value;
    const auto half = static_cast<uint32_t>(bits);
    std::memcpy(&value, &half, sizeof(value));
    return value;
  }
  double value;
  std::memcpy(&value, &bits, sizeof(value));
  return element.end - element.start == 8 ? value : 0;
}

MovieError MatroskaReader::open(OpenFile source) {
  file = std::make_unique<FileSource>(std::move(source));
  input = std::make_unique<BufferedSource>(*file);
  const Element whole{0, 0, file->size()};
  FOR_EACH_ELEMENT(element, whole) {
    if (element.id != segmentId) continue;
    readSegment(element);
    break;
  }
  details.container = "Matroska";
  if (firstCluster == 0) return MovieError::NotMovie;
  if (videoTrack == 0) return MovieError::NoVideo;
  if (details.video == VideoCoding::H264 && !isPlayableH264) return MovieError::UnsupportedProfile;
  if (details.video == VideoCoding::None || details.width <= 0 || details.height <= 0) return MovieError::UnsupportedVideo;
  position = firstCluster;
  return MovieError::None;
}

void MatroskaReader::readSegment(const Element& segment) {
  segmentStart = segment.start;
  segmentEnd = segment.end;
  uint32_t cueList = 0;
  double duration = 0;
  FOR_EACH_ELEMENT(element, segment) {
    if (element.id == infoId) {
      FOR_EACH_ELEMENT(item, element) {
        if (item.id == timescaleId) timescaleMs = static_cast<double>(readNumber(item)) / 1e6;
        if (item.id == durationId) duration = readFloat(item);
        if (item.id == titleId) {
          details.title.resize(std::min<uint32_t>(200, item.end - item.start));
          details.title.resize(input->read(details.title.data(), details.title.size()));
        }
      }
    } else if (element.id == tracksId) {
      readTracks(element);
    } else if (element.id == seekHeadId) {
      FOR_EACH_ELEMENT(item, element) {
        uint64_t target = 0, place = 0;
        FOR_EACH_ELEMENT(part, item) {
          if (part.id == seekTargetId) target = readNumber(part);
          if (part.id == seekPlaceId) place = readNumber(part);
        }
        if (target == cuesId && place < segmentEnd - segmentStart) cueList = segmentStart + static_cast<uint32_t>(place);
      }
    } else if (element.id == cuesId) {
      cueList = 0;
      readCues(element);
    } else if (element.id == clusterId) {
      firstCluster = 0;
      // The element starts before its contents; clusters are found again by walking, so any earlier position will do.
      break;
    }
    position = element.end;
  }
  Element element;
  uint32_t cursor = segmentStart;
  while (nextElement(cursor, segmentEnd, element) && element.id != clusterId) cursor = element.end;
  if (element.id == clusterId) firstCluster = cursor;
  if (cueList > 0 && nextElement(cueList, segmentEnd, element) && element.id == cuesId) readCues(element);
  details.durationMs = static_cast<uint32_t>(std::max(0.0, duration * timescaleMs));
}

void MatroskaReader::readTracks(const Element& tracks) {
  FOR_EACH_ELEMENT(entry, tracks) {
    if (entry.id != trackId) continue;
    uint64_t number = 0, type = 0;
    std::string codec;
    std::vector<uint8_t> codecSetup;
    int width = 0, height = 0, shownWidth = 0, shownHeight = 0;
    double frameMs = 0, rate = 8000;
    int channels = 1, bits = 16;
    FOR_EACH_ELEMENT(item, entry) {
      if (item.id == trackNumberId) number = readNumber(item);
      if (item.id == trackTypeId) type = readNumber(item);
      if (item.id == frameLengthId) frameMs = static_cast<double>(readNumber(item)) / 1e6;
      if (item.id == codecId) {
        codec.resize(std::min<uint32_t>(40, item.end - item.start));
        codec.resize(input->read(codec.data(), codec.size()));
        codec.resize(std::strlen(codec.c_str()));
      }
      if (item.id == codecSetupId) {
        codecSetup.resize(std::min<uint32_t>(1024, item.end - item.start));
        codecSetup.resize(input->read(codecSetup.data(), codecSetup.size()));
      }
      if (item.id == videoId || item.id == soundId) {
        FOR_EACH_ELEMENT(part, item) {
          if (part.id == widthId) width = static_cast<int>(readNumber(part));
          if (part.id == heightId) height = static_cast<int>(readNumber(part));
          if (part.id == displayWidthId) shownWidth = static_cast<int>(readNumber(part));
          if (part.id == displayHeightId) shownHeight = static_cast<int>(readNumber(part));
          if (part.id == rateId) rate = readFloat(part);
          if (part.id == channelsId) channels = static_cast<int>(readNumber(part));
          if (part.id == bitsId) bits = static_cast<int>(readNumber(part));
        }
      }
    }
    if (type == 1 && videoTrack == 0) {
      videoTrack = number;
      details.width = width;
      details.height = height;
      if (shownWidth > 0 && shownHeight > 0 && width > 0 && height > 0) {
        details.pixelAspect = std::clamp(static_cast<double>(shownWidth) * height / (static_cast<double>(shownHeight) * width), 0.2, 5.0);
      }
      if (frameMs > 0) details.framesPerSecond = 1000 / frameMs;
      if (codec == "V_MJPEG") details.video = VideoCoding::Jpeg;
      if (codec == "V_MPEG1") details.video = VideoCoding::Mpeg1;
      if (codec == "V_MPEG4/ISO/AVC") {
        const H264Setup h264 = parseH264Setup(codecSetup.data(), codecSetup.size());
        details.video = VideoCoding::H264;
        isPlayableH264 = h264.isPlayable;
        setup = h264.parameters;
      }
    } else if (type == 2 && soundTrack == 0) {
      soundTrack = number;
      AudioFormat& audio = details.audio;
      audio.wave.sampleRate = static_cast<uint32_t>(std::clamp(rate, 0.0, 200000.0));
      audio.wave.channels = static_cast<uint16_t>(channels);
      if (codec == "A_MPEG/L3") audio.coding = AudioCoding::Mp3;
      if (codec == "A_MPEG/L2") audio.coding = AudioCoding::Mp2;
      if (codec.rfind("A_AAC", 0) == 0) parseAacSetup(codecSetup.data(), codecSetup.size(), audio, details.soundProblem);
      if (codec == "A_OPUS" && channels <= 2) {
        audio.coding = AudioCoding::Opus;
        audio.setup = codecSetup;
      }
      if (codec == "A_PCM/INT/LIT" || codec == "A_PCM/FLOAT/IEEE") {
        audio.wave.encoding = codec == "A_PCM/INT/LIT" ? waveEncodingPcm : waveEncodingFloat;
        audio.wave.bitsPerSample = static_cast<uint16_t>(bits);
        audio.wave.blockAlign = static_cast<uint16_t>(channels * bits / 8);
        if (isPlayablePcm(audio.wave)) audio.coding = AudioCoding::Pcm;
      }
      if (audio.coding == AudioCoding::None) {
        soundTrack = UINT64_MAX;
        if (details.soundProblem.empty()) details.soundProblem = "Its sound (" + codec + ") is not supported.";
      }
    }
  }
}

void MatroskaReader::readCues(const Element& list) {
  if (!cues.empty()) return;
  FOR_EACH_ELEMENT(cue, list) {
    if (cue.id != cueId) continue;
    uint64_t time = 0, place = 0;
    bool isVideo = false;
    FOR_EACH_ELEMENT(item, cue) {
      if (item.id == cueTimeId) time = readNumber(item);
      if (item.id != cuePlacesId || isVideo) continue;
      FOR_EACH_ELEMENT(part, item) {
        if (part.id == cueTrackId) isVideo = readNumber(part) == videoTrack || videoTrack == 0;
        if (part.id == cueClusterId) place = readNumber(part);
      }
    }
    const auto timeMs = static_cast<uint32_t>(static_cast<double>(time) * timescaleMs);
    if (!isVideo || place >= segmentEnd - segmentStart || (!cues.empty() && timeMs < cues.back().timeMs + cueSpacingMs)) continue;
    cues.push_back({timeMs, segmentStart + static_cast<uint32_t>(place)});
  }
}

bool MatroskaReader::startBlock(const Element& block, bool isSimple, bool isKey, MoviePacket& packet) {
  uint64_t track;
  int bytes;
  uint8_t header[3];
  if (!input->seek(block.start) || !readSize(track, bytes) || !input->readExactly(header, sizeof(header))) return false;
  if (track != videoTrack && track != soundTrack) return false;
  const auto offset = static_cast<int16_t>(header[0] << 8 | header[1]);
  currentIsVideo = track == videoTrack;
  pieceTimeMs = static_cast<uint32_t>(std::max(0.0, (static_cast<double>(clusterTime) + offset) * timescaleMs));
  packet.isKey = !currentIsVideo || (isSimple ? (header[2] & 0x80) != 0 : isKey);
  pieces.clear();
  const int lacing = header[2] >> 1 & 3;
  if (lacing != 0) {
    uint8_t count;
    if (input->read(&count, 1) != 1) return false;
    uint32_t total = 0;
    int64_t size = 0;
    for (int index = 0; index < count; ++index) {
      if (lacing == 1) {
        size = 0;
        uint8_t part;
        do {
          if (input->read(&part, 1) != 1) return false;
          size += part;
        } while (part == 255);
      } else if (lacing == 3) {
        uint64_t value;
        if (!readSize(value, bytes)) return false;
        size = index == 0 ? static_cast<int64_t>(value) : size + static_cast<int64_t>(value) - ((int64_t{1} << (7 * bytes - 1)) - 1);
      } else {
        size = (block.end - input->position()) / (count + 1u);
      }
      if (size < 0 || size > block.end - block.start) return false;
      pieces.push_back(static_cast<uint32_t>(size));
      total += static_cast<uint32_t>(size);
    }
    pieceStart = input->position();
    if (total > block.end - pieceStart) return false;
    pieces.push_back(block.end - pieceStart - total);
    std::reverse(pieces.begin(), pieces.end());
  } else {
    pieceStart = input->position();
    if (pieceStart > block.end) return false;
    pieces.push_back(block.end - pieceStart);
  }
  return true;
}

MoviePacket MatroskaReader::next() {
  MoviePacket packet;
  while (pieces.empty()) {
    Element element;
    if (!nextElement(position, segmentEnd, element)) return packet;
    position = element.end;
    if (element.id == clusterId) {
      position = element.start;  // Its contents come next; there is no need to notice where it ends.
    } else if (element.id == clusterTimeId) {
      clusterTime = readNumber(element);
    } else if (element.id == simpleBlockId) {
      startBlock(element, true, true, packet);
    } else if (element.id == blockGroupId) {
      Element block;
      bool isKey = true;
      FOR_EACH_ELEMENT(item, element) {
        if (item.id == blockId) block = item;
        if (item.id == referenceId) isKey = false;
      }
      if (block.end > 0) startBlock(block, false, isKey, packet);
    }
  }
  packet.kind = currentIsVideo ? PacketKind::Video : PacketKind::Audio;
  packet.timeMs = pieceTimeMs;
  packet.length = remaining = pieces.back();
  readPosition = pieceStart;
  pieceStart += remaining;
  pieces.pop_back();
  if (packet.length > file->size() - std::min(readPosition, file->size())) packet.length = remaining = 0;
  return packet;
}

size_t MatroskaReader::read(uint8_t* buffer, size_t capacity) {
  if (!input->seek(readPosition)) return 0;
  const size_t received = input->read(buffer, std::min<size_t>(capacity, remaining));
  remaining -= static_cast<uint32_t>(received);
  readPosition += static_cast<uint32_t>(received);
  if (currentIsVideo && details.video == VideoCoding::H264) lengthsToStartCodes(buffer, received);
  return received;
}

uint32_t MatroskaReader::seek(uint32_t milliseconds, uint32_t laterThanMs) {
  pieces.clear();
  auto cue = std::upper_bound(cues.begin(), cues.end(), milliseconds, [](uint32_t value, const Cue& item) { return value < item.timeMs; });
  if (cue == cues.begin()) {
    position = firstCluster;
    return 0;
  }
  --cue;
  if (laterThanMs > 0 && cue->timeMs <= laterThanMs && cue + 1 != cues.end()) ++cue;
  position = cue->cluster;
  return cue->timeMs;
}

#undef FOR_EACH_ELEMENT

}  // namespace cyborg
