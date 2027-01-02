#include "Protocol.h"

namespace cyborg::link {

const char* textOf(Status status) {
  switch (status) {
    case Status::Ok: return "Done";
    case Status::Progress: return "In progress";
    case Status::UnsupportedVersion: return "No common protocol version";
    case Status::UnknownService: return "No such service";
    case Status::UnsupportedOperation: return "The service has no such operation";
    case Status::InvalidRequest: return "The request makes no sense";
    case Status::DamagedMessage: return "The message arrived damaged";
    case Status::PermissionDenied: return "Not allowed";
    case Status::NotPaired: return "Pair with the server first";
    case Status::Busy: return "The server is busy";
    case Status::TooLarge: return "Too large";
    case Status::Cancelled: return "Cancelled";
    case Status::TimedOut: return "No answer in time";
    case Status::InternalError: return "The server failed";
    case Status::NotFound: return "Not found";
    case Status::AlreadyExists: return "Exists already";
    case Status::StorageUnavailable: return "No SD card";
    case Status::StorageFull: return "The SD card is full";
    case Status::StorageError: return "The SD card failed";
    case Status::InvalidPath: return "Not a valid path";
    case Status::InUse: return "In use by another transfer";
    case Status::NotADirectory: return "Not a folder";
    case Status::IsADirectory: return "Is a folder";
    case Status::NotEmpty: return "The folder is not empty";
    case Status::InvalidHandle: return "The file is not open";
    case Status::TransferInterrupted: return "The transfer was interrupted";
    case Status::ChecksumMismatch: return "The contents arrived damaged";
    case Status::TimeInvalid: return "The server does not know the time";
    case Status::WifiUnavailable: return "Wi-Fi is not available";
    case Status::FirmwareRejected: return "Not a usable firmware";
    case Status::FirmwareLocked: return "Updates are locked";
    case Status::NotConnected: return "Not connected";
    case Status::LinkLost: return "The connection was lost";
    case Status::ServerNotFound: return "No server in reach";
    case Status::PairingFailed: return "Pairing failed";
  }
  return "Unknown answer";
}

}  // namespace cyborg::link
