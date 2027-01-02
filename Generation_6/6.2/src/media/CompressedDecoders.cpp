#include "CompressedDecoders.h"

#include <strings.h>

#include <algorithm>
#include <cstring>

#include "../vendor/memory.h"
#include "../vendor/single/dr_flac.h"
#include "../vendor/single/stb_vorbis.h"
#include "ByteOrder.h"
#include "TagText.h"

namespace cyborg {

namespace {

constexpr size_t vorbisInput = 16384;
constexpr size_t longestVorbisHeader = 1024 * 1024;
constexpr int vorbisWorkspaces[] = {300 * 1024, 700 * 1024, 1500 * 1024};
constexpr uint32_t opusRate = 48000;
constexpr uint32_t opusSettling = 3840;  // 80 ms that the format asks to decode before a jump's target.
constexpr size_t aacHeaderBytes = 7;

void mixDown(const int16_t* wide, int channels, size_t frames, int16_t* samples) {
  for (size_t frame = 0; frame < frames; ++frame, wide += channels) {
    int left = wide[0], right = wide[1];
    for (int channel = 2; channel < channels; ++channel) {
      // The centre and everything else go to both sides, the pairs behind to their own.
      const int half = wide[channel] / 2;
      if (channel == 2 || channel == 3 || channel % 2 == 0) left += half;
      if (channel == 2 || channel == 3 || channel % 2 == 1) right += half;
    }
    samples[frame * 2] = static_cast<int16_t>(std::clamp(left * 2 / 3, -32768, 32767));
    samples[frame * 2 + 1] = static_cast<int16_t>(std::clamp(right * 2 / 3, -32768, 32767));
  }
}

}  // namespace

void readVorbisComments(const uint8_t* data, size_t length, AudioInfo& info) {
  size_t at = 0;
  const auto number = [&](uint32_t& value) {
    if (length - at < 4) return false;
    value = readLittle32(data + at);
    at += 4;
    return true;
  };
  uint32_t vendor, count;
  if (!number(vendor) || vendor > length - at) return;
  at += vendor;
  if (!number(count)) return;
  for (uint32_t index = 0; index < count && index < 200; ++index) {
    uint32_t size;
    if (!number(size) || size > length - at) return;
    const char* text = reinterpret_cast<const char*>(data + at);
    const auto take = [&](const char* name, std::string& target) {
      const size_t prefix = std::strlen(name);
      if (size > prefix && strncasecmp(text, name, prefix) == 0 && target.empty()) target.assign(text + prefix, std::min<size_t>(size - prefix, 200));
    };
    take("TITLE=", info.title);
    take("ARTIST=", info.artist);
    at += size;
  }
}

// ---- Shared queue ----

size_t QueuedDecoder::decode(int16_t* samples) {
  const size_t channels = details.channels;
  while (queueUsed == queue.size()) {
    clearQueue();
    if (!decodeMore()) return 0;
  }
  const size_t frames = std::min((queue.size() - queueUsed) / channels, maximumBlockFrames);
  std::memcpy(samples, queue.data() + queueUsed, frames * channels * sizeof(int16_t));
  queueUsed += frames * channels;
  return frames;
}

bool QueuedDecoder::enqueue(const PacketDecoder::Sound& sound) {
  if (details.channels == 0) {
    details.channels = sound.channels;
    details.sampleRate = sound.sampleRate;
  }
  if (sound.channels != details.channels || sound.sampleRate != details.sampleRate) return false;
  const size_t skipped = static_cast<size_t>(std::min<uint64_t>(framesToSkip, sound.frames));
  framesToSkip -= skipped;
  queue.insert(queue.end(), sound.samples + skipped * sound.channels, sound.samples + sound.frames * sound.channels);
  return true;
}

// ---- FLAC ----

struct FlacDecoder::Library {
  drflac* decoder = nullptr;
  ~Library() {
    if (decoder) drflac_close(decoder);
  }
};

bool FlacDecoder::open(OpenFile source) {
  file = std::make_unique<FileSource>(std::move(source));
  const drflac_allocation_callbacks memory{nullptr, [](size_t bytes, void*) { return vendorAllocate(bytes); },
                                           [](void* block, size_t bytes, void*) { return vendorReallocate(block, bytes); }, [](void* block, void*) { vendorFree(block); }};
  // The library hands one pointer to all its callbacks and calls the one for tags only while it opens the file.
  static thread_local AudioInfo* tags;
  tags = &details;
  library = std::make_unique<Library>();
  drflac*& decoder = library->decoder;
  decoder = drflac_open_with_metadata(
      [](void* user, void* buffer, size_t bytes) { return static_cast<FileSource*>(user)->read(buffer, bytes); },
      [](void* user, int offset, drflac_seek_origin origin) -> drflac_bool32 {
        auto* input = static_cast<FileSource*>(user);
        const int64_t base = origin == DRFLAC_SEEK_SET ? 0 : origin == DRFLAC_SEEK_CUR ? input->position() : input->size();
        const int64_t target = base + offset;
        return target >= 0 && target <= input->size() && input->seek(static_cast<uint32_t>(target));
      },
      [](void* user, drflac_int64* cursor) -> drflac_bool32 {
        *cursor = static_cast<FileSource*>(user)->position();
        return DRFLAC_TRUE;
      },
      [](void*, drflac_metadata* block) {
        if (block->type != DRFLAC_METADATA_BLOCK_TYPE_VORBIS_COMMENT || !tags || !block->pRawData) return;
        readVorbisComments(static_cast<const uint8_t*>(block->pRawData), block->rawDataSize, *tags);
      },
      file.get(), &memory);
  tags = nullptr;
  if (!decoder || decoder->channels < 1 || decoder->channels > 8 || decoder->sampleRate < 8000 || decoder->sampleRate > 192000) return false;
  details.sampleRate = decoder->sampleRate;
  details.channels = decoder->channels == 1 ? 1 : 2;
  if (decoder->channels > 2) wide.resize(maximumBlockFrames * decoder->channels);
  uint64_t frames = decoder->totalPCMFrameCount;
  if (frames == 0) {  // Written by a program that could not know it at the start.
    const uint32_t position = file->position();
    OggReader ogg;
    if (ogg.open(*file)) frames = static_cast<uint64_t>(std::max<int64_t>(0, ogg.lastPosition()));
    file->seek(position);
  }
  details.durationMs = static_cast<uint32_t>(frames * 1000 / decoder->sampleRate);
  if (details.durationMs > 0) details.bitsPerSecond = static_cast<uint32_t>(static_cast<uint64_t>(file->size()) * 8000 / details.durationMs);
  return true;
}

FlacDecoder::FlacDecoder() = default;
FlacDecoder::~FlacDecoder() = default;

size_t FlacDecoder::decode(int16_t* samples) {
  drflac* decoder = library->decoder;
  if (wide.empty()) return static_cast<size_t>(drflac_read_pcm_frames_s16(decoder, maximumBlockFrames, samples));
  const auto frames = static_cast<size_t>(drflac_read_pcm_frames_s16(decoder, maximumBlockFrames, wide.data()));
  mixDown(wide.data(), decoder->channels, frames, samples);
  return frames;
}

bool FlacDecoder::seek(uint32_t milliseconds) {
  drflac* decoder = library->decoder;
  uint64_t frame = static_cast<uint64_t>(milliseconds) * decoder->sampleRate / 1000;
  if (decoder->totalPCMFrameCount > 0) frame = std::min<uint64_t>(frame, decoder->totalPCMFrameCount - 1);
  return drflac_seek_to_pcm_frame(decoder, frame);
}

// ---- Opus ----

bool OggOpusDecoder::open(OpenFile source) {
  file = std::make_unique<FileSource>(std::move(source));
  if (!reader.open(*file)) return false;
  const LargeVector<uint8_t>& head = reader.firstPacket();
  if (head.size() < 19 || std::memcmp(head.data(), "OpusHead", 8) != 0 || head[9] < 1 || head[9] > 2) return false;
  delay = readLittle16(head.data() + 10);
  AudioFormat format;
  format.coding = AudioCoding::Opus;
  format.wave.channels = head[9];
  format.wave.sampleRate = opusRate;
  format.setup.assign(head.begin(), head.end());
  const int64_t length = reader.lastPosition() - delay;
  reader.rewind();
  if (!reader.nextPacket(packet) || !reader.nextPacket(packet)) return false;
  if (packet.size() > 8 && std::memcmp(packet.data(), "OpusTags", 8) == 0) readVorbisComments(packet.data() + 8, packet.size() - 8, details);
  packets = createPacketDecoder(format);
  details.sampleRate = opusRate;
  details.channels = head[9];
  details.durationMs = static_cast<uint32_t>(std::max<int64_t>(0, length) / 48);
  if (details.durationMs > 0) details.bitsPerSecond = static_cast<uint32_t>(static_cast<uint64_t>(file->size()) * 8000 / details.durationMs);
  skipFrames(delay);
  return packets != nullptr;
}

bool OggOpusDecoder::decodeMore() {
  if (!reader.nextPacket(packet)) return false;
  if (packet.size() >= 8 && std::memcmp(packet.data(), "Opus", 4) == 0) return true;  // The headers, after going back to the start.
  if (!packet.empty()) packets->decode(packet.data(), packet.size(), [this](const PacketDecoder::Sound& sound) { return enqueue(sound); });
  return true;
}

bool OggOpusDecoder::seek(uint32_t milliseconds) {
  const int64_t wanted = static_cast<int64_t>(milliseconds) * 48 + delay;
  const int64_t reached = reader.seek(std::max<int64_t>(0, wanted - opusSettling));
  packets->reset();
  clearQueue();
  skipFrames(static_cast<uint64_t>(std::max<int64_t>(0, wanted - reached)));
  return true;
}

// ---- Vorbis ----

bool VorbisDecoder::open(OpenFile source) {
  file = std::make_unique<FileSource>(std::move(source));
  if (!reader.open(*file) || std::memcmp(reader.firstPacket().data(), "\x01vorbis", 7) != 0) return false;
  const int64_t length = reader.lastPosition();
  LargeVector<uint8_t> comments;
  if (reader.nextPacket(comments) && reader.nextPacket(comments) && comments.size() > 7) readVorbisComments(comments.data() + 7, comments.size() - 7, details);

  // All three headers have to be in memory at once.
  if (!file->seek(0)) return false;
  int used = 0, error = VORBIS_need_more_data;
  for (size_t attempt = 0; attempt < std::size(vorbisWorkspaces) && !decoder;) {
    if (error == VORBIS_need_more_data) {
      const size_t held = input.size();
      if (held >= longestVorbisHeader) return false;
      input.resize(held + vorbisInput);
      const size_t received = file->read(input.data() + held, vorbisInput);
      input.resize(held + received);
      if (received == 0) return false;
    }
    const int bytes = vorbisWorkspaces[attempt];
    if (!workspace) workspace = allocateLarge<char>(static_cast<size_t>(bytes));
    if (!workspace) return false;
    const stb_vorbis_alloc memory{workspace.get(), bytes};
    decoder = stb_vorbis_open_pushdata(input.data(), static_cast<int>(input.size()), &used, &error, &memory);
    if (decoder) break;
    if (error == VORBIS_outofmem) {
      ++attempt;
      workspace.reset();
    } else if (error != VORBIS_need_more_data) {
      return false;
    }
  }
  if (!decoder) return false;
  inputUsed = static_cast<size_t>(used);
  const stb_vorbis_info info = stb_vorbis_get_info(decoder);
  if (info.sample_rate < 8000 || info.sample_rate > 96000 || info.channels < 1) return false;
  details.sampleRate = info.sample_rate;
  details.channels = info.channels == 1 ? 1 : 2;
  details.durationMs = static_cast<uint32_t>(std::max<int64_t>(0, length) * 1000 / info.sample_rate);
  if (details.durationMs > 0) details.bitsPerSecond = static_cast<uint32_t>(static_cast<uint64_t>(file->size()) * 8000 / details.durationMs);
  return true;
}

VorbisDecoder::~VorbisDecoder() {
  if (decoder) stb_vorbis_close(decoder);
}

bool VorbisDecoder::refill() {
  input.erase(input.begin(), input.begin() + static_cast<std::ptrdiff_t>(inputUsed));
  inputUsed = 0;
  const size_t held = input.size();
  if (held > longestVorbisHeader) return false;
  input.resize(held + vorbisInput);
  const size_t received = file->read(input.data() + held, vorbisInput);
  input.resize(held + received);
  return received > 0;
}

bool VorbisDecoder::decodeMore() {
  int channels = 0, frames = 0;
  float** output = nullptr;
  const int used = stb_vorbis_decode_frame_pushdata(decoder, input.data() + inputUsed, static_cast<int>(input.size() - inputUsed), &channels, &output, &frames);
  if (used == 0 && frames == 0) return refill();
  inputUsed += static_cast<size_t>(used);
  if (frames == 0) return true;
  if (wantedFrame >= 0) {
    const int64_t place = stb_vorbis_get_sample_offset64(decoder);  // After this block; negative until a page has told.
    if (place < 0) return true;
    const int64_t first = place - frames;
    if (place <= wantedFrame) return true;
    skipFrames(static_cast<uint64_t>(std::max<int64_t>(0, wantedFrame - first)));
    wantedFrame = -1;
  }
  samples.resize(static_cast<size_t>(frames) * details.channels);
  for (int channel = 0; channel < details.channels; ++channel) {
    const float* line = output[channel];
    for (int frame = 0; frame < frames; ++frame) {
      samples[static_cast<size_t>(frame) * details.channels + channel] = static_cast<int16_t>(std::clamp(line[frame], -1.0f, 1.0f) * 32767);
    }
  }
  enqueue({samples.data(), static_cast<size_t>(frames), details.sampleRate, details.channels});
  return true;
}

bool VorbisDecoder::seek(uint32_t milliseconds) {
  wantedFrame = static_cast<int64_t>(milliseconds) * details.sampleRate / 1000;
  // One page earlier than needed, because the decoder learns its place only from the end of a page.
  reader.seek(std::max<int64_t>(0, wantedFrame));
  stb_vorbis_flush_pushdata(decoder);
  clearQueue();
  input.clear();
  inputUsed = 0;
  return file->seek(reader.reachedPageStart());
}

// ---- AAC streams ----

bool looksLikeAac(const uint8_t* data, size_t length) { return length >= 2 && data[0] == 0xFF && (data[1] & 0xF6) == 0xF0; }

bool AacStreamDecoder::readFrame() {
  uint8_t header[aacHeaderBytes];
  for (int skipped = 0; skipped < 16384; ++skipped) {
    const uint32_t at = buffered->position();
    if (!buffered->readExactly(header, sizeof(header))) return false;
    const size_t length = static_cast<size_t>(header[3] & 3) << 11 | header[4] << 3 | header[5] >> 5;
    if (looksLikeAac(header, sizeof(header)) && length > sizeof(header)) {
      frame.resize(length);
      std::memcpy(frame.data(), header, sizeof(header));
      if (!buffered->readExactly(frame.data() + sizeof(header), length - sizeof(header))) return false;
      return true;
    }
    buffered->seek(at + 1);
  }
  return false;
}

bool AacStreamDecoder::open(OpenFile source) {
  file = std::make_unique<FileSource>(std::move(source));
  uint8_t tag[10];
  if (!file->readExactly(tag, sizeof(tag))) return false;
  if (std::memcmp(tag, "ID3", 3) == 0) audioStart = 10 + ((tag[6] & 0x7Fu) << 21 | (tag[7] & 0x7Fu) << 14 | (tag[8] & 0x7Fu) << 7 | (tag[9] & 0x7Fu));
  if (!file->seek(audioStart)) return false;
  buffered = std::make_unique<BufferedSource>(*file);
  AudioFormat format;
  format.coding = AudioCoding::Aac;
  packets = createPacketDecoder(format);
  if (!packets) return false;
  // The length is not stored anywhere, so it is estimated from the first few seconds.
  uint64_t bytes = 0, frames = 0;
  for (int count = 0; count < 100 && readFrame(); ++count) {
    bytes += frame.size();
    packets->decode(frame.data(), frame.size(), [&](const PacketDecoder::Sound& sound) {
      details.sampleRate = sound.sampleRate;
      details.channels = sound.channels;
      frames += sound.frames;
      return true;
    });
  }
  if (frames == 0 || details.sampleRate == 0) return false;
  const double milliseconds = static_cast<double>(frames) * 1000 / details.sampleRate;
  bytesPerMs = static_cast<double>(bytes) / milliseconds;
  details.durationMs = static_cast<uint32_t>((file->size() - audioStart) / bytesPerMs);
  details.bitsPerSecond = static_cast<uint32_t>(bytesPerMs * 8000);
  return seek(0);
}

bool AacStreamDecoder::decodeMore() {
  if (!readFrame()) return false;
  packets->decode(frame.data(), frame.size(), [this](const PacketDecoder::Sound& sound) { return enqueue(sound); });
  return true;
}

bool AacStreamDecoder::seek(uint32_t milliseconds) {
  clearQueue();
  packets->reset();
  return buffered->seek(std::min(audioStart + static_cast<uint32_t>(milliseconds * bytesPerMs), file->size()));
}

}  // namespace cyborg
