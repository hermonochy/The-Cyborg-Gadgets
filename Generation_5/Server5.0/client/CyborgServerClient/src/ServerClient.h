#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "ClientLink.h"
#include "link/Message.h"

namespace cyborg {

class RemoteFile;

using link::Status;

// Flags for writing.
struct FileFlags {
  uint8_t bits = 0;
  constexpr FileFlags operator|(FileFlags other) const { return {static_cast<uint8_t>(bits | other.bits)}; }
};
inline constexpr FileFlags overwrite{link::overwrites}, makeFolders{link::makesFolders};

struct ConnectOptions {
  std::string gadgetName = "Gadget";
  std::string gadgetKind = "";
  uint32_t pairingCode = 0;
  uint32_t serverId = 0;
  uint32_t findMs = 25'000;
  bool reconnects = true;  // By itself, when a call finds the connection gone. The server ends unused ones.
};

struct ServerIdentity {
  uint64_t id = 0;
  std::string name;
  link::Access access = link::Access::Visitor;
  link::TimeState timeState = link::TimeState::Unknown;
  bool hasStorage = false, isPairingOpen = false;
};

struct ServerTime {
  int64_t utcUs = 0;  // At the moment of the return, with the delay of the radio taken into account.
  link::TimeState state = link::TimeState::Unknown;
  link::TimeSource source = link::TimeSource::None;
  uint32_t secondsSinceSync = link::never;
  uint32_t errorMs = link::never;   // How far the server may be off.
  uint32_t roundTripUs = 0;         // Half of it at most is added by the radio.
  bool isUsable() const { return state != link::TimeState::Unknown; }
};

struct RemoteEntry {
  std::string name;
  bool isFolder = false, isReadOnly = false, isHidden = false;
  uint32_t size = 0;
  uint32_t modifiedUtc = 0;  // 0 if unknown.
};

struct RemoteSpace {
  link::StorageState state = link::StorageState::Missing;
  uint64_t total = 0, free = 0;
};

struct ServiceSummary {
  uint8_t id = 0, version = 0, operations = 0;
  std::string name;
};

struct ServiceDetails {
  struct Operation {
    uint8_t id;
    link::Access access;
    std::string name;
  };
  uint8_t id = 0, version = 0;
  std::string name, capabilities;
  std::vector<Operation> operations;
};

struct ServerReport {
  std::string name, firmware, network, lastError;
  uint64_t id = 0, storageTotal = 0, storageFree = 0;
  uint32_t uptimeSeconds = 0, crashes = 0, freeMemory = 0, lowestFreeMemory = 0, largestFreeBlock = 0;
  uint32_t lightSleeps = 0, deepSleeps = 0, sleptSeconds = 0;
  int64_t lastSyncUtc = 0;
  uint16_t batteryMillivolts = 0;  // 0 if the server cannot measure it.
  uint8_t protocol = 0, startReason = 0, wifiState = 0, wifiTrouble = 0, connections = 0, powerState = 0;
  link::StorageState storage = link::StorageState::Missing;
  link::TimeState timeState = link::TimeState::Unknown;
};

struct RemoteSetting {
  std::string key, value;
  uint8_t type = 0;  // 0 number, 1 switch, 2 text.
  uint32_t lowest = 0, highest = 0;
};

struct RemoteNetwork {
  std::string name;
  bool hasPassword = false, isHidden = false;
  int8_t priority = 0;
  uint8_t addressRule = 255, lastTrouble = 0, failures = 0;
};

struct VisibleNetwork {
  std::string name;
  int8_t signal = 0;
  uint8_t channel = 0;
  bool isOpen = false, isSaved = false;
};

struct TrustedPeer {
  uint8_t id = 0;
  std::string name, kind;
  link::Access access = link::Access::Gadget;
  uint32_t lastSeenUtc = 0;
  bool isConnected = false, isThisGadget = false;
};

// Where a file can be fetched over Wi-Fi. MediaStream does that, and so does every player that takes an address.
struct StreamAddress {
  uint32_t id = 0;
  link::StreamNetwork network = link::StreamNetwork::Own;
  std::string networkName, password;  // To be joined first. Without a password if the server is a guest itself.
  std::string host, target;
  uint16_t port = 80;
  std::string type;  // Such as "audio/mpeg".
  uint32_t size = 0;
  uint16_t idleSeconds = 0;  // The server closes it when nobody has fetched anything for so long.
  std::string url() const { return "http://" + host + (port == 80 ? "" : ":" + std::to_string(port)) + target; }
};

struct RemoteStream {
  uint32_t id = 0, size = 0;
  std::string path;
  uint64_t sentBytes = 0;
  bool isBeingFetched = false, isOfThisGadget = false;
};

// What a gadget can ask of the server. Every call waits for the answer, and all must come from the same task. Needs
// about 5 KB for itself while connected, and what the link keeps for frames on their way.
class ServerClient {
 public:
  using Progress = std::function<void(uint64_t done, uint64_t total)>;
  using Sink = std::function<bool(const uint8_t* data, size_t length)>;                      // False stops the transfer.
  using Source = std::function<size_t(uint32_t offset, uint8_t* buffer, size_t length)>;     // Less than length only at the end.

