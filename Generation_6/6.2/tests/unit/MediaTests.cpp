#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <thread>

#include "../../src/media/AviReader.h"
#include "../../src/media/BlockScaler.h"
#include "../../src/media/HalfRate.h"
#include "../../src/media/ImageDecoder.h"
#include "../../src/media/JpegFrame.h"
#include "../../src/media/JpegHeader.h"
#include "../../src/media/Resampler.h"
#include "../../src/media/WavRecorder.h"
#include "../../src/services/MediaPlayer.h"
#include "../../src/services/VideoPlayer.h"
#include "../host/HostState.h"
#include "Bench.h"
#include "Check.h"

using namespace cyborg;

namespace {

struct Media {
  MainLoop loop;
  EventBus events{loop};
  SdCard card;
  InternalFlash flash;
  FileService files{events, card, flash};
  Media() {
    if (std::system("rm -rf /sdcard /flash && mkdir -p /sdcard && cp " MEDIA_FOLDER "/* /sdcard/") != 0) std::abort();
    host::state().cardInserted = true;
    files.begin();
  }
};
Media& media() {
  static Media instance;
  return instance;
}

// Strength of a 440 Hz tone relative to everything in the signal, by correlation.
double tonePurity(const std::vector<int16_t>& samples, uint32_t rate, int channels) {
  double sine = 0, cosine = 0, total = 0;
  const size_t frames = samples.size() / channels;
  for (size_t frame = 0; frame < frames; ++frame) {
    const double value = samples[frame * channels], angle = 2 * M_PI * 440 * frame / rate;
    sine += value * std::sin(angle);
    cosine += value * std::cos(angle);
    total += value * value;
  }
  return total == 0 ? 0 : 2 * (sine * sine + cosine * cosine) / frames / total;
}

std::vector<int16_t> decodeAll(AudioDecoder& decoder) {
  std::vector<int16_t> all, block(AudioDecoder::maximumBlockFrames * 2);
  while (const size_t frames = decoder.decode(block.data())) all.insert(all.end(), block.begin(), block.begin() + frames * decoder.info().channels);
  return all;
}

int red(uint16_t pixel) { return (pixel >> 11) * 255 / 31; }

}  // namespace

TEST(audioFormats) {
  struct Case {
    const char* file;
    uint32_t rate;
    int channels;
  };
  for (const Case& item : {Case{"stereo16.wav", 44100, 2}, {"mono8.wav", 8000, 1}, {"mono24.wav", 48000, 1}, {"stereofloat.wav", 96000, 2},
                           {"cbr.mp3", 44100, 2}, {"plain22k.mp3", 22050, 1}}) {
    const auto decoder = openAudio(media().files, std::string("/sdcard/") + item.file);
    CHECK(decoder != nullptr);
    if (!decoder) continue;
    EQUAL(decoder->info().sampleRate, item.rate);
    EQUAL(static_cast<int>(decoder->info().channels), item.channels);
    NEAR(decoder->info().durationMs, 3000, 120);
    std::vector<int16_t> samples = decodeAll(*decoder);
    NEAR(static_cast<double>(samples.size()) / item.channels / item.rate, 3.0, 0.1);
    samples.erase(samples.begin(), samples.begin() + static_cast<long>(samples.size() / 4 / item.channels * item.channels));
    samples.resize(samples.size() / 2 / item.channels * item.channels);
    CHECK(tonePurity(samples, item.rate, item.channels) > 0.99);
  }
}

TEST(audioSeekingAndTags) {
  const auto decoder = openAudio(media().files, "/sdcard/vbr.mp3");
  NEAR(decoder->info().durationMs, 20000, 100);
  CHECK(decoder->seek(15000));
  NEAR(static_cast<double>(decodeAll(*decoder).size()) / 2 / 48000, 5.0, 0.6);
  CHECK(decoder->seek(0));
  NEAR(static_cast<double>(decodeAll(*decoder).size()) / 2 / 48000, 20.0, 0.1);
  const auto tagged = openAudio(media().files, "/sdcard/cbr.mp3");
  EQUAL(tagged->info().title, "Tóne");
  EQUAL(tagged->info().artist, "Test Bench");
  const auto wave = openAudio(media().files, "/sdcard/stereo16.wav");
  CHECK(wave->seek(2000));
  NEAR(static_cast<double>(decodeAll(*wave).size()) / 2 / 44100, 1.0, 0.001);
}

TEST(damagedAudioIsRefusedOrEnds) {
  CHECK(openAudio(media().files, "/sdcard/missing.mp3") == nullptr);
  CHECK(openAudio(media().files, "/sdcard/baseline.jpg") == nullptr);
  if (const auto noise = openAudio(media().files, "/sdcard/noise.mp3")) decodeAll(*noise);
  if (const auto cut = openAudio(media().files, "/sdcard/truncated.mp3")) decodeAll(*cut);
}

