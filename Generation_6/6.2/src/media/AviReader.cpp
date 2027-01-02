#include "AviReader.h"

#include <strings.h>

#include <algorithm>
#include <cmath>
#include <cstring>

#include "ByteOrder.h"
#include "CodecSetup.h"
#include "JpegHeader.h"

namespace cyborg {

namespace {

constexpr uint32_t chunkHeaderBytes = 8;
constexpr uint32_t listHeaderBytes = 12;
constexpr uint32_t indexEntryBytes = 16;
constexpr uint32_t indexBlockBytes = 4096;
constexpr uint32_t secondUs = 1000000;

bool hasTag(const uint8_t* data, const char* tag) { return std::memcmp(data, tag, 4) == 0; }

VideoCoding codingOf(const uint8_t* data) {
  const char* tag = reinterpret_cast<const char*>(data);
  const auto is = [tag](const char* name) { return strncasecmp(tag, name, 4) == 0; };
  if (is("MJPG") || is("JPEG")) return VideoCoding::Jpeg;
  if (is("H264") || is("X264") || is("AVC1")) return VideoCoding::H264;
  return VideoCoding::None;
}

int streamOf(const uint8_t* tag) { return tag[0] >= '0' && tag[0] <= '9' && tag[1] >= '0' && tag[1] <= '9' ? (tag[0] - '0') * 10 + tag[1] - '0' : -1; }

}  // namespace

MovieError AviReader::open(OpenFile source) {
  file = std::move(source);
  const MovieError error = readHeaders();
  if (error != MovieError::None) return error;
  position = movieStart + 4;
  details.container = "AVI";
  if (details.video == VideoCoding::Jpeg) examineFirstPicture();
  details.framesPerSecond = 1e6 / microsecondsPerFrame;
  details.durationMs = timeOf(frameCount);
  return MovieError::None;
}

// The stream header is often careless about size and says nothing of pixels that are not square; the pictures know.
void AviReader::examineFirstPicture() {
  constexpr size_t headerBytes = 4096;
  constexpr double leastDifference = 0.02;  // The frame aspect is stored too coarsely for anything finer.
  const HeapArray<uint8_t> start = allocateLarge<uint8_t>(headerBytes);
  MoviePacket chunk = next();
  for (int tries = 0; tries < 60 && chunk.kind != PacketKind::End && (chunk.kind != PacketKind::Video || chunk.length < 64); ++tries) chunk = next();
  if (start && chunk.kind == PacketKind::Video) {
    const JpegHeader picture = readJpegHeader(start.get(), read(start.get(), headerBytes));
    if (picture.isValid()) {
      const bool holdsHalfPictures = details.height >= picture.height * 2 - 8 && details.width == picture.width;  // Interlaced.
      details.width = picture.width;
      details.height = picture.height;
      details.pixelAspect = holdsHalfPictures ? picture.pixelAspect / 2 : picture.pixelAspect;
      details.clockwiseDegrees = picture.clockwiseDegrees;
    }
  }
  if (details.pixelAspect == 1 && frameAspect > 0) {
    const double stated = frameAspect * details.height / details.width;
    if (std::fabs(stated - 1) > leastDifference) details.pixelAspect = stated;
  }
  if (details.pixelAspect < 0.2 || details.pixelAspect > 5) details.pixelAspect = 1;
  position = movieStart + 4;
  nextFrame = 0;
}

MovieError AviReader::readHeaders() {
  uint8_t header[listHeaderBytes];
  if (file.read(header, sizeof(header)) != sizeof(header) || !hasTag(header, "RIFF") || !hasTag(header + 8, "AVI ")) return MovieError::NotMovie;
  uint32_t cursor = listHeaderBytes;
  while (cursor + chunkHeaderBytes <= file.size()) {
    if (!file.seek(cursor) || file.read(header, sizeof(header)) < chunkHeaderBytes) break;
    const uint32_t length = readLittle32(header + 4);
    const uint32_t dataStart = cursor + chunkHeaderBytes;
    if (hasTag(header, "LIST") && hasTag(header + 8, "hdrl")) {
      readStreamList(cursor + listHeaderBytes, std::min(dataStart + length, file.size()));
    } else if (hasTag(header, "LIST") && hasTag(header + 8, "movi")) {
      movieStart = dataStart;
    } else if (hasTag(header, "idx1")) {
      readIndex(dataStart, std::min(length, file.size() - dataStart));
      break;
    }
    if (length > file.size() - dataStart) break;
    cursor = dataStart + length + (length & 1);
  }
  if (movieStart == 0) return MovieError::NotMovie;
  if (videoStream < 0) return MovieError::NoVideo;
  if (details.video == VideoCoding::None || details.width <= 0 || details.height <= 0) return MovieError::UnsupportedVideo;
  if (audioStream >= 0 && !details.hasAudio()) details.soundProblem = "Its sound is not supported.";
  if (!details.hasAudio()) audioStream = -1;
  if (microsecondsPerFrame == 0) microsecondsPerFrame = secondUs / 15;
  return MovieError::None;
}

void AviReader::readStreamList(uint32_t cursor, uint32_t end) {
  int streamIndex = 0;
  bool inVideoStream = false, inAudioStream = false;
  uint8_t data[listHeaderBytes];
  while (cursor + chunkHeaderBytes <= end) {
    if (!file.seek(cursor) || file.read(data, listHeaderBytes) != listHeaderBytes) return;
    const uint32_t length = readLittle32(data + 4);
    if (hasTag(data, "LIST")) {  // Descend: the interesting chunks sit inside nested lists.
      cursor += listHeaderBytes;
      continue;
    }
    const uint32_t dataStart = cursor + chunkHeaderBytes;
    file.seek(dataStart);
    uint8_t body[64] = {};
    const size_t received = file.read(body, std::min<size_t>(length, sizeof(body)));
    if (hasTag(data, "avih") && received >= 40) {
      microsecondsPerFrame = readLittle32(body);
      frameCount = readLittle32(body + 16);
    } else if (hasTag(data, "strh") && received >= 36) {
      inVideoStream = videoStream < 0 && hasTag(body, "vids");
      inAudioStream = audioStream < 0 && hasTag(body, "auds");
      if (inVideoStream) {
        videoStream = streamIndex;
        details.video = codingOf(body + 4);
        const uint32_t scale = readLittle32(body + 20), rate = readLittle32(body + 24), frames = readLittle32(body + 32);
        if (scale > 0 && rate > 0) microsecondsPerFrame = static_cast<uint32_t>(static_cast<uint64_t>(scale) * secondUs / rate);
        if (frames > 0) frameCount = frames;
      }
      if (inAudioStream) audioStream = streamIndex;
      ++streamIndex;
    } else if (hasTag(data, "vprp") && inVideoStream && received >= 24) {
      const uint32_t aspect = readLittle32(body + 20);
      if ((aspect >> 16) > 0 && (aspect & 0xFFFF) > 0) frameAspect = static_cast<double>(aspect >> 16) / (aspect & 0xFFFF);
    } else if (hasTag(data, "strf")) {
      if (inVideoStream && received >= 20) {
        details.width = static_cast<int32_t>(readLittle32(body + 4));
        const auto height = static_cast<int32_t>(readLittle32(body + 8));
        details.height = height < 0 ? -height : height;
        if (details.video == VideoCoding::None) details.video = codingOf(body + 16);
      } else if (inAudioStream) {
        AudioFormat& audio = details.audio;
        audio.wave = parseWaveFormat(body, received);
        if (isPlayablePcm(audio.wave)) audio.coding = AudioCoding::Pcm;
        if (isPlayableIma(audio.wave)) audio.coding = AudioCoding::Ima;
        if (audio.wave.encoding == waveEncodingMp3) audio.coding = AudioCoding::Mp3;
        if (audio.wave.encoding == waveEncodingAac && received > 20) parseAacSetup(body + 18, received - 18, audio, details.soundProblem);
      }
    }
    cursor = dataStart + length + (length & 1);
  }
}

void AviReader::readIndex(uint32_t start, uint32_t length) {
  if (videoStream < 0 || movieStart == 0) return;
  HeapArray<uint8_t> block = allocateLarge<uint8_t>(indexBlockBytes);
  if (!block || !file.seek(start)) return;
  // One seek point per second keeps the table small for long videos.
  const uint32_t spacing = std::max<uint32_t>(1, microsecondsPerFrame ? secondUs / microsecondsPerFrame : 15);
  uint32_t frame = 0;
  bool offsetsAreAbsolute = false, isFirst = true;
  for (uint32_t done = 0; done + indexEntryBytes <= length;) {
    const size_t received = file.read(block.get(), std::min<uint32_t>(indexBlockBytes, length - done));
    if (received < indexEntryBytes) break;
    for (size_t entry = 0; entry + indexEntryBytes <= received; entry += indexEntryBytes) {
      const uint8_t* data = block.get() + entry;
      const uint32_t offset = readLittle32(data + 8);
      if (isFirst) {
        // Offsets normally count from the "movi" tag, but some writers count from the start of the file.
        offsetsAreAbsolute = offset > movieStart;
        isFirst = false;
      }
      if (streamOf(data) != videoStream || data[2] != 'd') continue;
      constexpr uint32_t keyFlag = 0x10;
      const bool isKey = details.video == VideoCoding::Jpeg || readLittle32(data + 4) & keyFlag;
      if (isKey && (seekPoints.empty() || frame >= seekPoints.back().frame + spacing)) seekPoints.push_back({frame, offsetsAreAbsolute ? offset : movieStart + offset});
      ++frame;
    }
    done += received;
  }
  if (frame > 0) frameCount = frame;
}

MoviePacket AviReader::next() {
  MoviePacket chunk;
  uint8_t header[listHeaderBytes];
  while (position + chunkHeaderBytes <= file.size()) {
    if (!file.seek(position) || file.read(header, chunkHeaderBytes) != chunkHeaderBytes) return chunk;
    const uint32_t length = readLittle32(header + 4);
    if (hasTag(header, "LIST") || hasTag(header, "RIFF")) {  // "rec " groups, and further segments of files over 1 GB.
      position += listHeaderBytes;
      continue;
    }
    const uint32_t dataStart = position + chunkHeaderBytes;
    if (length > file.size() - dataStart) return chunk;  // Cut off.
    position = dataStart + length + (length & 1);
    const int stream = streamOf(header);
    if (stream == videoStream && header[2] == 'd') {
      chunk = {PacketKind::Video, length, timeOf(nextFrame++), details.video == VideoCoding::Jpeg};
    } else if (stream == audioStream && stream >= 0 && header[2] == 'w') {
      chunk = {PacketKind::Audio, length, 0, true};
    } else {
      continue;
    }
    chunkRemaining = length;
    return chunk;
  }
  return chunk;
}

size_t AviReader::read(uint8_t* buffer, size_t capacity) {
  const size_t received = file.read(buffer, std::min<size_t>(capacity, chunkRemaining));
  chunkRemaining -= static_cast<uint32_t>(received);
  return received;
}

uint32_t AviReader::seek(uint32_t milliseconds, uint32_t) {
  const auto frame = static_cast<uint32_t>(static_cast<uint64_t>(milliseconds) * 1000 / microsecondsPerFrame);
  auto point = std::upper_bound(seekPoints.begin(), seekPoints.end(), frame, [](uint32_t value, const SeekPoint& item) { return value < item.frame; });
  if (point == seekPoints.begin()) {
    position = movieStart + 4;
    nextFrame = 0;
    return 0;
  }
  --point;
  position = point->offset;
  nextFrame = point->frame;
  return timeOf(nextFrame);
}

}  // namespace cyborg
