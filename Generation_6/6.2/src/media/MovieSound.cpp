#include "MovieSound.h"

namespace cyborg {

namespace {
constexpr uint32_t longestPacket = 32768;
}

bool MovieSoundDecoder::open(OpenFile source) {
  const uint32_t bytes = source.size();
  if (reader.open(std::move(source)) != MovieError::None) return false;
  const MovieInfo& movie = reader.info();
  packets = createPacketDecoder(movie.audio);
  if (!packets) return false;
  details.durationMs = movie.durationMs;
  details.title = movie.title;
  details.artist = movie.artist;
  if (movie.durationMs > 0) details.bitsPerSecond = static_cast<uint32_t>(static_cast<uint64_t>(bytes) * 8000 / movie.durationMs);
  // Only the decoder knows the true rate: HE-AAC files state half of it.
  for (int tries = 0; tries < 8 && details.channels == 0; ++tries) {
    if (!decodeMore()) return false;
  }
  return seek(0);
}

bool MovieSoundDecoder::decodeMore() {
  const MoviePacket next = reader.next();
  if (next.kind != PacketKind::Audio) return false;
  if (next.length == 0 || next.length > longestPacket) return true;
  packet.resize(next.length);
  packet.resize(reader.read(packet.data(), packet.size()));
  packets->decode(packet.data(), packet.size(), [this](const PacketDecoder::Sound& sound) { return enqueue(sound); });
  return true;
}

bool MovieSoundDecoder::seek(uint32_t milliseconds) {
  reader.seek(milliseconds, 0);
  packets->reset();
  clearQueue();
  return true;
}

}  // namespace cyborg
