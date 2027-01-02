#pragma once

#include <FS.h>

#include "ServerClient.h"

namespace cyborg {

// The server's SD card as a file system of the Arduino core. Whatever works with SD or LittleFS works with it:
//
//   fs::FS card = cyborg::remoteFileSystem(server);
//   File file = card.open("/Documents/example.txt");
//
// Files are read ("r"), written anew ("w") or continued ("a"). "r+" and "w+" do not exist, nor does seek() while writing.
// close() has no result, so after writing something important ask server.lastStatus().
fs::FS remoteFileSystem(ServerClient& client);

}  // namespace cyborg