  explicit ServerClient(ClientLink& link) : radio(link) {}
  ~ServerClient();

  Status connect(const ConnectOptions& options = {});
  void disconnect();
  void disconnectForNow();  // The next request connects again.
  bool isConnected() const { return isReady && radio.isConnected(); }
  const ServerIdentity& server() const { return identity; }

  // About the last call that failed.
  Status lastStatus() const { return latest; }
  const std::string& lastError() const { return latestText; }

  // ---- Time ----
  Status getTime(ServerTime& time);
  Status setTime(int64_t utcUs);  // Only an owner may.
  Status synchroniseTime();       // Asks the server to go online for it.

  // ---- Files ----
  Status listDirectory(const std::string& path, const std::function<bool(const RemoteEntry&)>& each);
  Status listDirectory(const std::string& path, std::vector<RemoteEntry>& entries);
  // The same by hand: begin with next = 0; it is 0 again after the last page.
  Status listPage(const std::string& path, uint32_t& next, std::vector<RemoteEntry>& page);
  Status stat(const std::string& path, RemoteEntry& entry);
  bool exists(const std::string& path);
  // Part of a file. got is less than length only at its end.
  Status readFile(const std::string& path, uint32_t offset, void* buffer, size_t length, size_t& got);
  Status readFile(const std::string& path, std::string& contents, size_t longest = 16 * 1024);
  Status writeFile(const std::string& path, const void* data, size_t length, FileFlags flags = {});
  Status writeFile(const std::string& path, std::string_view text, FileFlags flags = {}) { return writeFile(path, text.data(), text.size(), flags); }
  Status appendFile(const std::string& path, const void* data, size_t length, FileFlags flags = {});
  Status appendFile(const std::string& path, std::string_view text, FileFlags flags = {}) { return appendFile(path, text.data(), text.size(), flags); }
  Status createFile(const std::string& path, FileFlags flags = {});
  Status deleteFile(const std::string& path);
  Status makeDirectory(const std::string& path, bool withParents = false);
  Status removeDirectory(const std::string& path, bool withContents = false);
  Status rename(const std::string& path, const std::string& newName);
  Status move(const std::string& from, const std::string& to, FileFlags flags = {});
  Status copy(const std::string& from, const std::string& to, FileFlags flags = {}, const Progress& progress = nullptr);
  Status getSpace(RemoteSpace& space);
  Status checksum(const std::string& path, uint32_t& crc32, uint32_t* size = nullptr);
  Status sha256(const std::string& path, std::array<uint8_t, 32>& digest);

  // Whole files of any size, without holding them in memory. Both go on where they were after a lost connection, and
  // compare checksums at the end. mark tells versions of a source apart, so that an interrupted upload is not continued
  // with other contents: the time of its last change will do.
  Status download(const std::string& path, const Sink& sink, const Progress& progress = nullptr, uint32_t offset = 0, bool isChecked = true);
  Status upload(const std::string& path, uint32_t size, const Source& source, FileFlags flags = {}, const Progress& progress = nullptr, uint32_t mark = 0);
  void cancelTransfer() { isCancelled = true; }  // From inside of progress, sink or source.

  // A file to work with piece by piece.
  Status open(const std::string& path, link::OpenMode mode, RemoteFile& file, FileFlags flags = {}, uint32_t size = link::never, uint32_t mark = 0);

