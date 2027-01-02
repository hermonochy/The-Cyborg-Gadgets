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
#include "../../src/media/SvgDecoder.h"
#include "../../src/media/PacketDecoder.h"
#include "../../src/media/PictureDecoder.h"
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
  CHECK(!progressive.isPreview);
  EQUAL(progressive.width, 641);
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

namespace {

std::vector<uint8_t> reference(const std::string& name) {
  LargeVector<char> content;
  media().files.read("/sdcard/" + name, content, 8 * 1024 * 1024);
  return {content.begin(), content.end()};
}

// The mean difference per channel on a scale of 255.
double differenceFrom(const std::vector<uint8_t>& wanted, size_t frame, const uint16_t* pixels, int width, int height) {
  const size_t count = static_cast<size_t>(width) * height;
  if (wanted.size() < (frame + 1) * count * 3) return 1000;
  double sum = 0;
  for (size_t index = 0; index < count; ++index) {
    const uint8_t* colour = &wanted[(frame * count + index) * 3];
    sum += std::abs((pixels[index] >> 11) * 255 / 31 - colour[0]) + std::abs((pixels[index] >> 5 & 63) * 255 / 63 - colour[1]) +
           std::abs((pixels[index] & 31) * 255 / 31 - colour[2]);
  }
  return sum / static_cast<double>(count) / 3;
}

}  // namespace

TEST(picturesMatchAnotherDecoder) {
  const std::atomic<bool> cancelled{false};
  struct Case {
    const char* file;
    const char* reference;
    double tolerance;
  };
  for (const Case& item : {Case{"progressive.jpg", "progressive.raw", 6}, Case{"progressive444.jpg", "progressive444.raw", 4},
                           Case{"progressivegrey.jpg", "progressivegrey.raw", 4}, Case{"progressiverestart.jpg", "progressiverestart.raw", 6},
                           Case{"lossy.webp", "lossy.webp.raw", 5}, Case{"glass.webp", "glass.webp.raw", 5}, Case{"lossless.webp", "lossless.webp.raw", 4},
                           Case{"interlaced.png", "interlaced.png.raw", 4}, Case{"deep.png", "deep.png.raw", 4}, Case{"ink.jpg", "ink.jpg.raw", 6},
                           Case{"glass.png", "glass.png.raw", 4}, Case{"still.gif", "still.gif.raw", 4}}) {
    DecodedImage image;
    CHECK(decodeImage(media().files, std::string("/sdcard/") + item.file, image, cancelled) == ImageError::None);
    const double difference = differenceFrom(reference(item.reference), 0, image.pixels.get(), image.width, image.height);
    if (difference > item.tolerance) std::printf("%s differs by %.1f\n", item.file, difference);
    CHECK(difference <= item.tolerance);
  }
  DecodedImage large;
  CHECK(decodeImage(media().files, "/sdcard/progressivelarge.jpg", large, cancelled) == ImageError::None);
  EQUAL(large.width, 640);  // A quarter: at half the size, its passes would not fit in memory.
  CHECK(!large.isPreview);
  DecodedImage cut;
  decodeImage(media().files, "/sdcard/progressivecut.jpg", cut, cancelled);  // Any answer, but no crash.
}

TEST(animationsMatchAnotherDecoder) {
  for (const char* name : {"moving0.gif", "moving1.gif", "moving2.gif", "moving3.gif", "moving.webp"}) {
    FileSource source(media().files.open(std::string("/sdcard/") + name));
    const auto animation = openAnimation(source);
    CHECK(animation != nullptr);
    if (!animation) continue;
    const std::vector<uint8_t> wanted = reference(std::string(name) + ".raw");
    for (int round = 0; round < 2; ++round) {
      for (size_t frame = 0; frame < 6; ++frame) {
        uint32_t milliseconds = 0;
        CHECK(animation->next(milliseconds));
        if (std::strcmp(name, "moving.webp") != 0) EQUAL(static_cast<int>(milliseconds), 50 + static_cast<int>(frame) * 20);
        const double difference = differenceFrom(wanted, frame, animation->pixels(), animation->width(), animation->height());
        if (difference > 4) std::printf("%s frame %zu differs by %.1f\n", name, frame, difference);
        CHECK(difference <= 4);
      }
    }
    CHECK(animation->hasSeveralFrames());
  }
}

