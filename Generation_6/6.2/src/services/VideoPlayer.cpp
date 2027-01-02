#include "VideoPlayer.h"

#include <algorithm>
#include <array>

#include "../core/Log.h"
#include "../media/AudioDecoder.h"
#include "../media/PacketDecoder.h"
#include "../media/PictureDecoder.h"

namespace cyborg {

namespace {

constexpr TaskConfig readerTask{"video read", 16384, 5, Core::System, true};
constexpr TaskConfig pictureTask{"video decode", 12288, 3, Core::System, true};
constexpr size_t pictureSlots = 7;  // One of them holds the picture on the screen.
constexpr size_t largestPicture = 96 * 1024;
constexpr size_t soundBlockBytes = 8192;
constexpr size_t soundBufferFrames = 65536;
constexpr int widestVideo = 800;
constexpr int largestPredictedPicture = 640 * 480;  // For codings that keep whole pictures in memory.
constexpr uint32_t noSeek = UINT32_MAX;
constexpr int longestSkip = 12;  // Even when far behind, show a picture now and then.
constexpr uint32_t hopelesslyLateMs = 1200;

}  // namespace

struct VideoPlayer::Session {
  struct CompressedPicture {
    HeapArray<uint8_t> data;
    uint32_t length = 0;
    uint32_t timeMs = 0;
  };

  uint32_t id = 0;
  std::string path;
  std::string problem;

  std::unique_ptr<MovieReader> reader;
  std::unique_ptr<PictureDecoder> pictures;
  std::unique_ptr<PacketDecoder> packets;
  MovieInfo info;
  std::shared_ptr<StreamSource> sound = std::make_shared<StreamSource>();
  std::function<void()> frameReady;
  std::function<void()> ended;

  // Compressed pictures travel through these slots; the queues carry slot numbers.
  std::array<CompressedPicture, pictureSlots> slots;
  MessageQueue<uint8_t> freeSlots{pictureSlots};
  MessageQueue<uint8_t> filledSlots{pictureSlots};

  // Decoded pictures rotate through three buffers: one shown, one ready, one being drawn.
  Mutex bufferMutex;
  std::array<HeapArray<uint16_t>, 3> buffers;
  int shown = 0, ready = 1, drawing = 2;
  bool hasNewPicture = false;
  std::array<FittedSize, 3> sizes{};

  Mutex viewMutex;
  VideoView view;
  std::atomic<bool> viewChanged{true};
  BlockScaler scaler;
  FittedSize pictureSize{};

  std::atomic<bool> cancelled{false};
  std::atomic<bool> paused{false};
  std::atomic<bool> readerDone{false};
  std::atomic<uint32_t> seekTarget{noSeek};
  std::atomic<uint32_t> generation{0};      // Goes up with every seek; pictures of older generations are discarded.
  std::atomic<uint32_t> slotGeneration[pictureSlots] = {};
  std::atomic<bool> showNextAtOnce{false};  // So that seeking while paused updates the picture.
  std::atomic<uint32_t> skipFrom{noSeek};   // Set when decoding is hopelessly late; the reader then looks for a key picture...
  std::atomic<uint32_t> skippedTo{0};       // ...and says where it is. Nothing before it needs decoding.

  // Without sound, time comes from the monotonic clock instead.
  std::atomic<int64_t> silentClockStartUs{0};
  std::atomic<uint32_t> silentClockBaseMs{0};

  std::atomic<uint32_t> picturesShown{0};
  std::atomic<uint32_t> picturesDropped{0};
  std::atomic<uint32_t> averageDecodeUs{0};

  void applyView() {
    if (!viewChanged.exchange(false)) return;
    VideoView wanted;
    {
      LockGuard guard(viewMutex);
      wanted = view;
    }
    const Placement placement = placePicture(info.displayWidth(), info.displayHeight(), wanted.width, wanted.height, wanted.fit);
    scaler.configure(info.width, info.height, info.clockwiseDegrees, placement);
    pictureSize = placement.shown;
  }

  void publish() {
    {
      LockGuard guard(bufferMutex);
      sizes[drawing] = pictureSize;
      std::swap(drawing, ready);
      hasNewPicture = true;
    }
    frameReady();
  }

