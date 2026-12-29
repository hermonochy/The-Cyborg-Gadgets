#include "AviReader.h"

#include <strings.h>

#include <algorithm>
#include <cmath>
#include <cstring>

#include "ByteOrder.h"
#include "JpegHeader.h"

namespace cyborg {

namespace {

constexpr uint32_t chunkHeaderBytes = 8;
constexpr uint32_t listHeaderBytes = 12;
constexpr uint32_t indexEntryBytes = 16;
constexpr uint32_t indexBlockBytes = 4096;
constexpr uint32_t secondUs = 1000000;

bool hasTag(const uint8_t* data, const char* tag) { return std::memcmp(data, tag, 4) == 0; }

bool isJpegTag(const uint8_t* data) {
  const char* tag = reinterpret_cast<const char*>(data);
  return strncasecmp(tag, "MJPG", 4) == 0 || strncasecmp(tag, "JPEG", 4) == 0;
}

int streamOf(const uint8_t* tag) { return tag[0] >= '0' && tag[0] <= '9' && tag[1] >= '0' && tag[1] <= '9' ? (tag[0] - '0') * 10 + tag[1] - '0' : -1; }

}  // namespace

const char* describe(AviError error) {
  switch (error) {
    case AviError::None:
      return "";
    case AviError::NotAvi:
      return "This is not a complete AVI file.";
    case AviError::NoVideo:
      return "The file contains no video.";
    case AviError::UnsupportedVideo:
      return "Only Motion JPEG video can be played. See the media guide for how to convert files.";
    case AviError::UnsupportedAudio:
      return "The sound must be PCM or MP3. See the media guide for how to convert files.";
  }
  return "";
}

AviError AviReader::open(OpenFile source) {
  file = std::move(source);
  const AviError error = readHeaders();
  if (error != AviError::None) return error;
  position = movieStart + 4;
  examineFirstPicture();
  return AviError::None;
}

// The stream header is often careless about size and says nothing of pixels that are not square; the pictures know.
void AviReader::examineFirstPicture() {
  constexpr size_t headerBytes = 4096;
  constexpr double leastDifference = 0.02;  // The frame aspect is stored too coarsely for anything finer.
  const HeapArray<uint8_t> start = allocateLarge<uint8_t>(headerBytes);
  AviChunk chunk = next();
  for (int tries = 0; tries < 60 && chunk.kind != AviChunkKind::End && (chunk.kind != AviChunkKind::Video || chunk.length < 64); ++tries) chunk = next();
  if (start && chunk.kind == AviChunkKind::Video) {
    const JpegHeader picture = readJpegHeader(start.get(), readChunk(start.get(), headerBytes));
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

AviError AviReader::readHeaders() {
  uint8_t header[listHeaderBytes];
  if (file.read(header, sizeof(header)) != sizeof(header) || !hasTag(header, "RIFF") || !hasTag(header + 8, "AVI ")) return AviError::NotAvi;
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
  if (movieStart == 0) return AviError::NotAvi;
  if (videoStream < 0) return AviError::NoVideo;
  if (!videoIsJpeg || details.width <= 0 || details.height <= 0) return AviError::UnsupportedVideo;
  if (audioStream >= 0 && !audioIsPlayable) return AviError::UnsupportedAudio;
  if (details.microsecondsPerFrame == 0) details.microsecondsPerFrame = secondUs / 15;
  details.hasAudio = audioStream >= 0;
  return AviError::None;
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
      details.microsecondsPerFrame = readLittle32(body);
      details.frameCount = readLittle32(body + 16);
    } else if (hasTag(data, "strh") && received >= 36) {
      inVideoStream = videoStream < 0 && hasTag(body, "vids");
      inAudioStream = audioStream < 0 && hasTag(body, "auds");
      if (inVideoStream) {
        videoStream = streamIndex;
        videoIsJpeg = isJpegTag(body + 4);
        const uint32_t scale = readLittle32(body + 20), rate = readLittle32(body + 24), frames = readLittle32(body + 32);
        if (scale > 0 && rate > 0) details.microsecondsPerFrame = static_cast<uint32_t>(static_cast<uint64_t>(scale) * secondUs / rate);
        if (frames > 0) details.frameCount = frames;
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
        videoIsJpeg = videoIsJpeg || isJpegTag(body + 16);
      } else if (inAudioStream) {
        details.audio = parseWaveFormat(body, received);
        audioIsPlayable = isPlayablePcm(details.audio) || details.audio.encoding == waveEncodingMp3;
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
  const uint32_t spacing = std::max<uint32_t>(1, details.microsecondsPerFrame ? secondUs / details.microsecondsPerFrame : 15);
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
      if (frame % spacing == 0) seekPoints.push_back({frame, offsetsAreAbsolute ? offset : movieStart + offset});
      ++frame;
    }
    done += received;
  }
  if (frame > 0) details.frameCount = frame;
}

AviChunk AviReader::next() {
  AviChunk chunk;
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
      chunk = {AviChunkKind::Video, length, nextFrame++};
    } else if (stream == audioStream && stream >= 0 && header[2] == 'w') {
      chunk = {AviChunkKind::Audio, length, 0};
    } else {
      continue;
    }
    chunkRemaining = length;
    return chunk;
  }
  return chunk;
}

size_t AviReader::readChunk(uint8_t* buffer, size_t capacity) {
  const size_t received = file.read(buffer, std::min<size_t>(capacity, chunkRemaining));
  chunkRemaining -= static_cast<uint32_t>(received);
  return received;
}

uint32_t AviReader::seekToFrame(uint32_t frame) {
  auto point = std::upper_bound(seekPoints.begin(), seekPoints.end(), frame, [](uint32_t value, const SeekPoint& item) { return value < item.frame; });
  if (point == seekPoints.begin()) {
    position = movieStart + 4;
    nextFrame = 0;
    return 0;
  }
  --point;
  position = point->offset;
  nextFrame = point->frame;
  return nextFrame;
}

}  // namespace cyborg