TEST(drawingsMadeOfShapes) {
  const std::string text = R"svg(<?xml version="1.0"?><!-- a test --><svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 40 20"><style>.b{fill:#00f}</style><defs><rect id="r" width="10" height="10"/>
    <linearGradient id="g"><stop offset="0" stop-color="red"/><stop offset="1" stop-color="lime"/></linearGradient></defs>
    <rect width="10" height="10" fill="red"/><path class="b" d="M10 0h10v10h-10z"/><use href="#r" x="20" fill="#0f0"/><g transform="translate(30 0)" style="display:none"><rect width="10" height="10"/></g>
    <rect y="10" width="40" height="10" fill="url(#g)"/><circle cx="35" cy="5" r="4" fill="currentColor"/></svg>)svg";
  int width = 0, height = 0;
  CHECK(looksLikeSvg(text) && readSvgSize(text, width, height));
  EQUAL(width, 40);
  EQUAL(height, 20);
  const std::atomic<bool> cancelled{false};
  ImageOptions options;
  options.background = 0xFFFF;
  options.drawingWidth = 80;
  options.drawingHeight = 40;
  options.foreground = 0xFF00FF;
  DecodedImage image;
  MemorySource source(reinterpret_cast<const uint8_t*>(text.data()), text.size());
  CHECK(decodeImage(source, image, cancelled, options) == ImageError::None);
  EQUAL(image.width, 80);
  const auto at = [&](int x, int y) { return image.pixels[y * 80 + x]; };
  EQUAL(at(10, 10), 0xF800);
  EQUAL(at(30, 10), 0x001F);
  EQUAL(at(50, 10), 0x07E0);
  EQUAL(at(61, 1), 0xFFFF);
  EQUAL(at(70, 10), 0xF81F);
  CHECK((at(2, 30) >> 11) > 28 && (at(77, 30) >> 5 & 63) > 58 && (at(40, 30) >> 11) < 20);
  // Cut off anywhere, or with loops in it, it must end.
  for (size_t length = 0; length < text.size(); length += 7) {
    DecodedImage part;
    decodeSvg(std::string_view(text).substr(0, length), 20, 10, options, part, cancelled);
  }
  DecodedImage loop;
  decodeSvg(R"svg(<svg viewBox="0 0 9 9"><g id="a"><use href="#a"/><use href="#a"/></g><path d="M0 0 A 1e30 1e-30 7 1 1 1e9 nan L L 5"/></svg>)svg", 20, 20, options, loop, cancelled);
}

// Damaged pictures may be refused or shown in part, but must never read or write outside their memory. The tests run
// with checks for that switched on.
TEST(damagedPicturesAreHarmless) {
  const std::atomic<bool> cancelled{false};
  uint32_t seed = 12345;
  const auto random = [&seed] { return seed = seed * 1103515245 + 12345, seed >> 8; };
  for (const char* name : {"progressive.jpg", "progressivegrey.jpg", "lossy.webp", "lossless.webp", "moving.webp", "moving3.gif", "still.gif", "glass.png", "interlaced.png", "deep.png", "ink.jpg", "rgb565.bmp"}) {
    const std::vector<uint8_t> original = reference(name);
    for (int round = 0; round < 60; ++round) {
      std::vector<uint8_t> damaged = original;
      const size_t reach = round % 2 ? std::min<size_t>(damaged.size(), 700) : damaged.size();
      for (int change = 0; change < 1 + round % 8; ++change) damaged[random() % reach] = static_cast<uint8_t>(random());
      if (round % 5 == 0) damaged.resize(random() % damaged.size());
      MemorySource source(damaged.data(), damaged.size());
      DecodedImage image;
      decodeImage(source, image, cancelled);
      if (const auto animation = openAnimation(source)) {
        uint32_t milliseconds;
        for (int frame = 0; frame < 8 && animation->next(milliseconds); ++frame) {
        }
      }
    }
  }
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
    CHECK(reader.open(media().files.open(std::string("/sdcard/") + item.name)) == MovieError::None);
    NEAR(reader.info().displayWidth() / reader.info().displayHeight(), item.shape, 0.02);
    EQUAL(reader.next().timeMs, 0u);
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
  CHECK(reader.open(media().files.open("/sdcard/pcm.avi")) == MovieError::None);
  EQUAL(reader.info().width, 320);
  EQUAL(reader.info().height, 180);
  NEAR(reader.info().durationMs, 6000, 1);
  NEAR(reader.info().framesPerSecond, 15, 0.01);
  CHECK(reader.info().audio.coding == AudioCoding::Pcm);
  CHECK(reader.canSeek());
  uint32_t frames = 0, soundBytes = 0;
  JpegFrame jpeg;
  BlockScaler scaler;
  scaler.configure(320, 180, 0, placePicture(320, 180, 410, 502, PictureFit::Fit));
  std::vector<uint16_t> frame(410 * 230);
  std::vector<uint8_t> data(100000);
  for (MoviePacket chunk = reader.next(); chunk.kind != PacketKind::End; chunk = reader.next()) {
    if (chunk.kind == PacketKind::Audio) soundBytes += chunk.length;
    if (chunk.kind != PacketKind::Video) continue;
    NEAR(chunk.timeMs, frames * 1000.0 / 15, 1);
    ++frames;
    CHECK(jpeg.decode(data.data(), reader.read(data.data(), data.size()), scaler, frame.data()));
  }
  EQUAL(frames, 90u);
  NEAR(soundBytes, 6 * 44100 * 2, 4000);
  const uint32_t reached = reader.seek(3333, 0);
  CHECK(reached <= 3333 && reached >= 2300);
  MoviePacket chunk = reader.next();
  while (chunk.kind == PacketKind::Audio) chunk = reader.next();
  EQUAL(chunk.timeMs, reached);

  AviReader other;
  CHECK(other.open(media().files.open("/sdcard/mp3.avi")) == MovieError::None);
  CHECK(other.info().audio.coding == AudioCoding::Mp3);
  CHECK(AviReader().open(media().files.open("/sdcard/wrongcodec.avi")) == MovieError::UnsupportedVideo);
  CHECK(AviReader().open(media().files.open("/sdcard/baseline.jpg")) == MovieError::NotMovie);
  AviReader cut;
  CHECK(cut.open(media().files.open("/sdcard/cut.avi")) == MovieError::None);
  CHECK(!cut.canSeek());
  while (cut.next().kind != PacketKind::End) {
  }
}

TEST(compressedSoundFormats) {
  struct Case {
    const char* file;
    uint32_t rate;
    int channels;
    uint32_t durationMs;
    double purity;
  };
  for (const Case& item : {Case{"lossless.flac", 44100, 2, 5000, 0.999}, Case{"fine.flac", 96000, 1, 3000, 0.999}, Case{"surround.flac", 44100, 2, 3000, 0.999},
                           Case{"flac.oga", 44100, 1, 3000, 0.999}, Case{"vorbis.ogg", 44100, 2, 5000, 0.99}, Case{"monovorbis.ogg", 22050, 1, 3000, 0.99},
                           Case{"music.opus", 48000, 2, 5000, 0.99}, Case{"speech.opus", 48000, 1, 3000, 0.95}, Case{"music.m4a", 44100, 2, 5000, 0.98},
                           Case{"front.m4a", 48000, 2, 5000, 0.98}, Case{"plain.aac", 44100, 2, 5000, 0.98}, Case{"apple.aiff", 44100, 1, 3000, 0.999},
                           Case{"apple24.aiff", 44100, 1, 3000, 0.999}, Case{"adpcm.wav", 44100, 2, 3000, 0.99}, Case{"monoadpcm.wav", 44100, 1, 3000, 0.99},
                           Case{"phone.wav", 8000, 1, 3000, 0.99}, Case{"phoneus.wav", 8000, 1, 3000, 0.99}}) {
    const auto decoder = openAudio(media().files, std::string("/sdcard/") + item.file);
    CHECK(decoder != nullptr);
    if (!decoder) {
      std::printf("%s was refused\n", item.file);
      continue;
    }
    const AudioInfo info = decoder->info();
    EQUAL(info.sampleRate, item.rate);
    EQUAL(static_cast<int>(info.channels), item.channels);
    NEAR(info.durationMs, item.durationMs, 120);
    const std::vector<int16_t> samples = decodeAll(*decoder);
    const double lengthMs = static_cast<double>(samples.size()) / info.channels * 1000 / info.sampleRate, purity = tonePurity(samples, info.sampleRate, info.channels);
    if (purity < item.purity || std::abs(lengthMs - item.durationMs) > 120) std::printf("%s: purity %.4f, %.0f ms\n", item.file, purity, lengthMs);
    NEAR(lengthMs, item.durationMs, 120);
    CHECK(purity >= item.purity);
    if (std::strstr(item.file, "lossless") || std::strstr(item.file, "music") || std::strstr(item.file, "vorbis.ogg") == item.file) {
      EQUAL(info.title, std::string("Tone"));
      EQUAL(info.artist, std::string("Bench"));
    }
    // After a jump the rest has to be as long as it should be, and still the same tone.
    for (const uint32_t target : {item.durationMs / 2, item.durationMs - 700, 200u}) {
      CHECK(decoder->seek(target));
      const std::vector<int16_t> rest = decodeAll(*decoder);
      const double restMs = static_cast<double>(rest.size()) / info.channels * 1000 / info.sampleRate;
      if (std::abs(restMs - (item.durationMs - target)) > 150) std::printf("%s: %.0f ms left after going to %u\n", item.file, restMs, target);
      NEAR(restMs, item.durationMs - target, 150);
      CHECK(tonePurity(rest, info.sampleRate, info.channels) > item.purity - 0.05);
    }
  }
}

namespace {

// Decodes a whole video without a player and compares its first pictures with what another decoder made of them.
void compareVideo(const char* name, uint32_t expectedFrames, double tolerance) {
  MovieError error;
  const auto reader = openMovie(media().files.open(std::string("/sdcard/") + name), error);
  CHECK(reader != nullptr);
  if (!reader) {
    std::printf("%s: %s\n", name, describe(error));
    return;
  }
  const MovieInfo& info = reader->info();
  const auto pictures = createPictureDecoder(info, reader->videoSetup());
  const std::vector<uint8_t> wanted = reference(std::string(name) + ".raw");
  std::vector<uint8_t> data(200000);
  std::vector<uint16_t> frame(static_cast<size_t>(info.width) * info.height);
  BlockScaler scaler;
  scaler.configure(info.width, info.height, 0, {{info.width, info.height}, 0, 0, {info.width, info.height}});
  uint32_t shown = 0, lastMs = 0;
  double worst = 0;
  for (MoviePacket packet = reader->next(); packet.kind != PacketKind::End; packet = reader->next()) {
    if (packet.kind != PacketKind::Video) continue;
    const size_t length = reader->read(data.data(), data.size());
    uint32_t dueMs = packet.timeMs;
    if (!pictures->accept(data.data(), length, dueMs)) continue;
    CHECK(shown == 0 || dueMs > lastMs);
    lastMs = dueMs;
    CHECK(pictures->draw(scaler, frame.data()));
    if ((shown + 1) * frame.size() * 3 <= wanted.size()) worst = std::max(worst, differenceFrom(wanted, shown, frame.data(), info.width, info.height));
    ++shown;
  }
  if (worst > tolerance || shown + 1 < expectedFrames) std::printf("%s: %u pictures, up to %.1f different\n", name, shown, worst);
  CHECK(worst <= tolerance);
  CHECK(shown + 1 >= expectedFrames && shown <= expectedFrames);
}

}  // namespace

TEST(videosMatchAnotherDecoder) {
  compareVideo("h264.mp4", 90, 6);
  compareVideo("h264.mkv", 90, 6);
  compareVideo("cropped.mp4", 30, 6);
  compareVideo("mpeg1.mpg", 150, 6);
}

TEST(videoContainers) {
  struct Case {
    const char* file;
    VideoCoding video;
    AudioCoding audio;
  };
  for (const Case& item : {Case{"h264.mp4", VideoCoding::H264, AudioCoding::Aac}, Case{"h264mp3.mp4", VideoCoding::H264, AudioCoding::Mp3},
                           Case{"h264.mkv", VideoCoding::H264, AudioCoding::Opus}, Case{"h264.avi", VideoCoding::H264, AudioCoding::Mp3},
                           Case{"jpeg.mov", VideoCoding::Jpeg, AudioCoding::Pcm}, Case{"jpeg.mkv", VideoCoding::Jpeg, AudioCoding::Aac},
                           Case{"adpcm.avi", VideoCoding::Jpeg, AudioCoding::Ima}, Case{"mpeg1.mpg", VideoCoding::Mpeg1, AudioCoding::Mp2}}) {
    MovieError error;
    const auto reader = openMovie(media().files.open(std::string("/sdcard/") + item.file), error);
    CHECK(reader != nullptr);
    if (!reader) {
      std::printf("%s: %s\n", item.file, describe(error));
      continue;
    }
    const MovieInfo& info = reader->info();
    CHECK(info.video == item.video);
    CHECK(info.audio.coding == item.audio);
    EQUAL(info.width, 320);
    EQUAL(info.height, 180);
    NEAR(info.durationMs, 6000, 150);
    NEAR(info.framesPerSecond, item.video == VideoCoding::Mpeg1 ? 25 : 15, 0.3);
    const auto packets = createPacketDecoder(info.audio);
    std::vector<int16_t> samples;
    uint32_t rate = 0;
    int channels = 0;
    std::vector<uint8_t> data(200000);
    const auto play = [&] {
      samples.clear();
      for (MoviePacket packet = reader->next(); packet.kind != PacketKind::End; packet = reader->next()) {
        const size_t length = reader->read(data.data(), data.size());
        EQUAL(length, static_cast<size_t>(packet.length));
        if (packet.kind != PacketKind::Audio) continue;
        packets->decode(data.data(), length, [&](const PacketDecoder::Sound& sound) {
          rate = sound.sampleRate;
          channels = sound.channels;
          samples.insert(samples.end(), sound.samples, sound.samples + sound.frames * sound.channels);
          return true;
        });
      }
    };
    play();
    const double lengthMs = static_cast<double>(samples.size()) / channels * 1000 / rate;
    NEAR(lengthMs, 6000, 150);
    CHECK(tonePurity(samples, rate, channels) > 0.97);
    CHECK(reader->canSeek());
    const uint32_t reached = reader->seek(4000, 0);
    if (reached < 2900 || reached > 4600) std::printf("%s went to %u instead of 4000\n", item.file, reached);
    CHECK(reached >= 2900 && reached <= 4600);
    packets->reset();
    play();
    NEAR(static_cast<double>(samples.size()) / channels * 1000 / rate, 6000 - reached, 700);
  }
  const auto refusal = [&](const char* file) {
    MovieError error;
    CHECK(openMovie(media().files.open(std::string("/sdcard/") + file), error) == nullptr);
    return error;
  };
  CHECK(refusal("high.mp4") == MovieError::UnsupportedProfile);
  CHECK(refusal("fragments.mp4") == MovieError::Fragmented);
  CHECK(refusal("music.m4a") == MovieError::NoVideo);
  CHECK(refusal("music.opus") == MovieError::NotMovie);
  MovieError error;
  const auto turned = openMovie(media().files.open("/sdcard/turned.mp4"), error);
  CHECK(turned && turned->info().clockwiseDegrees == 90);
  const auto cut = openMovie(media().files.open("/sdcard/cut.mp4"), error);
  CHECK(cut != nullptr);
  uint32_t packets = 0, lastMs = 0;
  for (MoviePacket packet = cut->next(); packet.kind != PacketKind::End; packet = cut->next(), ++packets) lastMs = packet.timeMs;
  CHECK(packets > 50 && lastMs > 2000 && lastMs < 5000);
}

TEST(damagedMediaIsHarmless) {
  uint32_t seed = 99;
  const auto random = [&seed] { return seed = seed * 1103515245 + 12345, seed >> 8; };
  const auto write = [](const std::vector<uint8_t>& data, const char* path) { media().files.replaceContent(path, reinterpret_cast<const char*>(data.data()), data.size()); };
  const char* files[] = {"lossless.flac", "vorbis.ogg", "music.opus", "music.m4a", "plain.aac", "adpcm.wav", "apple.aiff", "h264.mp4", "h264.mkv", "h264.avi", "jpeg.mov", "mpeg1.mpg"};
  for (const char* name : files) {
    const std::vector<uint8_t> original = reference(name);
    for (int round = 0; round < 12; ++round) {
      std::vector<uint8_t> damaged = original;
      const size_t reach = round % 3 == 0 ? std::min<size_t>(damaged.size(), 3000) : damaged.size();
      for (int change = 0; change < 1 + round * 3; ++change) damaged[random() % reach] = static_cast<uint8_t>(random());
      if (round % 4 == 3) damaged.resize(random() % damaged.size());
      write(damaged, "/sdcard/damaged.bin");
      if (const auto decoder = openAudio(media().files, "/sdcard/damaged.bin")) {
        std::vector<int16_t> block(AudioDecoder::maximumBlockFrames * 2);
        for (int count = 0; count < 400 && decoder->decode(block.data()) > 0; ++count) {
        }
        decoder->seek(1500);
        for (int count = 0; count < 50 && decoder->decode(block.data()) > 0; ++count) {
        }
      }
      MovieError error;
      const auto reader = openMovie(media().files.open("/sdcard/damaged.bin"), error);
      if (!reader || reader->info().width > 640 || reader->info().height > 480) continue;
      const MovieInfo& info = reader->info();
      const auto pictures = createPictureDecoder(info, reader->videoSetup());
      BlockScaler scaler;
      scaler.configure(info.width, info.height, 0, placePicture(320, 180, 410, 502, PictureFit::Fit));
      std::vector<uint16_t> frame(410 * 502);
      std::vector<uint8_t> data(100000);
      int left = 120;
      for (MoviePacket packet = reader->next(); packet.kind != PacketKind::End && left-- > 0; packet = reader->next()) {
        const size_t length = reader->read(data.data(), data.size());
        uint32_t dueMs = packet.timeMs;
        if (packet.kind == PacketKind::Video && pictures && pictures->accept(data.data(), length, dueMs)) pictures->draw(scaler, frame.data());
        if (left == 40) reader->seek(3000, 0);
      }
    }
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
