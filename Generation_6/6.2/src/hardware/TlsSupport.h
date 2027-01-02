#pragma once

namespace cyborg::tls {

// A secure connection needs two 16 KB buffers. The library takes them from internal RAM, where such large pieces may
// not be left once Wi-Fi is running. To be called before each connection; only the first call has something to do.
void moveBuffersToLargeMemory();

// The last thing that went wrong while a certificate was checked. Several can be wrong at once; the most telling one comes first.
const char* describeCertificate(int flags);

}  // namespace cyborg::tls
