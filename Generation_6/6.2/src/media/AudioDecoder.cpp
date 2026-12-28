#include "AudioDecoder.h"

#include <cstring>

#include "Mp3Decoder.h"
#include "WavDecoder.h"

namespace cyborg {

const char* const supportedAudioExtensions[] = {"mp3", "wav", nullptr};

std::unique_ptr<AudioDecoder> openAudio(FileService& files, const std::string& path) {
  OpenFile file = files.open(path);
  uint8_t header[12];
  if (!file || file.read(header, sizeof(header)) != sizeof(header) || !file.seek(0)) return nullptr;

  std::unique_ptr<AudioDecoder> decoder;
  if (std::memcmp(header, "RIFF", 4) == 0) {
    decoder = std::make_unique<WavDecoder>();
  } else if (looksLikeMp3(header, sizeof(header)) || paths::extension(path) == "mp3") {
    decoder = std::make_unique<Mp3Decoder>();
  }
  if (!decoder || !decoder->open(std::move(file))) return nullptr;
  return decoder;
}

}  // namespace cyborg