  // ---- Sound and video ----
  // Makes the server switch Wi-Fi on for this file. Own: a network that the server opens for the purpose, and whose
  // password comes with the answer. Shared: one of those the server has saved, which the gadget then has to be in, too.
  // The address stays good without Bluetooth.
  Status openStream(const std::string& path, StreamAddress& stream, link::StreamNetwork network = link::StreamNetwork::Own);
  Status closeStream(uint32_t id);  // MediaStream::end() does it over Wi-Fi.
  Status listStreams(std::vector<RemoteStream>& streams);

  // ---- The server itself ----
  Status listServices(std::vector<ServiceSummary>& services);
  Status describeService(uint8_t id, ServiceDetails& details);
  Status getReport(ServerReport& report);
  Status listSettings(std::vector<RemoteSetting>& settings);
  Status getSetting(const std::string& key, RemoteSetting& setting);
  Status changeSetting(const std::string& key, const std::string& value);
  Status listNetworks(std::vector<RemoteNetwork>& networks);
  Status saveNetwork(const std::string& name, const std::string& password, int8_t priority = 0, uint8_t addressRule = 255, bool isHidden = false);
  Status changeNetwork(const std::string& name, int8_t priority, uint8_t addressRule = 255, bool isHidden = false);  // Keeps its password.
  Status removeNetwork(const std::string& name);
  Status scanNetworks(std::vector<VisibleNetwork>& networks);
  Status connectWifi();
  Status listGadgets(std::vector<TrustedPeer>& gadgets);
  Status setAccess(uint8_t gadget, link::Access access);
  Status forgetGadget(uint8_t gadget);
  Status openPairing(uint16_t seconds, uint32_t* code = nullptr);
  Status restartServer();
  // The server restarts by itself when the firmware has arrived in one piece.
  Status updateFirmware(uint32_t size, const std::array<uint8_t, 32>& sha256, const Source& source, const Progress& progress = nullptr);

  // ---- Anything else ----
  // For services of your own. fill writes the request, read takes the answer apart; both may be empty.
  Status call(uint8_t service, uint8_t operation, const std::function<void(link::ByteWriter&)>& fill, const std::function<void(link::ByteReader&)>& read = nullptr,
              const Progress& progress = nullptr);
  // Events of these services are handed over during any call and during poll(). An open ear keeps the connection.
  Status listenTo(const std::vector<uint8_t>& services, std::function<void(uint8_t service, uint8_t event, link::ByteReader& data)> handler);
  void poll(uint32_t longestWaitMs = 0);

  uint32_t answerWithinMs = 8'000;  // Counted anew when the server reports progress.

 private:
  friend class RemoteFile;

  Status ready();
  Status greet();
  Status fail(Status status, std::string_view text = {});
  link::ByteWriter compose();
  Status post(uint8_t service, uint8_t operation, const link::ByteWriter& payload, uint16_t& id);
  Status transmit(size_t length);
  Status await(uint16_t id, link::ByteReader& answer, const Progress& progress = nullptr);
  bool receiveMessage(uint32_t longestWaitMs);
  void cancel(uint16_t id);
  Status simple(uint8_t operation, const std::string& path, uint8_t flags, bool hasFlags);
  Status sendUpload(const std::string& path, uint32_t size, const Source& source, FileFlags flags, const Progress& progress, uint32_t mark);
  void settleFiles(const RemoteFile* except = nullptr);

  ClientLink& radio;
  ConnectOptions options;
  ServerIdentity identity;
  std::unique_ptr<uint8_t[]> outgoing, incoming;
  size_t incomingLength = 0;
  link::FrameCutter cutter;
  link::FrameCollector collector;
  std::function<void(uint8_t, uint8_t, link::ByteReader&)> eventHandler;
  std::vector<uint8_t> listened;
  std::vector<RemoteFile*> files;   // The open ones. They may have answers on their way that others must not take for theirs.
  uint16_t lastId = 0;
  uint8_t window = 1;               // Requests that may be under way together.
  uint32_t linkCount = 0;           // Files opened over an earlier connection are void.
  bool isReady = false, isCancelled = false, hasConnected = false;
  Status latest = Status::Ok;
  std::string latestText;
};

}  // namespace cyborg