TEST(resamplerKeepsPitchAndLength) {
  for (const uint32_t rate : {8000u, 22050u, 44100u, 48000u, 96000u}) {
    Resampler resampler;
    resampler.configure(rate, 1, 44100);
    std::vector<int16_t> input(rate), output;
    for (uint32_t index = 0; index < rate; ++index) input[index] = static_cast<int16_t>(20000 * std::sin(2 * M_PI * 440 * index / rate));
    int16_t block[200];
    // Fed in uneven pieces, as a decoder would.
    for (size_t position = 0; position < input.size();) {
      const size_t piece = std::min<size_t>(input.size() - position, 37 + position % 501);
      size_t used = 0;
      const size_t produced = resampler.process(&input[position], piece, used, block, 100);
      output.insert(output.end(), block, block + produced * 2);
      position += used;
    }
    NEAR(static_cast<double>(output.size()) / 2, 44100, 110);
    CHECK(tonePurity(output, 44100, 2) > 0.98);
  }
}

TEST(imageFormats) {
  const std::atomic<bool> cancelled{false};
  DecodedImage reference;
  CHECK(decodeImage(media().files, "/sdcard/rgb.png", reference, cancelled) == ImageError::None);
  EQUAL(reference.width, 641);
  EQUAL(reference.height, 479);
  for (const char* file : {"baseline.jpg", "palette.png", "rgb24.bmp", "rgb565.bmp"}) {
    DecodedImage image;
    CHECK(decodeImage(media().files, std::string("/sdcard/") + file, image, cancelled) == ImageError::None);
    EQUAL(image.width, 641);
    EQUAL(image.height, 479);
    double difference = 0;
    for (int index = 0; index < 641 * 479; ++index) difference += std::abs(red(image.pixels[index]) - red(reference.pixels[index]));
    CHECK(difference / (641 * 479) < 14);
  }
}

TEST(imageLimits) {
  std::atomic<bool> cancelled{false};
  DecodedImage image;
  CHECK(decodeImage(media().files, "/sdcard/large.jpg", image, cancelled) == ImageError::None);
  EQUAL(image.width, 1000);
  EQUAL(image.sourceWidth, 4000);
  DecodedImage png;
  CHECK(decodeImage(media().files, "/sdcard/large.png", png, cancelled) == ImageError::None);
  EQUAL(png.width, 1000);
  EQUAL(png.height, 750);
  DecodedImage progressive;
  CHECK(decodeImage(media().files, "/sdcard/progressive.jpg", progressive, cancelled) == ImageError::None);
  CHECK(progressive.isPreview);
  EQUAL(progressive.width, 81);
  DecodedImage rotated;
  CHECK(decodeImage(media().files, "/sdcard/rotated.jpg", rotated, cancelled) == ImageError::None);
  EQUAL(rotated.clockwiseDegrees, 90);
  DecodedImage damaged;
  decodeImage(media().files, "/sdcard/cut.jpg", damaged, cancelled);
  CHECK(decodeImage(media().files, "/sdcard/noise.mp3", damaged, cancelled) == ImageError::Unsupported);
  CHECK(decodeImage(media().files, "/sdcard/none.jpg", damaged, cancelled) == ImageError::NotFound);
  cancelled = true;
  CHECK(decodeImage(media().files, "/sdcard/large.png", damaged, cancelled) == ImageError::Cancelled);
}

TEST(blockScaling) {
  EQUAL(fitInside(320, 180, 410, 502).width, 410);
  EQUAL(fitInside(320, 180, 410, 502).height, 230);
  EQUAL(fitInside(180, 320, 410, 502).height, 502);
  // Every target pixel must be written exactly from its nearest source, upright and turned.
  for (const int degrees : {0, 90, 180, 270}) {
    BlockScaler scaler;
    const bool turned = degrees % 180 != 0;
    const int width = turned ? 14 : 22, height = turned ? 22 : 14;
    scaler.configure(16, 10, degrees, {{width, height}, 0, 0, {width, height}});
    std::vector<uint16_t> source(160), frame(width * height, 0xFFFF);
    for (int index = 0; index < 160; ++index) source[index] = static_cast<uint16_t>(index);
    for (int y = 0; y < 10; y += 8) {
      for (int x = 0; x < 16; x += 8) scaler.place(&source[y * 16 + x], x, y, 8, std::min(8, 10 - y), 16, frame.data());
    }
    CHECK(std::find(frame.begin(), frame.end(), 0xFFFF) == frame.end());
    // Where the first and the last source pixel have to be.
    const int first = degrees == 0 ? 0 : degrees == 90 ? width - 1 : degrees == 180 ? width * height - 1 : (height - 1) * width;
    EQUAL(frame[first], 0);
    EQUAL(frame[width * height - 1 - first], 159);
  }
}

