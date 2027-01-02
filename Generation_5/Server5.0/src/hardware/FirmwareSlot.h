#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace cyborg {

// The half of the flash that the running program does not occupy.
class FirmwareSlot {
 public:
  bool begin(uint32_t size);
  bool write(const void* data, size_t length);
  // Checks the image as the chip will see it, and starts it at the next restart.
  bool finish(std::string& problem);
  void abandon();
  bool isOpen() const { return handle != 0; }
  uint32_t capacity() const;

  // A fresh firmware is on trial. Unless it is confirmed, the chip goes back to the one before at the next restart.
  static bool isOnTrial();
  static void confirm();
  static std::string runningSlot();

 private:
  uint32_t handle = 0;
  const void* partition = nullptr;
};

}  // namespace cyborg
