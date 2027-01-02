#include "AudioDecoder.h"

#include <cstring>

#include "CompressedDecoders.h"
#include "MovieSound.h"
#include "Mp3Decoder.h"
#include "WavDecoder.h"

namespace cyborg {

namespace {

std::unique_ptr<AudioDecoder> decoderFor(FileService& files, const std::string& path, const uint8_t* start, size_t length) {
  const auto begins = [start](const char* text) { return std::memcmp(start, text, std::strlen(text)) == 0; };
  if (begins("RIFF") || begins("FORM")) return std::make_unique<WavDecoder>();
  if (begins("fLaC")) return std::make_unique<FlacDecoder>();
  if (std::memcmp(start + 4, "ftyp", 4) == 0 || std::memcmp(start + 4, "moov", 4) == 0) return std::make_unique<MovieSoundDecoder>();
  if (looksLikeAac(start, length)) return std::make_unique<AacStreamDecoder>();
  if (begins("OggS")) {
    FileSource source(files.open(path));
    OggReader ogg;
    if (!source || !ogg.open(source)) return nullptr;
    const char* coding = reinterpret_cast<const char*>(ogg.firstPacket().data());
    if (coding[0] == 'O') return std::make_unique<OggOpusDecoder>();
    if (coding[0] == 1) return std::make_unique<VorbisDecoder>();
    return std::make_unique<FlacDecoder>();
  }
  const std::string extension = paths::extension(path);
  if (extension == "aac") return std::make_unique<AacStreamDecoder>();  // With a tag in front.
  if (looksLikeMp3(start, length) || extension == "mp3") return std::make_unique<Mp3Decoder>();
  return nullptr;
}

}  // namespace

const char* const supportedAudioExtensions[] = {"mp3", "m4a", "aac", "ogg", "oga", "opus", "flac", "wav", "aiff", "aif", nullptr};

std::unique_ptr<AudioDecoder> openAudio(FileService& files, const std::string& path) {
  OpenFile file = files.open(path);
  uint8_t header[12];
  if (!file || file.read(header, sizeof(header)) != sizeof(header) || !file.seek(0)) return nullptr;
  try {
    std::unique_ptr<AudioDecoder> decoder = decoderFor(files, path, header, sizeof(header));
    if (decoder && decoder->open(std::move(file)) && decoder->info().sampleRate > 0 && decoder->info().channels > 0) return decoder;
  } catch (const std::bad_alloc&) {
  }
  return nullptr;
}

}  // namespace cyborg