TEST(picturePlacement) {
  const auto shape = [](const Placement& p) { return static_cast<double>(p.scaled.width) / p.scaled.height; };
  struct Case {
    double width, height;
  };
  for (const Case& picture : {Case{1920, 1080}, Case{1080, 1920}, Case{640, 480}, Case{410, 502}, Case{502, 410}, Case{2.35 * 200, 200}, Case{16, 9}}) {
    for (const auto& [boundsWidth, boundsHeight] : {std::pair{410, 502}, std::pair{502, 410}}) {
      const Placement fit = placePicture(picture.width, picture.height, boundsWidth, boundsHeight, PictureFit::Fit);
      NEAR(shape(fit), picture.width / picture.height, 0.03);
      CHECK(fit.shown.width <= boundsWidth && fit.shown.height <= boundsHeight);
      CHECK(fit.shown.width == boundsWidth || fit.shown.height == boundsHeight);
      CHECK(fit.cropX == 0 && fit.cropY == 0);
      const Placement fill = placePicture(picture.width, picture.height, boundsWidth, boundsHeight, PictureFit::Fill);
      NEAR(shape(fill), picture.width / picture.height, 0.03);
      EQUAL(fill.shown.width, boundsWidth);
      EQUAL(fill.shown.height, boundsHeight);
      const Placement original = placePicture(picture.width, picture.height, boundsWidth, boundsHeight, PictureFit::Original);
      EQUAL(original.scaled.width, static_cast<int>(picture.width) & ~1);
      CHECK(original.shown.width <= boundsWidth && original.shown.height <= boundsHeight);
      for (const Placement& p : {fit, fill, original}) CHECK(p.shown.width % 2 == 0 && p.shown.height % 2 == 0);
    }
  }
  // The middle stays in the middle when the edges are cut off.
  BlockScaler scaler;
  scaler.configure(100, 50, 0, placePicture(100, 50, 40, 50, PictureFit::Fill));
  std::vector<uint16_t> source(5000), frame(40 * 50, 0xFFFF);
  for (int index = 0; index < 5000; ++index) source[index] = static_cast<uint16_t>(index % 100);
  scaler.place(source.data(), 0, 0, 100, 50, 100, frame.data());
  EQUAL(frame[0], 30);
  EQUAL(frame[39], 69);
}

TEST(videoShape) {
  // Files whose pixels are not square, and one with a wrong size in its header.
  struct Case {
    const char* name;
    double shape;
  };
  for (const Case& item : {Case{"pcm.avi", 16.0 / 9}, Case{"anamorphic.avi", 16.0 / 9}, Case{"tall.avi", 9.0 / 16}, Case{"badheader.avi", 16.0 / 9}}) {
    AviReader reader;
    CHECK(reader.open(media().files.open(std::string("/sdcard/") + item.name)) == AviError::None);
    NEAR(reader.info().displayWidth() / reader.info().displayHeight(), item.shape, 0.02);
    EQUAL(reader.next().frame, 0u);
  }
  const uint8_t sideways[] = {0xFF, 0xD8, 0xFF, 0xE1, 0, 34, 'E', 'x', 'i', 'f', 0, 0, 'M', 'M', 0, 42, 0, 0, 0, 8, 0, 1, 1, 0x12, 0, 3, 0, 0, 0, 1, 0, 6, 0, 0,
                              0, 0, 0, 0, 0xFF, 0xC0, 0, 17, 8, 0, 90, 0, 160, 3, 1, 0x22, 0, 2, 0x11, 1, 3, 0x11, 1};
  const JpegHeader header = readJpegHeader(sideways, sizeof(sideways));
  EQUAL(header.width, 160);
  EQUAL(header.height, 90);
  EQUAL(header.clockwiseDegrees, 90);
  CHECK(!readJpegHeader(sideways, 3).isValid());
}

