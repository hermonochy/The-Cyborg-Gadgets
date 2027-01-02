#pragma once

// Everything a gadget needs to use a Server 5.0. The simplest use:
//
//   cyborg::NimbleLink radio;
//   cyborg::ServerClient server(radio);
//
//   server.connect({.gadgetName = "Watch 5.2", .pairingCode = 123456});
//   server.writeFile("/Logs/data.csv", data, length, cyborg::overwrite | cyborg::makeFolders);
//   server.disconnect();
//
// docs/CLIENT.md of the server's project explains the rest.

#include "NimbleLink.h"
#include "RemoteFile.h"
#include "RemoteFileSystem.h"
#include "ServerClient.h"
