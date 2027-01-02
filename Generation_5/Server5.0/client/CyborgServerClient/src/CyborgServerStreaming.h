#pragma once

// For gadgets that play sound or video from the server while it arrives over Wi-Fi. Apart from CyborgServerClient.h,
// because this brings the Wi-Fi library along.
//
//   cyborg::StreamAddress address;
//   server.openStream("/Music/song.mp3", address);
//   server.disconnectForNow();  // Wi-Fi does the rest, and has the radio to itself.
//
//   cyborg::WifiLink wifi;
//   cyborg::MediaStream song(wifi);
//   song.begin(address);
//   while (!song.isOver()) play(buffer, song.readBytes(buffer, sizeof(buffer)));
//   song.end();
//   wifi.leave();

#include "CyborgServerClient.h"
#include "MediaStream.h"
#include "WifiLink.h"
