// A named guard, because server and client library each bring their own copy of this file.
#ifndef CYBORG_LINK_PROTOCOL_H
#define CYBORG_LINK_PROTOCOL_H

#include <cstddef>
#include <cstdint>

// The language between Server 5.0 and other Cyborg Gadgets. docs/PROTOCOL.md describes it byte by byte.
// This folder is the same in the server and in the client library; a test compares the two.
namespace cyborg::link {

inline constexpr uint8_t protocolVersion = 1;
inline constexpr uint8_t oldestProtocolVersion = 1;

// Bluetooth identifiers. They continue the series that CyborgOS uses for its own links.
inline constexpr const char* serverServiceUuid = "7c0f5e10-3b1d-4c6e-9a52-c1b06e000100";
inline constexpr const char* infoUuid = "7c0f5e10-3b1d-4c6e-9a52-c1b06e000101";      // Readable by anyone.
inline constexpr const char* requestUuid = "7c0f5e10-3b1d-4c6e-9a52-c1b06e000102";   // Gadget to server.
inline constexpr const char* responseUuid = "7c0f5e10-3b1d-4c6e-9a52-c1b06e000103";  // Server to gadget.
inline constexpr const char* trustUuid = "7c0f5e10-3b1d-4c6e-9a52-c1b06e000104";     // Reading it starts the pairing.
inline constexpr const char* seekingUuid = "7c0f5e10-3b1d-4c6e-9a52-c1b06e000110";   // Advertised by a gadget that looks for a server.
inline constexpr const char* gadgetLinkUuid = "7c0f5e10-3b1d-4c6e-9a52-c1b06e000001";  // Advertised by CyborgOS.

// Every message: header, payload, CRC-32 of both.
inline constexpr size_t headerSize = 10, checksumSize = 4;
inline constexpr size_t longestData = 2048;      // File contents in one message.
inline constexpr size_t longestPayload = 2112;   // Contents and what describes them.
inline constexpr size_t longestMessage = headerSize + longestPayload + checksumSize;
inline constexpr uint8_t requestsInFlight = 3;   // For each gadget. More are refused.

enum class Kind : uint8_t { Request = 1, Response = 2, Event = 3, Cancel = 4 };

enum class Status : uint8_t {
  Ok = 0,
  Progress = 1,  // Not the end: the same request will be answered again.

  UnsupportedVersion = 16,
  UnknownService = 17,
  UnsupportedOperation = 18,
  InvalidRequest = 19,
  DamagedMessage = 20,
  PermissionDenied = 21,
  NotPaired = 22,
  Busy = 23,
  TooLarge = 24,
  Cancelled = 25,
  TimedOut = 26,
  InternalError = 27,

  NotFound = 40,
  AlreadyExists = 41,
  StorageUnavailable = 42,
  StorageFull = 43,
  StorageError = 44,
  InvalidPath = 45,
  InUse = 46,
  NotADirectory = 47,
  IsADirectory = 48,
  NotEmpty = 49,
  InvalidHandle = 50,
  TransferInterrupted = 51,
  ChecksumMismatch = 52,

  TimeInvalid = 60,
  WifiUnavailable = 70,
  FirmwareRejected = 80,
  FirmwareLocked = 81,

  // Found by the client itself, never sent.
  NotConnected = 200,
  LinkLost = 201,
  ServerNotFound = 202,
  PairingFailed = 203,
};

const char* textOf(Status status);

enum class Access : uint8_t { Visitor = 0, Gadget = 1, Owner = 2 };

enum class ServiceId : uint8_t { System = 1, Time = 2, Files = 3, Wifi = 4, Firmware = 5, Settings = 6, Gadgets = 7, Streaming = 8, FirstOfYourOwn = 128 };

namespace op {

enum System : uint8_t { Hello = 1, Services, Describe, Info, Echo, Listen, Discover, Nearby, Restart, Log };
enum Time : uint8_t { GetTime = 1, SetTime, SyncTime };
enum Files : uint8_t {
  List = 1, Stat, Exists, Read, Write, Append, Create, Delete, MakeFolder, RemoveFolder, Rename, Move, Copy, Space,
  Open, Pull, Push, Close, Checksum, Mount
};
enum Wifi : uint8_t { WifiStatus = 1, Networks, SaveNetwork, RemoveNetwork, Scan, Connect, Disconnect };
enum Firmware : uint8_t { FirmwareInfo = 1, Begin, PushFirmware, Finish, Abandon, InstallFile };
enum Settings : uint8_t { ListSettings = 1, GetSetting, SetSetting, ResetSettings };
enum Gadgets : uint8_t { ListGadgets = 1, SetAccess, Forget, OpenPairing, GetCode, SetCode };
enum Streaming : uint8_t { OpenStream = 1, CloseStream, Streams };

}  // namespace op

// Events, numbered for each service.
inline constexpr uint8_t timeChanged = 1, storageChanged = 1, wifiChanged = 1, powerChanged = 1, streamClosed = 1;

// Flags of file requests.
inline constexpr uint8_t overwrites = 1, makesFolders = 2, resumes = 4, isRecursive = 8;
enum class OpenMode : uint8_t { Read = 0, Write = 1, Append = 2 };
enum class CloseAction : uint8_t { Finish = 0, Abandon = 1, KeepForLater = 2 };

enum class EntryType : uint8_t { None = 0, File = 1, Folder = 2 };
enum class TimeState : uint8_t { Unknown = 0, Valid = 1, Uncertain = 2 };
enum class TimeSource : uint8_t { None = 0, Network = 1, Gadget = 2 };
enum class StorageState : uint8_t { Missing = 0, Ready = 1, Unreadable = 2, Failing = 3 };
enum class ChecksumKind : uint8_t { Crc32 = 0, Sha256 = 1 };
enum class StreamNetwork : uint8_t { Own = 0, Shared = 1 };  // One that the server opens, or one that it joins.

inline constexpr uint32_t never = 0xFFFFFFFF;

}  // namespace cyborg::link

#endif  // CYBORG_LINK_PROTOCOL_H
