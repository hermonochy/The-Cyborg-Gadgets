#include "TlsSupport.h"

#include <esp_heap_caps.h>
#include <mbedtls/platform.h>
#include <mbedtls/x509.h>

#include <atomic>

namespace cyborg::tls {

void moveBuffersToLargeMemory() {
  static std::atomic<bool> isDone{false};
  if (isDone.exchange(true)) return;
  mbedtls_platform_set_calloc_free([](size_t count, size_t size) { return heap_caps_calloc_prefer(count, size, 2, MALLOC_CAP_SPIRAM, MALLOC_CAP_INTERNAL); },
                                   heap_caps_free);
}

const char* describeCertificate(int flags) {
  if (flags & MBEDTLS_X509_BADCERT_FUTURE) return "The certificate is not valid yet. The watch's date is probably wrong.";
  if (flags & MBEDTLS_X509_BADCERT_EXPIRED) return "The certificate has expired, or the watch's date is wrong.";
  if (flags & MBEDTLS_X509_BADCERT_CN_MISMATCH) return "The certificate belongs to another site.";
  return "The certificate was not signed by an authority the watch knows.";
}

}  // namespace cyborg::tls