  uint32_t clockMs() const {
    if (info.hasAudio()) return sound->audiblePositionMs();
    if (paused) return silentClockBaseMs;
    return silentClockBaseMs + static_cast<uint32_t>((uptimeUs() - silentClockStartUs) / 1000);
  }
  void setSilentClock(uint32_t milliseconds) {
    silentClockBaseMs = milliseconds;
    silentClockStartUs = uptimeUs();
  }
};

bool VideoPlayer::prepare(FileService& files, Session& session) {
  MovieError error;
  session.reader = openMovie(files.open(session.path), error);
  if (!session.reader) {
    session.problem = describe(error);
    return false;
  }
  session.info = session.reader->info();
  const bool isPredicted = session.info.video != VideoCoding::Jpeg;
  if (session.info.width > widestVideo || session.info.height > widestVideo || (isPredicted && session.info.width * session.info.height > largestPredictedPicture)) {
    session.problem = "The picture is too large. See the media guide for how to convert files.";
    return false;
  }
  if (session.info.hasAudio()) {
    session.packets = createPacketDecoder(session.info.audio);
    if (!session.packets) session.info.audio.coding = AudioCoding::None;
  }
  session.pictures = createPictureDecoder(session.info, session.reader->videoSetup());
  if (!session.pictures) {
    session.problem = "There is not enough memory for this video.";
    return false;
  }
  // Room for the whole screen, so that the view can change without new memory.
  const size_t pixels = static_cast<size_t>(session.view.width) * session.view.height;
  bool allocated = !session.info.hasAudio() || session.sound->allocate(soundBufferFrames);
  for (auto& buffer : session.buffers) {
    buffer = allocateLarge<uint16_t>(pixels);
    allocated = allocated && buffer;
    if (buffer) std::fill_n(buffer.get(), pixels, 0);
  }
  for (uint8_t slot = 0; slot < pictureSlots; ++slot) {
    session.slots[slot].data = allocateLarge<uint8_t>(largestPicture);
    allocated = allocated && session.slots[slot].data;
    session.freeSlots.send(slot);
  }
  if (!allocated) session.problem = "There is not enough memory for this video.";
  return allocated;
}

void VideoPlayer::readFile(const std::shared_ptr<Session>& session) {
  MovieReader& reader = *session->reader;
  const AudioFormat& format = session->info.audio;
  const bool isRaw = format.coding == AudioCoding::Pcm || format.coding == AudioCoding::Ima;
  const HeapArray<uint8_t> soundData = allocateLarge<uint8_t>(soundBlockBytes);
  uint32_t soundRate = 0;
  uint8_t soundChannels = 0;

  const auto pushSound = [&](const PacketDecoder::Sound& decoded) {
    if (decoded.sampleRate != soundRate || decoded.channels != soundChannels) {  // Some containers do not say, or say it wrongly.
      soundRate = decoded.sampleRate;
      soundChannels = decoded.channels;
      session->sound->configure(soundRate, soundChannels);
    }
    session->sound->push(decoded.samples, decoded.frames);
    return !session->cancelled && session->seekTarget == noSeek;
  };
  const auto readSound = [&](uint32_t length) {
    while (length > 0 && !session->cancelled && session->seekTarget == noSeek) {
      size_t wanted = std::min<size_t>(length, soundBlockBytes);
      if (isRaw) wanted -= wanted % format.wave.blockAlign;
      if (wanted == 0) break;
      const size_t received = reader.read(soundData.get(), wanted);
      if (received == 0) break;
      length -= static_cast<uint32_t>(received);
      session->packets->decode(soundData.get(), received, pushSound);
    }
  };

  while (soundData && !session->cancelled) {
    const uint32_t target = session->seekTarget.exchange(noSeek);
    if (target != noSeek) {
      const uint32_t before = session->clockMs();
      ++session->generation;
      const uint32_t actualMs = reader.seek(target, target > before ? before : 0);
      session->skipFrom = noSeek;
      session->skippedTo = 0;
      session->sound->flush(actualMs);
      session->setSilentClock(actualMs);
      session->showNextAtOnce = true;
      session->readerDone = false;
      if (session->packets) session->packets->reset();
      soundRate = 0;
    }
    const uint32_t skipFrom = session->skipFrom.exchange(noSeek);
    if (skipFrom != noSeek && reader.skipToKey(skipFrom)) session->skippedTo = noSeek;  // The next picture says when it is.
    if (session->readerDone) {
      sleepMs(20);
      continue;
    }
    const MoviePacket packet = reader.next();
    switch (packet.kind) {
      case PacketKind::End:
        session->sound->finish();
        session->readerDone = true;
        break;
      case PacketKind::Audio:
        if (session->packets) readSound(packet.length);
        break;
      case PacketKind::Video: {
        if (packet.length == 0 || packet.length > largestPicture) break;  // Empty packets repeat the previous picture.
        if (session->skippedTo == noSeek) session->skippedTo = std::max<uint32_t>(1, packet.timeMs);
        uint8_t slot;
        bool received = false;
        while (!received && !session->cancelled && session->seekTarget == noSeek) received = session->freeSlots.receive(slot, 20);
        if (!received) break;
        Session::CompressedPicture& picture = session->slots[slot];
        picture.length = static_cast<uint32_t>(reader.read(picture.data.get(), packet.length));
        picture.timeMs = packet.timeMs;
        session->slotGeneration[slot] = session->generation.load();
        session->filledSlots.send(slot);
        break;
      }
    }
  }
}

void VideoPlayer::showPictures(const std::shared_ptr<Session>& session) {
  constexpr int noSlot = -1;
  PictureDecoder& decoder = *session->pictures;
  const uint32_t frameMs = session->info.framesPerSecond > 1 ? static_cast<uint32_t>(1000 / session->info.framesPerSecond) : 40;
  int skipped = 0;
  int shownSlot = noSlot;  // Kept so that the picture on the screen can be drawn again in another size.
  uint32_t decodedGeneration = 0;
  const auto draw = [&] {
    session->applyView();
    return decoder.draw(session->scaler, session->buffers[session->drawing].get());
  };
  const auto redrawIfViewChanged = [&] {
    if (!session->viewChanged) return false;
    session->applyView();
    if (shownSlot != noSlot && draw()) session->publish();
    return true;
  };

  while (!session->cancelled) {
    redrawIfViewChanged();
    uint8_t slot;
    if (!session->filledSlots.receive(slot, 30)) {
      const bool soundFinished = !session->info.hasAudio() || session->sound->isDrained();
      if (session->readerDone && soundFinished && !session->paused) {
        session->ended();
        // Wait here in case the viewer seeks back.
        while (session->readerDone && !session->cancelled) {
          redrawIfViewChanged();
          sleepMs(20);
        }
      }
      continue;
    }
    const Session::CompressedPicture& compressed = session->slots[slot];
    uint32_t dueMs = compressed.timeMs;
    const auto isStale = [&] { return session->slotGeneration[slot] != session->generation || session->cancelled; };
    const auto giveBack = [&] { session->freeSlots.send(slot); };
    if (isStale()) {
      giveBack();
      continue;
    }
    if (decodedGeneration != session->slotGeneration[slot]) {
      decodedGeneration = session->slotGeneration[slot];
      decoder.reset();
    }
    const uint32_t skippedTo = session->skippedTo;
    if (skippedTo != 0 && skippedTo != noSeek) {
      if (dueMs < skippedTo) {
        ++session->picturesDropped;
        giveBack();
        continue;
      }
      session->skippedTo = 0;
      decoder.reset();
    }

    const auto isLate = [&](uint32_t due) { return session->clockMs() > due + frameMs && !session->showNextAtOnce && skipped < longestSkip; };
    if (!decoder.dependsOnEarlier() && isLate(dueMs)) {
      ++session->picturesDropped;
      ++skipped;
      giveBack();
      continue;
    }
    if (decoder.dependsOnEarlier() && session->clockMs() > dueMs + hopelesslyLateMs && session->skippedTo == 0) session->skipFrom = session->clockMs() + 300;
    const int64_t startedUs = uptimeUs();
    const bool hasPicture = decoder.accept(compressed.data.get(), compressed.length, dueMs);
    if (!hasPicture || (decoder.dependsOnEarlier() && isLate(dueMs))) {
      if (hasPicture) {
        ++session->picturesDropped;
        ++skipped;
      }
      giveBack();
      sleepMs(1);
      continue;
    }
    skipped = 0;
    bool drawn = draw();
    const auto tookUs = static_cast<uint32_t>(uptimeUs() - startedUs);
    session->averageDecodeUs = session->averageDecodeUs == 0 ? tookUs : (session->averageDecodeUs * 7 + tookUs) / 8;

    // The sound clock stands still when its buffer runs dry, for instance because the sound is shorter than the video
    // or badly interleaved. Showing pictures at their normal pace then lets the reader reach whatever comes next.
    const uint32_t waitingSince = uptimeMs();
    bool isShown = false;
    while (!isStale() && !session->showNextAtOnce && session->clockMs() < dueMs) {
      const bool starved = session->info.hasAudio() && !session->paused && session->sound->bufferedMs() == 0;
      if (starved && uptimeMs() - waitingSince >= frameMs) break;
      if (session->viewChanged) {
        drawn = draw();
        // While paused, this picture is shown a moment early. The one before it is gone from the decoder.
        if (drawn && (isShown || session->paused)) {
          session->publish();
          isShown = true;
        }
      }
      sleepMs(std::clamp<uint32_t>(dueMs - session->clockMs(), 1, 10));
    }
    if (drawn && !isStale()) {
      session->showNextAtOnce = false;
      ++session->picturesShown;
      if (!isShown) session->publish();
      if (shownSlot != noSlot) session->freeSlots.send(static_cast<uint8_t>(shownSlot));
      shownSlot = slot;
    } else {
      giveBack();
    }
    sleepMs(1);  // When decoding takes all the time there is, saving files and other work still gets a turn.
  }
}

void VideoPlayer::open(const std::string& path, const VideoView& view, std::function<void()> whenFrameReady) {
  close();
  current = VideoState::Opening;
  lastProblem.clear();
  lease = files.lease(path);
  session = std::make_shared<Session>();
  session->id = ++lastSessionId;
  session->path = path;
  session->view = view;
  session->frameReady = [this, id = session->id, notify = std::move(whenFrameReady)] {
    loop.post([this, id, notify] {
      if (session && session->id == id) notify();
    });
  };
  session->ended = [this, id = session->id] { loop.post([this, id] { handleEnd(id); }); };
  auto prepared = std::make_shared<bool>(false);
  jobs.submit([this, opened = session, prepared] { *prepared = prepare(files, *opened); },
              [this, opened = session, prepared] {
                if (opened != session) return;
                if (!*prepared || !start(opened)) {
                  lastProblem = opened->problem.empty() ? "There is not enough memory for this video." : opened->problem;
                  current = VideoState::Failed;
                  opened->cancelled = true;
                  session.reset();
                  lease.release();
                }
                events.post({EventType::VideoChanged});
              });
  events.post({EventType::VideoChanged});
}

bool VideoPlayer::start(const std::shared_ptr<Session>& opened) {
  opened->setSilentClock(0);
  if (!startTask(readerTask, [opened] { readFile(opened); }) || !startTask(pictureTask, [opened] { showPictures(opened); })) return false;
  if (opened->info.hasAudio()) audio.play(AudioChannel::Media, opened->sound);
  current = VideoState::Playing;
  return true;
}

void VideoPlayer::close() {
  if (session) {
    const VideoStatistics result = statistics();
    if (result.shown > 0) {
      logInfo("video", "%u shown, %u dropped, %u ms to decode", static_cast<unsigned>(result.shown), static_cast<unsigned>(result.dropped),
              static_cast<unsigned>(result.averageDecodeMs));
    }
    session->cancelled = true;
    session->sound->stop();
    if (current == VideoState::Playing && session->info.hasAudio()) audio.stop(AudioChannel::Media);
    session.reset();
  }
  lease.release();
  current = VideoState::Closed;
}

void VideoPlayer::handleEnd(uint32_t sessionId) {
  if (!session || session->id != sessionId || current != VideoState::Playing) return;
  current = VideoState::Ended;
  events.post({EventType::VideoChanged});
}

void VideoPlayer::setView(const VideoView& view) {
  if (!session) return;
  {
    LockGuard guard(session->viewMutex);
    session->view = view;
  }
  session->viewChanged = true;
}

void VideoPlayer::pause() {
  if (current != VideoState::Playing) return;
  if (session->info.hasAudio()) audio.stop(AudioChannel::Media);
  session->silentClockBaseMs = session->clockMs();
  session->paused = true;
  current = VideoState::Paused;
  events.post({EventType::VideoChanged});
}

void VideoPlayer::resume() {
  if (current == VideoState::Ended) {
    seek(0);
    return;
  }
  if (current == VideoState::Paused) startClock();
}

void VideoPlayer::startClock() {
  session->silentClockStartUs = uptimeUs();
  session->paused = false;
  if (session->info.hasAudio()) audio.play(AudioChannel::Media, session->sound);
  current = VideoState::Playing;
  events.post({EventType::VideoChanged});
}

void VideoPlayer::seek(uint32_t milliseconds) {
  if (!session || current == VideoState::Opening) return;
  session->seekTarget = std::min(milliseconds, durationMs());
  if (current == VideoState::Ended) {
    session->sound->reopen();
    startClock();
  }
}

bool VideoPlayer::canSeek() const { return session && current != VideoState::Opening && session->reader->canSeek(); }

uint32_t VideoPlayer::positionMs() const {
  if (!session || current == VideoState::Opening) return 0;
  const uint32_t target = session->seekTarget;
  return std::min(target != noSeek ? target : session->clockMs(), durationMs());
}

uint32_t VideoPlayer::durationMs() const { return session && current != VideoState::Opening ? session->info.durationMs : 0; }

MovieInfo VideoPlayer::info() const { return session && current != VideoState::Opening ? session->info : MovieInfo{}; }

VideoStatistics VideoPlayer::statistics() const {
  if (!session) return {};
  return {session->picturesShown, session->picturesDropped, session->averageDecodeUs / 1000};
}

VideoFrame VideoPlayer::currentFrame() {
  if (!session || current == VideoState::Opening) return {};
  LockGuard guard(session->bufferMutex);
  if (session->hasNewPicture) {
    std::swap(session->shown, session->ready);
    session->hasNewPicture = false;
  }
  const FittedSize size = session->sizes[session->shown];
  if (size.width == 0) return {};
  return {session->buffers[session->shown].get(), size.width, size.height};
}

}  // namespace cyborg
