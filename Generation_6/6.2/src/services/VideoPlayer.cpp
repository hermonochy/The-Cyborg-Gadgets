#include "VideoPlayer.h"

#include <algorithm>
#include <array>

#include "../core/Log.h"
#include "../media/JpegFrame.h"
#include "../media/Mp3Decoder.h"

namespace cyborg {

namespace {

constexpr TaskConfig readerTask{"video read", 6144, 5, Core::System};
constexpr TaskConfig pictureTask{"video decode", 6144, 3, Core::System};
constexpr size_t pictureSlots = 7;  // One of them holds the picture on the screen.
constexpr size_t largestPicture = 96 * 1024;
constexpr size_t soundBlockBytes = 8192;
constexpr size_t soundBufferFrames = 65536;
constexpr int widestVideo = 800;
constexpr uint32_t noSeek = UINT32_MAX;
constexpr int longestSkip = 12;  // Even when far behind, show a picture now and then.

}  // namespace

struct VideoPlayer::Session {
  struct CompressedPicture {
    HeapArray<uint8_t> data;
    uint32_t length = 0;
    uint32_t frame = 0;
  };

  uint32_t id = 0;
  std::string path;
  std::string problem;

  AviReader reader;
  AviInfo info;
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
    if (info.hasAudio) return sound->audiblePositionMs();
    if (paused) return silentClockBaseMs;
    return silentClockBaseMs + static_cast<uint32_t>((uptimeUs() - silentClockStartUs) / 1000);
  }
  void setSilentClock(uint32_t milliseconds) {
    silentClockBaseMs = milliseconds;
    silentClockStartUs = uptimeUs();
  }
};

bool VideoPlayer::prepare(FileService& files, Session& session) {
  const AviError error = session.reader.open(files.open(session.path));
  if (error != AviError::None) {
    session.problem = describe(error);
    return false;
  }
  session.info = session.reader.info();
  if (session.info.width > widestVideo || session.info.height > widestVideo) {
    session.problem = "The picture is too large. See the media guide for how to convert files.";
    return false;
  }
  // Room for the whole screen, so that the view can change without new memory.
  const size_t pixels = static_cast<size_t>(session.view.width) * session.view.height;
  bool allocated = !session.info.hasAudio || session.sound->allocate(soundBufferFrames);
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
  AviReader& reader = session->reader;
  const WaveFormat& format = session->info.audio;
  const bool isMp3 = format.encoding == waveEncodingMp3;
  Mp3FrameDecoder mp3;
  const HeapArray<uint8_t> soundData = allocateLarge<uint8_t>(soundBlockBytes);
  const HeapArray<int16_t> samples = allocateLarge<int16_t>(std::max<size_t>(soundBlockBytes, AudioDecoder::maximumBlockFrames * 2));
  size_t soundHeld = 0;
  if (session->info.hasAudio) {
    session->sound->configure(format.sampleRate, static_cast<uint8_t>(format.channels));
    if (isMp3) mp3.reset();
  }

  const auto readSound = [&](uint32_t length) {
    while (length > 0 && !session->cancelled && session->seekTarget == noSeek) {
      size_t wanted = std::min<size_t>(length, soundBlockBytes - soundHeld);
      if (!isMp3) wanted -= wanted % format.blockAlign;
      if (wanted == 0) break;
      const size_t received = reader.readChunk(soundData.get() + soundHeld, wanted);
      if (received == 0) break;
      length -= static_cast<uint32_t>(received);
      if (!isMp3) {
        const size_t frames = received / format.blockAlign;
        convertPcm(format, soundData.get(), frames, samples.get());
        session->sound->push(samples.get(), frames);
        continue;
      }
      soundHeld += received;
      uint8_t* cursor = soundData.get();
      size_t remaining = soundHeld;
      for (;;) {
        const Mp3FrameDecoder::Result result = mp3.decode(cursor, remaining, samples.get());
        if (result.frames == 0) break;
        if (result.channels == format.channels) session->sound->push(samples.get(), result.frames);
      }
      std::copy(cursor, cursor + remaining, soundData.get());
      soundHeld = remaining;
    }
  };

  while (soundData && samples && !session->cancelled) {
    const uint32_t target = session->seekTarget.exchange(noSeek);
    if (target != noSeek) {
      ++session->generation;
      const uint32_t frame = reader.seekToFrame(static_cast<uint32_t>(static_cast<uint64_t>(target) * 1000 / session->info.microsecondsPerFrame));
      const auto actualMs = static_cast<uint32_t>(static_cast<uint64_t>(frame) * session->info.microsecondsPerFrame / 1000);
      session->sound->flush(actualMs);
      session->setSilentClock(actualMs);
      session->showNextAtOnce = true;
      session->readerDone = false;
      soundHeld = 0;
      if (isMp3) mp3.reset();
      session->sound->configure(std::max<uint32_t>(8000, format.sampleRate), static_cast<uint8_t>(std::max<uint16_t>(1, format.channels)));
    }
    if (session->readerDone) {
      sleepMs(20);
      continue;
    }
    const AviChunk chunk = reader.next();
    switch (chunk.kind) {
      case AviChunkKind::End:
        session->sound->finish();
        session->readerDone = true;
        break;
      case AviChunkKind::Audio:
        readSound(chunk.length);
        break;
      case AviChunkKind::Video: {
        if (chunk.length == 0 || chunk.length > largestPicture) break;  // Empty chunks repeat the previous picture.
        uint8_t slot;
        bool received = false;
        while (!received && !session->cancelled && session->seekTarget == noSeek) received = session->freeSlots.receive(slot, 20);
        if (!received) break;
        Session::CompressedPicture& picture = session->slots[slot];
        picture.length = static_cast<uint32_t>(reader.readChunk(picture.data.get(), chunk.length));
        picture.frame = chunk.frame;
        session->slotGeneration[slot] = session->generation.load();
        session->filledSlots.send(slot);
        break;
      }
    }
  }
}