TEST(aviHeadersAndChunks) {
  AviReader reader;
  CHECK(reader.open(media().files.open("/sdcard/pcm.avi")) == AviError::None);
  EQUAL(reader.info().width, 320);
  EQUAL(reader.info().height, 180);
  EQUAL(reader.info().frameCount, 90u);
  NEAR(reader.info().microsecondsPerFrame, 66667, 1);
  EQUAL(static_cast<int>(reader.info().audio.encoding), 1);
  CHECK(reader.canSeek());
  uint32_t frames = 0, soundBytes = 0;
  JpegFrame jpeg;
  BlockScaler scaler;
  scaler.configure(320, 180, 0, placePicture(320, 180, 410, 502, PictureFit::Fit));
  std::vector<uint16_t> frame(410 * 230);
  std::vector<uint8_t> data(100000);
  for (AviChunk chunk = reader.next(); chunk.kind != AviChunkKind::End; chunk = reader.next()) {
    if (chunk.kind == AviChunkKind::Audio) soundBytes += chunk.length;
    if (chunk.kind != AviChunkKind::Video) continue;
    EQUAL(chunk.frame, frames);
    ++frames;
    CHECK(jpeg.decode(data.data(), reader.readChunk(data.data(), data.size()), scaler, frame.data()));
  }
  EQUAL(frames, 90u);
  NEAR(soundBytes, 6 * 44100 * 2, 4000);
  const uint32_t reached = reader.seekToFrame(50);
  CHECK(reached <= 50 && reached >= 35);
  AviChunk chunk = reader.next();
  while (chunk.kind == AviChunkKind::Audio) chunk = reader.next();
  EQUAL(chunk.frame, reached);

  AviReader other;
  CHECK(other.open(media().files.open("/sdcard/mp3.avi")) == AviError::None);
  EQUAL(static_cast<int>(other.info().audio.encoding), 0x55);
  CHECK(AviReader().open(media().files.open("/sdcard/wrongcodec.avi")) == AviError::UnsupportedVideo);
  CHECK(AviReader().open(media().files.open("/sdcard/baseline.jpg")) == AviError::NotAvi);
  AviReader cut;
  CHECK(cut.open(media().files.open("/sdcard/cut.avi")) == AviError::None);
  CHECK(!cut.canSeek());
  while (cut.next().kind != AviChunkKind::End) {
  }
}

TEST(halvingTheSampleRate) {
  constexpr double pi = 3.14159265358979;
  const auto levelAfter = [&](double frequency) {
    HalfRate half;
    std::vector<int16_t> samples(8820);
    for (size_t index = 0; index < samples.size(); ++index) samples[index] = static_cast<int16_t>(10000 * std::sin(2 * pi * frequency * index / 44100));
    const size_t count = half.process(samples.data(), samples.size(), samples.data());
    EQUAL(count, samples.size() / 2);
    double sum = 0;
    for (size_t index = 100; index < count; ++index) sum += static_cast<double>(samples[index]) * samples[index];
    return std::sqrt(2 * sum / static_cast<double>(count - 100));
  };
  NEAR(levelAfter(1000), 10000, 150);
  NEAR(levelAfter(5000), 10000, 500);
  CHECK(levelAfter(17000) < 60);  // Would otherwise come back as a tone at 5 kHz.
}

TEST(recordingsInEveryQuality) {
  Bench& bench = newBench();
  host::state().cardInserted = true;
  bench.files.pollCard();
  bench.audio.begin();
  for (int quality = 0; quality < recordingQualityCount; ++quality) {
    const RecordingFormat& format = formatOf(static_cast<RecordingQuality>(quality));
    WavRecorder recorder(bench.files, bench.audio);
    std::atomic<bool> hasEnded{false};
    CHECK(recorder.start("/sdcard/test.wav", static_cast<RecordingQuality>(quality), UINT64_MAX, [&](const char* problem) {
      CHECK(problem == nullptr);
      hasEnded = true;
    }));
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    CHECK(!recorder.recentPeaks(50).empty());
    recorder.setPaused(true);
    std::this_thread::sleep_for(std::chrono::milliseconds(80));
    const uint32_t atPause = recorder.recordedMs();
    std::this_thread::sleep_for(std::chrono::milliseconds(120));
    NEAR(recorder.recordedMs(), atPause, 60);
    recorder.setPaused(false);
    recorder.stop();
    recorder.waitUntilWritten();
    CHECK(hasEnded);
    const auto decoder = openAudio(bench.files, "/sdcard/test.wav");
    CHECK(decoder != nullptr);
    if (!decoder) continue;
    EQUAL(decoder->info().sampleRate, format.sampleRate);
    EQUAL(decoder->info().channels, format.channels);
    CHECK(decoder->info().durationMs > 100);
  }
  // Running out of room ends the recording and keeps what fits.
  WavRecorder recorder(bench.files, bench.audio);
  std::string problem;
  std::atomic<bool> hasEnded{false};
  CHECK(recorder.start("/sdcard/full.wav", RecordingQuality::Stereo, 60000, [&](const char* text) {
    problem = text ? text : "";
    hasEnded = true;
  }));
  for (int wait = 0; wait < 300 && !hasEnded; ++wait) std::this_thread::sleep_for(std::chrono::milliseconds(10));
  EQUAL(problem, std::string("The storage is full"));
  recorder.stop();
  FileInfo info;
  CHECK(bench.files.info("/sdcard/full.wav", info) == FileError::None && info.size <= 60000 && info.size > 20000);
  CHECK(openAudio(bench.files, "/sdcard/full.wav") != nullptr);
}
