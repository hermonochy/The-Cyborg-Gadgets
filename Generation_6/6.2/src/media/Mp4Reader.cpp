#include "Mp4Reader.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "ByteOrder.h"
#include "CodecSetup.h"

namespace cyborg {

namespace {

constexpr uint32_t windowBytes = 2048;
constexpr uint32_t loosestInterleavingMs = 1500;

uint16_t readBig16(const uint8_t* data) { return static_cast<uint16_t>(data[0] << 8 | data[1]); }
uint64_t readBig64(const uint8_t* data) { return static_cast<uint64_t>(readBig32(data)) << 32 | readBig32(data + 4); }

}  // namespace

bool Mp4Reader::nextBox(uint32_t position, uint32_t limit, Box& box) {
  uint8_t header[16];
  if (position + 8 > limit || !file.seek(position) || file.read(header, 8) != 8) return false;
  uint64_t length = readBig32(header);
  uint32_t headerBytes = 8;
  std::memcpy(box.type, header + 4, 4);
  if (length == 1) {
    if (file.read(header + 8, 8) != 8) return false;
    length = readBig64(header + 8);
    headerBytes = 16;
  } else if (length == 0) {
    length = limit - position;
  }
  if (length < headerBytes) return false;
  box.start = position + headerBytes;
  box.end = static_cast<uint32_t>(std::min<uint64_t>(limit, position + length));
  return true;
}

#define FOR_EACH_BOX(child, parent, offset) \
  for (Box child; nextBox(child.end ? child.end : (parent).start + (offset), (parent).end, child);)

MovieError Mp4Reader::open(OpenFile source) {
  file = std::move(source);
  const Box whole{"", 0, file.size()};
  FOR_EACH_BOX(box, whole, 0) {
    if (std::strcmp(box.type, "moov") == 0) readMovie(box);
    if (std::strcmp(box.type, "moof") == 0) isFragmented = true;
    if (video.isPresent || sound.isPresent) break;
  }
  const bool hasSound = sound.isPresent && sound.samples > 0;
  if (hasSound && sound.problem.empty()) details.audio = sound.audio;
  details.container = "MP4";
  if (purpose == Purpose::SoundOnly) {
    if (!hasSound) return isFragmented ? MovieError::Fragmented : MovieError::NotMovie;
    details.durationMs = static_cast<uint32_t>(sound.duration * 1000 / sound.timescale);
    video.samples = 0;
    startAt(sound, 0);
    return details.hasAudio() ? MovieError::None : MovieError::UnsupportedVideo;
  }
  if (isFragmented && video.samples == 0) return MovieError::Fragmented;
  if (!video.isPresent) return sound.isPresent ? MovieError::NoVideo : MovieError::NotMovie;
  if (video.isHighProfile) return MovieError::UnsupportedProfile;
  if (video.video == VideoCoding::None || video.samples == 0 || video.width <= 0 || video.height <= 0) return MovieError::UnsupportedVideo;
  details.video = video.video;
  details.width = video.width;
  details.height = video.height;
  details.pixelAspect = video.pixelAspect;
  details.clockwiseDegrees = video.degrees;
  details.durationMs = static_cast<uint32_t>(video.duration * 1000 / video.timescale);
  if (details.durationMs > 0) details.framesPerSecond = video.samples * 1000.0 / details.durationMs;
  if (hasSound) details.soundProblem = sound.problem;
  setup = video.setup;
  if (!details.hasAudio()) sound.samples = 0;
  startAt(video, 0);
  startAt(sound, 0);
  return MovieError::None;
}

void Mp4Reader::readMovie(const Box& movie) {
  FOR_EACH_BOX(box, movie, 0) {
    if (std::strcmp(box.type, "trak") == 0) readTrack(box);
    if (std::strcmp(box.type, "mvex") == 0) isFragmented = true;
    if (std::strcmp(box.type, "udta") == 0) {
      FOR_EACH_BOX(meta, box, 0) {
        if (std::strcmp(meta.type, "meta") != 0) continue;
        FOR_EACH_BOX(list, meta, 4) {
          if (std::strcmp(list.type, "ilst") == 0) readTags(list);
        }
      }
    }
  }
}

void Mp4Reader::readTags(const Box& list) {
  FOR_EACH_BOX(tag, list, 0) {
    std::string* target = std::memcmp(tag.type, "\xA9nam", 4) == 0 ? &details.title : std::memcmp(tag.type, "\xA9" "ART", 4) == 0 ? &details.artist : nullptr;
    if (!target) continue;
    FOR_EACH_BOX(data, tag, 0) {
      if (std::strcmp(data.type, "data") != 0 || data.end < data.start + 8) continue;
      target->resize(std::min<uint32_t>(200, data.end - data.start - 8));
      file.seek(data.start + 8);
      target->resize(file.read(target->data(), target->size()));
    }
  }
}

void Mp4Reader::readTrack(const Box& trackBox) {
  Track track;
  std::string handler;
  FOR_EACH_BOX(box, trackBox, 0) {
    if (std::strcmp(box.type, "tkhd") == 0) {
      uint8_t data[96] = {};
      file.seek(box.start);
      file.read(data, std::min<size_t>(sizeof(data), box.end - box.start));
      const uint8_t* matrix = data + (data[0] == 1 ? 52 : 40);
      const auto across = static_cast<int32_t>(readBig32(matrix)), down = static_cast<int32_t>(readBig32(matrix + 4));
      if (across < 0) {
        track.degrees = 180;
      } else if (across == 0 && down != 0) {
        track.degrees = down > 0 ? 90 : 270;
      }
    }
    if (std::strcmp(box.type, "mdia") == 0) readMedia(box, track, handler);
  }
  if (track.timescale == 0 || track.samples == 0) return;
  Track& target = handler == "vide" ? video : sound;
  if ((handler != "vide" && handler != "soun") || target.isPresent) return;
  target = std::move(track);
  target.isPresent = true;
}

void Mp4Reader::readMedia(const Box& media, Track& track, std::string& handler) {
  uint8_t data[32] = {};
  FOR_EACH_BOX(box, media, 0) {
    if (std::strcmp(box.type, "mdhd") == 0) {
      file.seek(box.start);
      file.read(data, sizeof(data));
      const bool isLong = data[0] == 1;
      track.timescale = readBig32(data + (isLong ? 20 : 12));
      track.duration = isLong ? readBig64(data + 24) : readBig32(data + 16);
    } else if (std::strcmp(box.type, "hdlr") == 0) {
      file.seek(box.start);
      file.read(data, 12);
      handler.assign(reinterpret_cast<const char*>(data) + 8, 4);
    } else if (std::strcmp(box.type, "minf") == 0) {
      FOR_EACH_BOX(inner, box, 0) {
        if (std::strcmp(inner.type, "stbl") == 0) readSampleTable(inner, track, handler);
      }
    }
  }
}

Mp4Reader::Table Mp4Reader::readTable(const Box& box, uint32_t headerBytes, uint32_t entryBytes, uint32_t count) {
  Table table;
  table.start = box.start + headerBytes;
  table.count = table.start < box.end ? std::min(count, (box.end - table.start) / entryBytes) : 0;
  return table;
}

void Mp4Reader::readSampleTable(const Box& tables, Track& track, const std::string& handler) {
  FOR_EACH_BOX(box, tables, 0) {
    uint8_t data[12] = {};
    file.seek(box.start);
    file.read(data, sizeof(data));
    const uint32_t count = readBig32(data + 4);
    if (std::strcmp(box.type, "stsd") == 0) {
      readDescription(box, track, handler);
    } else if (std::strcmp(box.type, "stsz") == 0) {
      track.fixedSize = count;
      track.samples = readBig32(data + 8);
      if (track.fixedSize == 0) {
        track.sizes = readTable(box, 12, 4, track.samples);
        track.samples = track.sizes.count;
      }
    } else if (std::strcmp(box.type, "stts") == 0) {
      track.times = readTable(box, 8, 8, count);
    } else if (std::strcmp(box.type, "stss") == 0) {
      track.keys = readTable(box, 8, 4, count);
    } else if (std::strcmp(box.type, "stsc") == 0) {
      track.chunkRuns = readTable(box, 8, 12, count);
    } else if (std::strcmp(box.type, "stco") == 0 || std::strcmp(box.type, "co64") == 0) {
      track.entryBytes = box.type[0] == 'c' ? 8 : 4;
      track.chunks = readTable(box, 8, static_cast<uint32_t>(track.entryBytes), count);
    }
  }
  if (track.times.count == 0 || track.chunkRuns.count == 0 || track.chunks.count == 0) track.samples = 0;
}

void Mp4Reader::readDescription(const Box& box, Track& track, const std::string& handler) {
  Box entry;
  if (!nextBox(box.start + 8, box.end, entry)) return;
  if (handler == "vide") readVideoDescription(entry, track);
  if (handler == "soun") readSoundDescription(entry, track);
}

void Mp4Reader::readVideoDescription(const Box& description, Track& track) {
  uint8_t data[78];
  file.seek(description.start);
  if (file.read(data, sizeof(data)) != sizeof(data)) return;
  track.width = readBig16(data + 24);
  track.height = readBig16(data + 26);
  const std::string type = description.type;
  if (type == "jpeg" || type == "mjpa" || type == "MJPG") track.video = VideoCoding::Jpeg;
  FOR_EACH_BOX(box, description, sizeof(data)) {
    if (std::strcmp(box.type, "pasp") == 0) {
      uint8_t aspect[8];
      file.seek(box.start);
      if (file.read(aspect, sizeof(aspect)) != sizeof(aspect)) continue;
      const uint32_t across = readBig32(aspect), down = readBig32(aspect + 4);
      if (across > 0 && down > 0) track.pixelAspect = std::clamp(static_cast<double>(across) / down, 0.2, 5.0);
    } else if (std::strcmp(box.type, "esds") == 0) {
      uint8_t descriptor[32] = {};
      file.seek(box.start);
      const size_t received = file.read(descriptor, sizeof(descriptor));
      for (size_t at = 4; at + 6 < received; ++at) {
        // An MPEG-4 wrapper around Motion JPEG.
        if (descriptor[at] == 0x04 && descriptor[at + 1] < 0x80 && descriptor[at + 2] == 0x6C) track.video = VideoCoding::Jpeg;
        if (descriptor[at] == 0x04 && descriptor[at + 1] == 0x80 && at + 5 < received && descriptor[at + 5] == 0x6C) track.video = VideoCoding::Jpeg;
      }
    } else if (std::strcmp(box.type, "avcC") == 0) {
      std::vector<uint8_t> config(std::min<uint32_t>(1024, box.end - box.start));
      file.seek(box.start);
      config.resize(file.read(config.data(), config.size()));
      const H264Setup h264 = parseH264Setup(config.data(), config.size());
      if (!h264.isValid) continue;
      track.video = VideoCoding::H264;
      track.isHighProfile = !h264.isPlayable;
      track.setup = h264.parameters;
    }
  }
}

void Mp4Reader::readSoundDescription(const Box& description, Track& track) {
  uint8_t data[64] = {};
  file.seek(description.start);
  file.read(data, sizeof(data));
  WaveFormat& wave = track.audio.wave;
  const int version = readBig16(data + 8);
  wave.channels = readBig16(data + 16);
  wave.bitsPerSample = readBig16(data + 18);
  wave.sampleRate = readBig32(data + 24) >> 16;
  uint32_t bodyStart = 28;
  if (version == 1) bodyStart += 16;
  if (version == 2) bodyStart += 36;
  const std::string type = description.type;
  const auto usePcm = [&](uint16_t encoding, int bits, bool isBigEndian) {
    wave.encoding = encoding;
    wave.bitsPerSample = static_cast<uint16_t>(bits);
    wave.blockAlign = static_cast<uint16_t>(wave.channels * bits / 8);
    track.audio.isBigEndian = isBigEndian;
    if (isPlayablePcm(wave)) track.audio.coding = AudioCoding::Pcm;
    // Tables of plain samples often give one byte as the size of each.
    if (track.fixedSize != 0 || track.audio.coding == AudioCoding::Pcm) track.fixedSize = wave.blockAlign;
  };
  if (type == "sowt") usePcm(waveEncodingPcm, 16, false);
  if (type == "twos") usePcm(waveEncodingPcm, wave.bitsPerSample == 8 ? 8 : 16, true);
  if (type == "in24") usePcm(waveEncodingPcm, 24, true);
  if (type == "in32") usePcm(waveEncodingPcm, 32, true);
  if (type == "fl32") usePcm(waveEncodingFloat, 32, true);
  if (type == "ulaw") usePcm(waveEncodingMulaw, 8, false);
  if (type == "alaw") usePcm(waveEncodingAlaw, 8, false);
  if (type == ".mp3") track.audio.coding = AudioCoding::Mp3;
  const uint32_t kept = track.fixedSize;
  FOR_EACH_BOX(box, description, bodyStart) {
    if (std::strcmp(box.type, "esds") == 0) readDecoderConfig(box, track);
    if (std::strcmp(box.type, "wave") == 0) {
      FOR_EACH_BOX(inner, box, 0) {
        if (std::strcmp(inner.type, "esds") == 0) readDecoderConfig(inner, track);
      }
    }
    if (std::strcmp(box.type, "dOps") == 0) {
      uint8_t head[11];
      file.seek(box.start);
      if (file.read(head, sizeof(head)) != sizeof(head) || head[10] != 0) continue;
      track.audio.coding = AudioCoding::Opus;
      wave.channels = head[1];
      wave.sampleRate = 48000;
      track.audio.setup = {'O', 'p', 'u', 's', 'H', 'e', 'a', 'd', 1, head[1], head[3], head[2], head[7], head[6], head[5], head[4], head[9], head[8], 0};
    }
  }
  track.fixedSize = kept;
  if (track.audio.coding == AudioCoding::None) track.problem = "Its sound (" + type + ") is not supported.";
}

void Mp4Reader::readDecoderConfig(const Box& box, Track& track) {
  uint8_t data[128] = {};
  file.seek(box.start);
  const size_t received = file.read(data, std::min<size_t>(sizeof(data), box.end - box.start));
  size_t at = 4;
  const auto descriptor = [&](uint8_t wanted) -> size_t {
    if (at >= received || data[at++] != wanted) return 0;
    size_t length = 0;
    for (int part = 0; part < 4 && at < received; ++part) {
      const uint8_t value = data[at++];
      length = length << 7 | (value & 0x7F);
      if (!(value & 0x80)) break;
    }
    return length;
  };
  if (!descriptor(3) || at + 3 > received) return;
  const uint8_t flags = data[at + 2];
  at += 3u + (flags & 0x80 ? 2 : 0) + (flags & 0x20 ? 2 : 0);
  if (flags & 0x40 && at < received) at += 1u + data[at];
  if (!descriptor(4) || at + 13 > received) return;
  const uint8_t kind = data[at];
  at += 13;
  if (kind == 0x69 || kind == 0x6B) track.audio.coding = AudioCoding::Mp3;
  if (kind != 0x40 && kind != 0x67) return;
  const size_t length = descriptor(5);
  if (length < 2 || at + length > received) return;
  parseAacSetup(data + at, length, track.audio, track.problem);
}

// ---- Samples ----

uint32_t Mp4Reader::entry(Table& table, uint32_t index, uint32_t bytes, uint32_t field) {
  if (index >= table.count) return 0;
  const uint32_t position = index * bytes, wanted = position / windowBytes * windowBytes;
  // Windows overlap by one entry, so that none is split.
  if (table.windowStart != wanted) {
    table.window.resize(windowBytes + 16);
    std::fill(table.window.begin(), table.window.end(), 0);
    file.seek(table.start + wanted);
    file.read(table.window.data(), table.window.size());
    table.windowStart = wanted;
  }
  return readBig32(table.window.data() + (position - wanted) + field * 4);
}

uint32_t Mp4Reader::sizeOf(Track& track, uint32_t sample) { return track.fixedSize ? track.fixedSize : entry(track.sizes, sample, 4); }

bool Mp4Reader::isKey(Track& track, uint32_t sample) { return track.keys.count == 0 || keyAtOrBefore(track, sample) == sample; }

uint32_t Mp4Reader::keyAtOrBefore(Track& track, uint32_t sample) {
  if (track.keys.count == 0) return sample;
  uint32_t low = 0, high = track.keys.count;
  while (high - low > 1) {
    const uint32_t middle = (low + high) / 2;
    (entry(track.keys, middle, 4) <= sample + 1 ? low : high) = middle;
  }
  return std::max<uint32_t>(1, entry(track.keys, low, 4)) - 1;
}

uint32_t Mp4Reader::sampleAt(Track& track, uint32_t milliseconds) {
  uint64_t left = static_cast<uint64_t>(milliseconds) * track.timescale / 1000;
  uint32_t sample = 0;
  for (uint32_t run = 0; run < track.times.count; ++run) {
    const uint32_t count = entry(track.times, run, 8, 0), step = std::max<uint32_t>(1, entry(track.times, run, 8, 1));
    if (left < static_cast<uint64_t>(count) * step) return std::min(track.samples ? track.samples - 1 : 0, sample + static_cast<uint32_t>(left / step));
    left -= static_cast<uint64_t>(count) * step;
    sample += count;
  }
  return track.samples ? track.samples - 1 : 0;
}

void Mp4Reader::startAt(Track& track, uint32_t sample) {
  track.sample = sample;
  if (track.isAtEnd()) return;
  track.time = 0;
  uint32_t left = sample;
  for (track.timeRun = 0; track.timeRun < track.times.count; ++track.timeRun) {
    const uint32_t count = entry(track.times, track.timeRun, 8, 0);
    track.timeStep = entry(track.times, track.timeRun, 8, 1);
    if (left < count) {
      track.leftInTimeRun = count - left;
      track.time += static_cast<uint64_t>(left) * track.timeStep;
      break;
    }
    track.time += static_cast<uint64_t>(count) * track.timeStep;
    left -= count;
  }

  uint32_t firstOfRun = 0;
  for (track.chunkRun = 0; track.chunkRun < track.chunkRuns.count; ++track.chunkRun) {
    const uint32_t from = entry(track.chunkRuns, track.chunkRun, 12, 0);
    const bool isLast = track.chunkRun + 1 >= track.chunkRuns.count;
    const uint32_t until = isLast ? track.chunks.count + 1 : entry(track.chunkRuns, track.chunkRun + 1, 12, 0);
    track.samplesPerChunk = std::max<uint32_t>(1, entry(track.chunkRuns, track.chunkRun, 12, 1));
    const uint64_t held = until > from ? static_cast<uint64_t>(until - from) * track.samplesPerChunk : 0;
    if (sample - firstOfRun < held || isLast) {
      track.chunk = from - 1 + (sample - firstOfRun) / track.samplesPerChunk;
      track.sampleInChunk = (sample - firstOfRun) % track.samplesPerChunk;
      break;
    }
    firstOfRun += static_cast<uint32_t>(held);
  }
  if (track.chunk >= track.chunks.count) {
    track.sample = track.samples;
    return;
  }
  const auto bytes = static_cast<uint32_t>(track.entryBytes);
  track.offset = bytes == 8 ? static_cast<uint64_t>(entry(track.chunks, track.chunk, 8, 0)) << 32 | entry(track.chunks, track.chunk, 8, 1) : entry(track.chunks, track.chunk, 4);
  if (track.fixedSize) {
    track.offset += static_cast<uint64_t>(track.sampleInChunk) * track.fixedSize;
  } else {
    for (uint32_t before = sample - track.sampleInChunk; before < sample; ++before) track.offset += sizeOf(track, before);
  }
}

void Mp4Reader::advance(Track& track) {
  track.offset += sizeOf(track, track.sample);
  track.time += track.timeStep;
  if (--track.leftInTimeRun == 0 && ++track.timeRun < track.times.count) {
    track.leftInTimeRun = std::max<uint32_t>(1, entry(track.times, track.timeRun, 8, 0));
    track.timeStep = entry(track.times, track.timeRun, 8, 1);
  } else if (track.leftInTimeRun == 0) {
    track.leftInTimeRun = UINT32_MAX;
  }
  if (++track.sample >= track.samples || ++track.sampleInChunk < track.samplesPerChunk) return;
  track.sampleInChunk = 0;
  if (++track.chunk >= track.chunks.count) {
    track.sample = track.samples;
    return;
  }
  if (track.chunkRun + 1 < track.chunkRuns.count && track.chunk + 1 >= entry(track.chunkRuns, track.chunkRun + 1, 12, 0)) {
    ++track.chunkRun;
    track.samplesPerChunk = std::max<uint32_t>(1, entry(track.chunkRuns, track.chunkRun, 12, 1));
  }
  track.offset = track.entryBytes == 8 ? static_cast<uint64_t>(entry(track.chunks, track.chunk, 8, 0)) << 32 | entry(track.chunks, track.chunk, 8, 1)
                                       : entry(track.chunks, track.chunk, 4);
}

MoviePacket Mp4Reader::next() {
  MoviePacket packet;
  if (video.isAtEnd() && sound.isAtEnd()) return packet;
  bool takeVideo = sound.isAtEnd();
  if (!video.isAtEnd() && !sound.isAtEnd()) {
    // The order in the file saves the card work, unless one track runs far ahead.
    const auto difference = static_cast<int64_t>(video.milliseconds()) - static_cast<int64_t>(sound.milliseconds());
    takeVideo = std::llabs(difference) > loosestInterleavingMs ? difference < 0 : video.offset < sound.offset;
  }
  Track& track = takeVideo ? video : sound;
  currentIsVideo = takeVideo;
  packet.kind = takeVideo ? PacketKind::Video : PacketKind::Audio;
  packet.timeMs = track.milliseconds();
  packet.isKey = !takeVideo || isKey(track, track.sample);
  packet.length = sizeOf(track, track.sample);
  readPosition = static_cast<uint32_t>(std::min<uint64_t>(track.offset, UINT32_MAX));
  if (track.audio.coding == AudioCoding::Pcm && !takeVideo) {
    // Plain samples are tiny, so all that is left of their chunk is taken at once.
    const uint32_t count = std::min({track.samplesPerChunk - track.sampleInChunk, track.samples - track.sample, uint32_t{1024}});
    packet.length = count * track.fixedSize;
    for (uint32_t index = 0; index < count; ++index) advance(track);
  } else {
    advance(track);
  }
  if (readPosition > file.size() || packet.length > file.size() - readPosition) {  // The file is cut off.
    track.sample = track.samples;
    return next();
  }
  remaining = packet.length;
  return packet;
}

size_t Mp4Reader::read(uint8_t* buffer, size_t capacity) {
  if (remaining == 0 || !file.seek(readPosition)) return 0;
  const size_t received = file.read(buffer, std::min<size_t>(capacity, remaining));
  readPosition += static_cast<uint32_t>(received);
  remaining -= static_cast<uint32_t>(received);
  if (currentIsVideo && video.video == VideoCoding::H264) lengthsToStartCodes(buffer, received);
  return received;
}

uint32_t Mp4Reader::seek(uint32_t milliseconds, uint32_t laterThanMs) {
  uint32_t reached = milliseconds;
  if (video.samples > 0) {
    startAt(video, keyAtOrBefore(video, sampleAt(video, milliseconds)));
    if (laterThanMs > 0 && video.milliseconds() <= laterThanMs) goToKeyAfter(laterThanMs);
    reached = video.milliseconds();
  }
  if (sound.samples > 0) {
    startAt(sound, sampleAt(sound, reached));
    if (video.samples == 0) reached = sound.milliseconds();
  }
  return reached;
}

bool Mp4Reader::goToKeyAfter(uint32_t milliseconds) {
  const uint32_t wanted = sampleAt(video, milliseconds);
  for (uint32_t index = 0; index < video.keys.count; ++index) {
    const uint32_t number = entry(video.keys, index, 4);  // Counts from one.
    if (number <= wanted + 1) continue;
    startAt(video, number - 1);
    return true;
  }
  return false;
}

bool Mp4Reader::skipToKey(uint32_t afterMs) { return !video.isAtEnd() && goToKeyAfter(std::max(afterMs, video.milliseconds())); }

#undef FOR_EACH_BOX

}  // namespace cyborg