void VideoPlayer::showPictures(const std::shared_ptr<Session>& session) {
  constexpr int noSlot = -1;
  JpegFrame jpeg;
  const uint32_t frameMs = std::max<uint32_t>(1, session->info.microsecondsPerFrame / 1000);
  int skipped = 0;
  int shownSlot = noSlot;  // Kept so that the picture on the screen can be drawn again in another size.
  const auto decode = [&](int slot) {
    session->applyView();
    const Session::CompressedPicture& picture = session->slots[slot];
    return jpeg.decode(picture.data.get(), picture.length, session->scaler, session->buffers[session->drawing].get());
  };
  const auto redrawIfViewChanged = [&] {
    if (!session->viewChanged) return false;
    session->applyView();
    if (shownSlot != noSlot && decode(shownSlot)) session->publish();
    return true;
  };

  while (jpeg.isReady() && !session->cancelled) {
    redrawIfViewChanged();
    uint8_t slot;
    if (!session->filledSlots.receive(slot, 30)) {
      const bool soundFinished = !session->info.hasAudio || session->sound->isDrained();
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
    const auto dueMs = static_cast<uint32_t>(static_cast<uint64_t>(session->slots[slot].frame) * session->info.microsecondsPerFrame / 1000);
    const auto isStale = [&] { return session->slotGeneration[slot] != session->generation || session->cancelled; };

    const bool late = session->clockMs() > dueMs + frameMs;
    if (isStale() || (late && !session->showNextAtOnce && skipped < longestSkip)) {
      if (!isStale()) {
        ++session->picturesDropped;
        ++skipped;
      }
      session->freeSlots.send(slot);
      continue;
    }
    skipped = 0;
    const int64_t startedUs = uptimeUs();
    bool decoded = decode(slot);
    const auto tookUs = static_cast<uint32_t>(uptimeUs() - startedUs);
    session->averageDecodeUs = session->averageDecodeUs == 0 ? tookUs : (session->averageDecodeUs * 7 + tookUs) / 8;

    // The sound clock stands still when its buffer runs dry, for instance because the sound is shorter than the video
    // or badly interleaved. Showing pictures at their normal pace then lets the reader reach whatever comes next.
    const uint32_t waitingSince = uptimeMs();
    while (!isStale() && !session->showNextAtOnce && session->clockMs() < dueMs) {
      const bool starved = session->info.hasAudio && !session->paused && session->sound->bufferedMs() == 0;
      if (starved && uptimeMs() - waitingSince >= frameMs) break;
      if (redrawIfViewChanged()) decoded = decode(slot);
      sleepMs(std::clamp<uint32_t>(dueMs - session->clockMs(), 1, 10));
    }
    if (decoded && !isStale()) {
      session->showNextAtOnce = false;
      ++session->picturesShown;
      session->publish();
      if (shownSlot != noSlot) session->freeSlots.send(static_cast<uint8_t>(shownSlot));
      shownSlot = slot;
    } else {
      session->freeSlots.send(slot);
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
                if (*prepared) {
                  start(opened);
                } else {
                  lastProblem = opened->problem;
                  current = VideoState::Failed;
                  session.reset();
                  lease.release();
                }
                events.post({EventType::VideoChanged});
              });
  events.post({EventType::VideoChanged});
}

void VideoPlayer::start(const std::shared_ptr<Session>& opened) {
  opened->setSilentClock(0);
  startTask(readerTask, [opened] { readFile(opened); });
  startTask(pictureTask, [opened] { showPictures(opened); });
  if (opened->info.hasAudio) audio.play(AudioChannel::Media, opened->sound);
  current = VideoState::Playing;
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
    if (current == VideoState::Playing && session->info.hasAudio) audio.stop(AudioChannel::Media);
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
  if (session->info.hasAudio) audio.stop(AudioChannel::Media);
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
  if (session->info.hasAudio) audio.play(AudioChannel::Media, session->sound);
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

bool VideoPlayer::canSeek() const { return session && current != VideoState::Opening && session->reader.canSeek(); }

uint32_t VideoPlayer::positionMs() const {
  if (!session || current == VideoState::Opening) return 0;
  const uint32_t target = session->seekTarget;
  return std::min(target != noSeek ? target : session->clockMs(), durationMs());
}

uint32_t VideoPlayer::durationMs() const { return session && current != VideoState::Opening ? session->info.durationMs() : 0; }

AviInfo VideoPlayer::info() const { return session && current != VideoState::Opening ? session->info : AviInfo{}; }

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
