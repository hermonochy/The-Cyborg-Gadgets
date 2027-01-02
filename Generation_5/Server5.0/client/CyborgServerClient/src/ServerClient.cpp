#include "ServerClient.h"

#include <algorithm>
#include <cstring>
#include <new>
#include <utility>

#include "RemoteFile.h"

namespace cyborg {

namespace {

constexpr int mostAttempts = 5;  // For whole files over a bad connection.
constexpr uint32_t frameWaitMs = 100, sendLimitMs = 10'000;
constexpr uint8_t systemService = static_cast<uint8_t>(link::ServiceId::System), timeService = static_cast<uint8_t>(link::ServiceId::Time),
                  fileService = static_cast<uint8_t>(link::ServiceId::Files), wifiService = static_cast<uint8_t>(link::ServiceId::Wifi),
                  firmwareService = static_cast<uint8_t>(link::ServiceId::Firmware), settingsService = static_cast<uint8_t>(link::ServiceId::Settings),
                  gadgetService = static_cast<uint8_t>(link::ServiceId::Gadgets), streamService = static_cast<uint8_t>(link::ServiceId::Streaming);

bool isLinkTrouble(Status status) { return status == Status::LinkLost || status == Status::NotConnected || status == Status::TimedOut || status == Status::ServerNotFound; }

RemoteEntry readEntry(link::ByteReader& in, bool hasName) {
  RemoteEntry entry;
  entry.isFolder = in.u8() == static_cast<uint8_t>(link::EntryType::Folder);
  const uint8_t attributes = in.u8();
  entry.isReadOnly = attributes & 1;
  entry.isHidden = attributes & 2;
  entry.size = in.u32();
  entry.modifiedUtc = in.u32();
  if (hasName) entry.name = in.text();
  return entry;
}

}  // namespace

ServerClient::~ServerClient() {
  for (RemoteFile* file : files) file->client = nullptr;
}

// ---- Connection ----

Status ServerClient::fail(Status status, std::string_view text) {
  latest = status;
  latestText = text.empty() ? std::string_view(link::textOf(status)) : text;
  return status;
}

Status ServerClient::connect(const ConnectOptions& wanted) {
  options = wanted;
  isReady = false;
  if (!outgoing) outgoing.reset(new (std::nothrow) uint8_t[link::longestMessage]);
  if (!incoming) incoming.reset(new (std::nothrow) uint8_t[link::longestMessage]);
  if (!outgoing || !incoming) return fail(Status::Busy, "Out of memory");
  const Status status = radio.connect({options.pairingCode, options.serverId, options.findMs});
  if (status != Status::Ok) return fail(status);
  ++linkCount;
  cutter = link::FrameCutter();
  collector = link::FrameCollector();
  collector.provide(incoming.get(), link::longestMessage);
  const Status greeted = greet();
  if (greeted != Status::Ok) {
    radio.disconnect();
    return greeted;
  }
  isReady = hasConnected = true;
  if (!listened.empty()) {
    const std::vector<uint8_t> services = listened;
    call(systemService, link::op::Listen, [&](link::ByteWriter& out) { out.u8(static_cast<uint8_t>(services.size())).bytes(services.data(), services.size()); });
  }
  return Status::Ok;
}

void ServerClient::disconnect() {
  isReady = false;
  hasConnected = false;
  radio.disconnect();
}

void ServerClient::disconnectForNow() {
  isReady = false;
  radio.disconnect();
}

Status ServerClient::greet() {
  window = 1;
  uint16_t id = 0;
  link::ByteWriter out = compose();
  out.u8(link::oldestProtocolVersion).u8(link::protocolVersion).text(options.gadgetName).text(options.gadgetKind);
  if (const Status status = post(systemService, link::op::Hello, out, id); status != Status::Ok) return status;
  link::ByteReader in;
  if (const Status status = await(id, in); status != Status::Ok) return status;
  in.u8();  // The version. There is only one so far.
  in.u16();
  window = std::clamp<uint8_t>(in.u8(), 1, link::requestsInFlight);
  identity.access = static_cast<link::Access>(in.u8());
  identity.id = in.u64();
  identity.name = in.text();
  identity.timeState = static_cast<link::TimeState>(in.u8());
  const uint8_t flags = in.u8();
  identity.isPairingOpen = flags & 1;
  identity.hasStorage = flags & 4;
  return in.ok() ? Status::Ok : fail(Status::DamagedMessage);
}

Status ServerClient::ready() {
  isCancelled = false;
  if (isConnected()) return Status::Ok;
  isReady = false;
  if (!hasConnected || !options.reconnects) return fail(Status::NotConnected);
  const ConnectOptions again = options;
  return connect(again);
}

// ---- Messages ----

link::ByteWriter ServerClient::compose() { return {outgoing.get() + link::headerSize, link::longestPayload}; }

Status ServerClient::post(uint8_t service, uint8_t operation, const link::ByteWriter& payload, uint16_t& id) {
  if (!payload.ok()) return fail(Status::TooLarge);
  if (++lastId == 0) lastId = 1;
  link::Header header;
  header.id = id = lastId;
  header.service = service;
  header.operation = operation;
  header.length = static_cast<uint16_t>(payload.size());
  return transmit(link::sealMessage(outgoing.get(), header));
}

Status ServerClient::transmit(size_t length) {
  uint8_t frame[512];
  const uint32_t startedAt = radio.nowMs();
  for (size_t offset = 0; offset < length;) {
    if (!radio.isConnected()) return isReady = false, fail(Status::LinkLost);
    const size_t longest = std::min<size_t>(radio.longestFrame(), sizeof(frame));
    const size_t size = cutter.next(outgoing.get(), length, offset, frame, longest);
    while (!radio.send(frame, size)) {
      if (!radio.isConnected() || radio.nowMs() - startedAt > sendLimitMs) return isReady = false, fail(Status::LinkLost);
      radio.receive(nullptr, 0, 3);  // Only waits.
    }
  }
  return Status::Ok;
}

bool ServerClient::receiveMessage(uint32_t longestWaitMs) {
  uint8_t frame[512];
  const uint32_t startedAt = radio.nowMs();
  while (true) {
    const uint32_t waited = radio.nowMs() - startedAt;
    const size_t length = radio.receive(frame, sizeof(frame), waited < longestWaitMs ? longestWaitMs - waited : 0);
    if (length == 0) {
      if (radio.nowMs() - startedAt >= longestWaitMs || !radio.isConnected()) return false;
      continue;
    }
    const auto result = collector.add(frame, length);
    if (result == link::FrameCollector::Result::NeedsMore) continue;
    incomingLength = collector.size();
    collector.restart();
    if (result == link::FrameCollector::Result::Complete && link::isIntact(incoming.get(), incomingLength)) return true;
    radio.disconnect();  // Something is missing, and only a new beginning can tell what.
    return false;
  }
}

Status ServerClient::await(uint16_t id, link::ByteReader& answer, const Progress& progress) {
  uint32_t since = radio.nowMs();
  bool hasCancelled = false;
  while (true) {
    if (!receiveMessage(frameWaitMs)) {
      if (!radio.isConnected()) return isReady = false, fail(Status::LinkLost);
      if (radio.nowMs() - since < answerWithinMs) continue;
      cancel(id);
      return fail(Status::TimedOut);
    }
    const link::Header header = link::readHeader(incoming.get());
    link::ByteReader payload(incoming.get() + link::headerSize, header.length);
    if (header.kind == link::Kind::Event) {
      if (eventHandler) eventHandler(header.service, header.operation, payload);
      continue;
    }
    if (header.kind != link::Kind::Response || header.id != id) continue;  // To a request that was given up.
    if (header.status == Status::Progress) {
      since = radio.nowMs();
      const uint64_t done = payload.u64(), total = payload.u64();
      if (progress) progress(done, total);
      if (isCancelled && !std::exchange(hasCancelled, true)) cancel(id);
      continue;
    }
    if (header.status != Status::Ok) return fail(header.status, payload.text());
    answer = payload;
    return Status::Ok;
  }
}

void ServerClient::cancel(uint16_t id) {
  link::Header header;
  header.kind = link::Kind::Cancel;
  header.id = id;
  transmit(link::sealMessage(outgoing.get(), header));
}

void ServerClient::settleFiles(const RemoteFile* except) {
  for (size_t index = 0; index < files.size(); ++index) {
    if (files[index] != except) files[index]->settle();
  }
}

Status ServerClient::call(uint8_t service, uint8_t operation, const std::function<void(link::ByteWriter&)>& fill, const std::function<void(link::ByteReader&)>& read, const Progress& progress) {
  if (const Status status = ready(); status != Status::Ok) return status;
  settleFiles();
  link::ByteWriter out = compose();
  if (fill) fill(out);
  link::ByteReader in;
  Status status = Status::Busy;
  // A request that arrived damaged or was turned away has not been carried out.
  for (int attempt = 0; attempt < 4 && (status == Status::Busy || status == Status::DamagedMessage); ++attempt) {
    if (attempt > 0) radio.receive(nullptr, 0, 50U << attempt);
    uint16_t id = 0;
    if (status = post(service, operation, out, id); status == Status::Ok) status = await(id, in, progress);
  }
  if (status != Status::Ok) return status;
  if (!read) return Status::Ok;
  read(in);
  return in.ok() ? Status::Ok : fail(Status::DamagedMessage, "The answer is shorter than expected");
}

Status ServerClient::listenTo(const std::vector<uint8_t>& services, std::function<void(uint8_t, uint8_t, link::ByteReader&)> handler) {
  eventHandler = std::move(handler);
  listened = services;
  return call(systemService, link::op::Listen, [&](link::ByteWriter& out) { out.u8(static_cast<uint8_t>(services.size())).bytes(services.data(), services.size()); });
}

void ServerClient::poll(uint32_t longestWaitMs) {
  if (!isConnected()) return;
  settleFiles();
  while (receiveMessage(longestWaitMs)) {
    const link::Header header = link::readHeader(incoming.get());
    link::ByteReader payload(incoming.get() + link::headerSize, header.length);
    if (header.kind == link::Kind::Event && eventHandler) eventHandler(header.service, header.operation, payload);
    longestWaitMs = 0;
  }
}

// ---- Time ----

Status ServerClient::getTime(ServerTime& time) {
  time = ServerTime();
  uint64_t sentAt = 0;
  int64_t serverUs = 0;
  const Status status = call(
      timeService, link::op::GetTime,
      [&](link::ByteWriter& out) {
        sentAt = radio.nowUs();
        out.u64(sentAt);
      },
      [&](link::ByteReader& in) {
        time.roundTripUs = static_cast<uint32_t>(radio.nowUs() - sentAt);
        in.u64();
        serverUs = in.i64();
        time.state = static_cast<link::TimeState>(in.u8());
        time.source = static_cast<link::TimeSource>(in.u8());
        time.secondsSinceSync = in.u32();
        time.errorMs = in.u32();
      });
  if (status != Status::Ok) return status;
  if (!time.isUsable()) return fail(Status::TimeInvalid);
  time.utcUs = serverUs + time.roundTripUs / 2;  // Both ways take about as long.
  return Status::Ok;
}

Status ServerClient::setTime(int64_t utcUs) {
  return call(timeService, link::op::SetTime, [&](link::ByteWriter& out) { out.i64(utcUs); });
}

Status ServerClient::synchroniseTime() { return call(timeService, link::op::SyncTime, nullptr); }

// ---- Files ----

Status ServerClient::listPage(const std::string& path, uint32_t& next, std::vector<RemoteEntry>& page) {
  page.clear();
  return call(fileService, link::op::List, [&](link::ByteWriter& out) { out.text(path).u32(next).u8(16); }, [&](link::ByteReader& in) {
    next = in.u32();
    for (uint8_t left = in.u8(); left > 0 && in.ok(); --left) page.push_back(readEntry(in, true));
  });
}

Status ServerClient::listDirectory(const std::string& path, const std::function<bool(const RemoteEntry&)>& each) {
  uint32_t next = 0;
  do {
    std::vector<RemoteEntry> page;
    if (const Status status = listPage(path, next, page); status != Status::Ok) return status;
    for (const RemoteEntry& entry : page) {
      if (!each(entry)) return Status::Ok;
    }
  } while (next != 0);
  return Status::Ok;
}

Status ServerClient::listDirectory(const std::string& path, std::vector<RemoteEntry>& entries) {
  entries.clear();
  return listDirectory(path, [&](const RemoteEntry& entry) {
    entries.push_back(entry);
    return true;
  });
}

Status ServerClient::stat(const std::string& path, RemoteEntry& entry) {
  return call(fileService, link::op::Stat, [&](link::ByteWriter& out) { out.text(path); }, [&](link::ByteReader& in) {
    entry = readEntry(in, false);
    entry.name = path.substr(path.rfind('/') + 1);
  });
}

bool ServerClient::exists(const std::string& path) {
  uint8_t type = 0;
  return call(fileService, link::op::Exists, [&](link::ByteWriter& out) { out.text(path); }, [&](link::ByteReader& in) { type = in.u8(); }) == Status::Ok && type != 0;
}

Status ServerClient::readFile(const std::string& path, uint32_t offset, void* buffer, size_t length, size_t& got) {
  got = 0;
  if (length > link::longestData) {
    RemoteFile file;
    if (const Status status = open(path, link::OpenMode::Read, file); status != Status::Ok) return status;
    file.seek(offset);
    got = file.read(buffer, length);
    const Status status = file.status();
    file.close();
    return status == Status::Ok ? status : fail(status);
  }
  return call(fileService, link::op::Read, [&](link::ByteWriter& out) { out.text(path).u32(offset).u16(static_cast<uint16_t>(length)); }, [&](link::ByteReader& in) {
    in.u32();  // The size of the whole file.
    got = std::min(in.remaining(), length);
    if (const uint8_t* data = in.take(got)) std::memcpy(buffer, data, got);
  });
}

Status ServerClient::readFile(const std::string& path, std::string& contents, size_t longest) {
  contents.clear();
  RemoteFile file;
  if (const Status status = open(path, link::OpenMode::Read, file); status != Status::Ok) return status;
  if (file.size() > longest) return fail(Status::TooLarge);
  contents.resize(file.size());
  contents.resize(file.read(contents.data(), contents.size()));
  const Status status = file.status();
  file.close();
  return status == Status::Ok ? status : fail(status);
}

Status ServerClient::writeFile(const std::string& path, const void* data, size_t length, FileFlags flags) {
  const uint8_t* bytes = static_cast<const uint8_t*>(data);
  if (length <= link::longestPayload - 260) {
    return call(fileService, link::op::Write, [&](link::ByteWriter& out) { out.text(path).u8(flags.bits).bytes(data, length); });
  }
  return upload(path, static_cast<uint32_t>(length), [&](uint32_t offset, uint8_t* buffer, size_t room) {
    const size_t part = std::min<size_t>(room, length - offset);
    std::memcpy(buffer, bytes + offset, part);
    return part;
  }, flags, nullptr, link::crc32(data, length));
}

Status ServerClient::appendFile(const std::string& path, const void* data, size_t length, FileFlags flags) {
  const uint8_t* bytes = static_cast<const uint8_t*>(data);
  do {
    const size_t part = std::min<size_t>(length, link::longestPayload - 260);
    const Status status = call(fileService, link::op::Append, [&](link::ByteWriter& out) { out.text(path).u8(flags.bits).bytes(bytes, part); });
    if (status != Status::Ok) return status;
    bytes += part;
    length -= part;
  } while (length > 0);
  return Status::Ok;
}

Status ServerClient::simple(uint8_t operation, const std::string& path, uint8_t flags, bool hasFlags) {
  return call(fileService, operation, [&](link::ByteWriter& out) {
    out.text(path);
    if (hasFlags) out.u8(flags);
  });
}

Status ServerClient::createFile(const std::string& path, FileFlags flags) { return simple(link::op::Create, path, flags.bits, true); }
Status ServerClient::deleteFile(const std::string& path) { return simple(link::op::Delete, path, 0, false); }
Status ServerClient::makeDirectory(const std::string& path, bool withParents) { return simple(link::op::MakeFolder, path, withParents ? link::makesFolders : 0, true); }
Status ServerClient::removeDirectory(const std::string& path, bool withContents) { return simple(link::op::RemoveFolder, path, withContents ? link::isRecursive : 0, true); }

Status ServerClient::rename(const std::string& path, const std::string& newName) {
  return call(fileService, link::op::Rename, [&](link::ByteWriter& out) { out.text(path).text(newName); });
}

Status ServerClient::move(const std::string& from, const std::string& to, FileFlags flags) {
  return call(fileService, link::op::Move, [&](link::ByteWriter& out) { out.text(from).text(to).u8(flags.bits); });
}

Status ServerClient::copy(const std::string& from, const std::string& to, FileFlags flags, const Progress& progress) {
  return call(fileService, link::op::Copy, [&](link::ByteWriter& out) { out.text(from).text(to).u8(flags.bits); }, nullptr, progress);
}

Status ServerClient::getSpace(RemoteSpace& space) {
  return call(fileService, link::op::Space, nullptr, [&](link::ByteReader& in) {
    space.state = static_cast<link::StorageState>(in.u8());
    space.total = in.u64();
    space.free = in.u64();
  });
}

Status ServerClient::checksum(const std::string& path, uint32_t& crc32, uint32_t* size) {
  return call(fileService, link::op::Checksum, [&](link::ByteWriter& out) { out.text(path).u8(static_cast<uint8_t>(link::ChecksumKind::Crc32)); }, [&](link::ByteReader& in) {
    const uint32_t length = in.u32();
    if (size) *size = length;
    crc32 = in.u32();
  });
}

Status ServerClient::sha256(const std::string& path, std::array<uint8_t, 32>& digest) {
  return call(fileService, link::op::Checksum, [&](link::ByteWriter& out) { out.text(path).u8(static_cast<uint8_t>(link::ChecksumKind::Sha256)); }, [&](link::ByteReader& in) {
    in.u32();
    if (const uint8_t* bytes = in.take(digest.size())) std::copy_n(bytes, digest.size(), digest.begin());
  });
}

Status ServerClient::open(const std::string& path, link::OpenMode mode, RemoteFile& file, FileFlags flags, uint32_t size, uint32_t mark) {
  file.abandon();
  std::unique_ptr<uint8_t[]> buffer(new (std::nothrow) uint8_t[link::longestData]);
  if (!buffer) return fail(Status::Busy, "Out of memory");
  const Status status = call(fileService, link::op::Open, [&](link::ByteWriter& out) { out.text(path).u8(static_cast<uint8_t>(mode)).u8(flags.bits).u32(size).u32(mark); }, [&](link::ByteReader& in) {
    file.handle = in.u8();
    file.at = in.u32();
    file.length = in.u32();
    file.modified = in.u32();
  });
  if (status != Status::Ok) return status;
  file.client = this;
  file.linkNumber = linkCount;
  file.mode = mode;
  file.buffer = std::move(buffer);
  file.bufferOffset = file.requested = file.sent = file.at;
  file.bufferSize = 0;
  file.crc = 0;
  file.trouble = Status::Ok;
  files.push_back(&file);
  return Status::Ok;
}

// ---- Whole files ----

Status ServerClient::download(const std::string& path, const Sink& sink, const Progress& progress, uint32_t offset, bool isChecked) {
  uint32_t position = offset, crc = 0, size = 0, modified = 0;
  Status status = Status::Ok;
  bool isKnown = false, isCurrent = true;
  for (int attempt = 0; attempt < mostAttempts; ++attempt) {
    RemoteFile file;
    status = open(path, link::OpenMode::Read, file);
    if (isLinkTrouble(status) && hasConnected) continue;
    if (status != Status::Ok) return status;
    if (isKnown && (file.size() != size || file.modifiedUtc() != modified)) return file.close(), fail(Status::TransferInterrupted, "The file has changed meanwhile");
    size = file.size();
    modified = file.modifiedUtc();
    isKnown = true;
    file.seek(position);
    uint8_t piece[256];
    while (size_t got = file.read(piece, sizeof(piece))) {
      crc = link::crc32(piece, got, crc);
      position += static_cast<uint32_t>(got);
      isCurrent = sink(piece, got) && !isCancelled;
      if (progress) progress(position, size);
      if (!isCurrent || isCancelled) return file.close(), fail(Status::Cancelled);
    }
    status = file.status();
    file.close();
    if (status == Status::Ok) break;
    if (status != Status::Busy && !isLinkTrouble(status)) return fail(status);
  }
  if (status != Status::Ok) return status;
  if (!isChecked || offset != 0) return Status::Ok;
  uint32_t expected = 0;
  status = checksum(path, expected);
  if (status != Status::Ok) return status;
  return expected == crc ? Status::Ok : fail(Status::ChecksumMismatch);
}

Status ServerClient::sendUpload(const std::string& path, uint32_t size, const Source& source, FileFlags flags, const Progress& progress, uint32_t mark) {
  RemoteFile file;
  if (const Status status = open(path, link::OpenMode::Write, file, flags | FileFlags{link::resumes}, size, mark); status != Status::Ok) return status;
  // The server has the beginning already. The checksum still has to cover it.
  uint8_t* buffer = file.buffer.get();
  uint32_t crc = 0;
  for (uint32_t offset = 0; offset < file.position();) {
    const size_t got = source(offset, buffer, std::min<size_t>(link::longestData, file.position() - offset));
    if (got == 0) return file.abandon(), fail(Status::Cancelled, "The source has ended early");
    crc = link::crc32(buffer, got, crc);
    offset += static_cast<uint32_t>(got);
  }
  file.continueWith(crc);
  while (file.position() < size) {
    const size_t got = source(file.position(), buffer, std::min<size_t>(link::longestData, size - file.position()));
    if (got == 0 || isCancelled) return file.abandon(), fail(Status::Cancelled, got == 0 ? "The source has ended early" : "");
    file.crc = link::crc32(buffer, got, file.crc);
    file.bufferSize = got;
    file.at += static_cast<uint32_t>(got);
    if (!file.sendBuffer()) {
      const Status status = file.status();
      if (isLinkTrouble(status)) return status;
      if (status == Status::Busy) return file.keepForLater(), fail(status);
      file.abandon();
      return fail(status);
    }
    if (progress) progress(file.position(), size);
  }
  if (isCancelled) return file.abandon(), fail(Status::Cancelled);
  return file.close(progress);
}

Status ServerClient::upload(const std::string& path, uint32_t size, const Source& source, FileFlags flags, const Progress& progress, uint32_t mark) {
  Status status = Status::Ok;
  bool wasDamaged = false;
  for (int attempt = 0; attempt < mostAttempts; ++attempt) {
    status = sendUpload(path, size, source, flags, progress, mark);
    if (status == Status::ChecksumMismatch && !std::exchange(wasDamaged, true)) continue;  // From the beginning.
    // After a lost connection the server may still be tidying up behind the old one.
    if ((status == Status::InUse && attempt > 0) || status == Status::Busy) {
      radio.receive(nullptr, 0, 500);
      continue;
    }
    if (!isLinkTrouble(status) || !hasConnected || !options.reconnects) return status;
    // The file may have been completed just before the connection broke.
  }
  return status;
}

// ---- Sound and video ----

Status ServerClient::openStream(const std::string& path, StreamAddress& stream, link::StreamNetwork network) {
  stream = StreamAddress();
  return call(streamService, link::op::OpenStream, [&](link::ByteWriter& out) { out.text(path).u8(static_cast<uint8_t>(network)); }, [&](link::ByteReader& in) {
    stream.id = in.u32();
    stream.network = static_cast<link::StreamNetwork>(in.u8());
    stream.networkName = in.text();
    stream.password = in.text();
    stream.host = in.text();
    stream.port = in.u16();
    stream.target = in.text();
    stream.type = in.text();
    stream.size = in.u32();
    stream.idleSeconds = in.u16();
  });
}

Status ServerClient::closeStream(uint32_t id) {
  return call(streamService, link::op::CloseStream, [&](link::ByteWriter& out) { out.u32(id); });
}

Status ServerClient::listStreams(std::vector<RemoteStream>& streams) {
  streams.clear();
  return call(streamService, link::op::Streams, nullptr, [&](link::ByteReader& in) {
    in.u8();    // Which kind of network it is,
    in.text();  // and its name.
    for (uint8_t left = in.u8(); left > 0 && in.ok(); --left) {
      RemoteStream item;
      item.id = in.u32();
      item.path = in.text();
      item.size = in.u32();
      item.sentBytes = in.u64();
      item.isBeingFetched = in.u8() != 0;
      item.isOfThisGadget = in.u8() != 0;
      streams.push_back(std::move(item));
    }
  });
}

// ---- The server itself ----

Status ServerClient::listServices(std::vector<ServiceSummary>& services) {
  services.clear();
  return call(systemService, link::op::Services, nullptr, [&](link::ByteReader& in) {
    for (uint8_t left = in.u8(); left > 0 && in.ok(); --left) {
      ServiceSummary item;
      item.id = in.u8();
      item.version = in.u8();
      item.operations = in.u8();
      item.name = in.text();
      services.push_back(std::move(item));
    }
  });
}

Status ServerClient::describeService(uint8_t id, ServiceDetails& details) {
  return call(systemService, link::op::Describe, [&](link::ByteWriter& out) { out.u8(id); }, [&](link::ByteReader& in) {
    details = ServiceDetails();
    details.id = in.u8();
    details.version = in.u8();
    details.name = in.text();
    details.capabilities = in.text();
    for (uint8_t left = in.u8(); left > 0 && in.ok(); --left) {
      ServiceDetails::Operation item{in.u8(), static_cast<link::Access>(in.u8()), ""};
      item.name = in.text();
      details.operations.push_back(std::move(item));
    }
  });
}

Status ServerClient::getReport(ServerReport& report) {
  return call(systemService, link::op::Info, nullptr, [&](link::ByteReader& in) {
    report.name = in.text();
    report.firmware = in.text();
    report.protocol = in.u8();
    report.id = in.u64();
    report.uptimeSeconds = in.u32();
    report.startReason = in.u8();
    report.crashes = in.u32();
    report.freeMemory = in.u32();
    report.lowestFreeMemory = in.u32();
    report.largestFreeBlock = in.u32();
    report.storage = static_cast<link::StorageState>(in.u8());
    report.storageTotal = in.u64();
    report.storageFree = in.u64();
    report.wifiState = in.u8();
    report.wifiTrouble = in.u8();
    report.network = in.text();
    report.connections = in.u8();
    report.powerState = in.u8();
    report.timeState = static_cast<link::TimeState>(in.u8());
    report.lastSyncUtc = in.i64();
    report.batteryMillivolts = in.u16();
    report.lightSleeps = in.u32();
    report.deepSleeps = in.u32();
    report.sleptSeconds = in.u32();
    report.lastError = in.text();
  });
}

Status ServerClient::listSettings(std::vector<RemoteSetting>& settings) {
  settings.clear();
  uint8_t next = 0;
  do {
    const Status status = call(settingsService, link::op::ListSettings, [&](link::ByteWriter& out) { out.u8(next); }, [&](link::ByteReader& in) {
      next = in.u8();
      for (uint8_t left = in.u8(); left > 0 && in.ok(); --left) {
        RemoteSetting item;
        item.key = in.text();
        item.type = in.u8();
        item.value = in.text();
        item.lowest = in.u32();
        item.highest = in.u32();
        settings.push_back(std::move(item));
      }
    });
    if (status != Status::Ok) return status;
  } while (next != 0);
  return Status::Ok;
}

Status ServerClient::getSetting(const std::string& key, RemoteSetting& setting) {
  return call(settingsService, link::op::GetSetting, [&](link::ByteWriter& out) { out.text(key); }, [&](link::ByteReader& in) {
    setting.key = in.text();
    setting.type = in.u8();
    setting.value = in.text();
    setting.lowest = in.u32();
    setting.highest = in.u32();
  });
}

Status ServerClient::changeSetting(const std::string& key, const std::string& value) {
  return call(settingsService, link::op::SetSetting, [&](link::ByteWriter& out) { out.text(key).text(value); });
}

Status ServerClient::listNetworks(std::vector<RemoteNetwork>& networks) {
  networks.clear();
  return call(wifiService, link::op::Networks, nullptr, [&](link::ByteReader& in) {
    for (uint8_t left = in.u8(); left > 0 && in.ok(); --left) {
      RemoteNetwork item;
      item.name = in.text();
      item.hasPassword = in.u8() != 0;
      item.priority = in.i8();
      item.addressRule = in.u8();
      item.isHidden = in.u8() != 0;
      item.lastTrouble = in.u8();
      item.failures = in.u8();
      networks.push_back(std::move(item));
    }
  });
}

Status ServerClient::saveNetwork(const std::string& name, const std::string& password, int8_t priority, uint8_t addressRule, bool isHidden) {
  return call(wifiService, link::op::SaveNetwork, [&](link::ByteWriter& out) { out.text(name).u8(1).text(password).i8(priority).u8(addressRule).u8(isHidden); });
}

Status ServerClient::changeNetwork(const std::string& name, int8_t priority, uint8_t addressRule, bool isHidden) {
  return call(wifiService, link::op::SaveNetwork, [&](link::ByteWriter& out) { out.text(name).u8(0).text("").i8(priority).u8(addressRule).u8(isHidden); });
}

Status ServerClient::removeNetwork(const std::string& name) {
  return call(wifiService, link::op::RemoveNetwork, [&](link::ByteWriter& out) { out.text(name); });
}

Status ServerClient::scanNetworks(std::vector<VisibleNetwork>& networks) {
  networks.clear();
  const uint32_t usual = std::exchange(answerWithinMs, 15'000);  // Listening on all channels takes its time.
  const Status status = call(wifiService, link::op::Scan, nullptr, [&](link::ByteReader& in) {
    for (uint8_t left = in.u8(); left > 0 && in.ok(); --left) {
      VisibleNetwork item;
      item.name = in.text();
      item.signal = in.i8();
      item.channel = in.u8();
      item.isOpen = in.u8() != 0;
      item.isSaved = in.u8() != 0;
      networks.push_back(std::move(item));
    }
  });
  answerWithinMs = usual;
  return status;
}

Status ServerClient::connectWifi() { return call(wifiService, link::op::Connect, nullptr); }

Status ServerClient::listGadgets(std::vector<TrustedPeer>& gadgets) {
  gadgets.clear();
  return call(gadgetService, link::op::ListGadgets, nullptr, [&](link::ByteReader& in) {
    for (uint8_t left = in.u8(); left > 0 && in.ok(); --left) {
      TrustedPeer item;
      item.id = in.u8();
      item.name = in.text();
      item.kind = in.text();
      item.access = static_cast<link::Access>(in.u8());
      item.lastSeenUtc = in.u32();
      item.isConnected = in.u8() != 0;
      item.isThisGadget = in.u8() != 0;
      gadgets.push_back(std::move(item));
    }
  });
}

Status ServerClient::setAccess(uint8_t gadget, link::Access access) {
  return call(gadgetService, link::op::SetAccess, [&](link::ByteWriter& out) { out.u8(gadget).u8(static_cast<uint8_t>(access)); });
}

Status ServerClient::forgetGadget(uint8_t gadget) {
  return call(gadgetService, link::op::Forget, [&](link::ByteWriter& out) { out.u8(gadget); });
}

Status ServerClient::openPairing(uint16_t seconds, uint32_t* code) {
  return call(gadgetService, link::op::OpenPairing, [&](link::ByteWriter& out) { out.u16(seconds); }, [&](link::ByteReader& in) {
    const uint32_t value = in.u32();
    if (code) *code = value;
  });
}

Status ServerClient::restartServer() { return call(systemService, link::op::Restart, nullptr); }

Status ServerClient::updateFirmware(uint32_t size, const std::array<uint8_t, 32>& sha256, const Source& source, const Progress& progress) {
  Status status = Status::Ok;
  for (int attempt = 0; attempt < mostAttempts; ++attempt) {
    uint32_t position = 0;
    status = call(firmwareService, link::op::Begin, [&](link::ByteWriter& out) { out.u32(size).bytes(sha256.data(), sha256.size()); }, [&](link::ByteReader& in) { position = in.u32(); });
    std::vector<uint16_t> underWay;
    link::ByteReader in;
    while (status == Status::Ok && (position < size || !underWay.empty())) {
      if (position == size || underWay.size() >= window) {
        status = await(underWay.front(), in);
        underWay.erase(underWay.begin());
        if (progress && status == Status::Ok) progress(in.u32(), size);
        if (isCancelled) return call(firmwareService, link::op::Abandon, nullptr), fail(Status::Cancelled);
        continue;
      }
      link::ByteWriter out = compose();
      out.u32(position);
      const size_t got = source(position, out.position(), std::min<size_t>(link::longestData, size - position));
      if (got == 0) return call(firmwareService, link::op::Abandon, nullptr), fail(Status::Cancelled, "The source has ended early");
      out.advance(got);
      position += static_cast<uint32_t>(got);
      uint16_t id = 0;
      status = post(firmwareService, link::op::PushFirmware, out, id);
      underWay.push_back(id);
    }
    if (status == Status::Ok) return call(firmwareService, link::op::Finish, nullptr);
    if (!isLinkTrouble(status) || !hasConnected || !options.reconnects) return status;
  }
  return status;
}

}  // namespace cyborg
