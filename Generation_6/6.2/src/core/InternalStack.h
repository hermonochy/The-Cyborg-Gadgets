#pragma once

#include <esp_memory_utils.h>

#include <type_traits>

namespace cyborg {

// PSRAM cannot be reached while the internal flash is read or written, so a task whose stack is in PSRAM has to leave
// such work to one whose stack is not.
namespace internalstack {
void begin();  // Early, while memory for that stack is easy to get.
void run(void (*work)(void* argument), void* argument);   // Returns when it is done.
void post(void (*work)(void* argument), void* argument);  // Returns at once.
}  // namespace internalstack

// Exceptions and errno come back from work as if it had run here.
template <typename Work>
void onInternalStack(Work&& work) {
  if (!esp_ptr_external_ram(__builtin_frame_address(0))) return work();
  internalstack::run([](void* argument) { (*static_cast<std::remove_reference_t<Work>*>(argument))(); }, &work);
}

}  // namespace cyborg
