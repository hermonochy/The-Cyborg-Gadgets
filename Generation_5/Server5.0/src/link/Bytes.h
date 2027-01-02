// A named guard, because server and client library each bring their own copy of this file.
#ifndef CYBORG_LINK_BYTES_H
#define CYBORG_LINK_BYTES_H

#include <cstdint>
#include <cstring>
#include <string_view>

namespace cyborg::link {

// Reads the fields of a message, lowest byte first. Reading past the end gives zeros and makes ok() false, so that a
// handler can read everything and check once.
class ByteReader {
 public:
  ByteReader() = default;
  ByteReader(const uint8_t* bytes, size_t length) : at(bytes), left(length) {}

  bool ok() const { return isComplete; }
  size_t remaining() const { return left; }
  const uint8_t* position() const { return at; }

  uint8_t u8() { return static_cast<uint8_t>(number(1)); }
  uint16_t u16() { return static_cast<uint16_t>(number(2)); }
  uint32_t u32() { return static_cast<uint32_t>(number(4)); }
  uint64_t u64() { return number(8); }
  int8_t i8() { return static_cast<int8_t>(u8()); }
  int32_t i32() { return static_cast<int32_t>(u32()); }
  int64_t i64() { return static_cast<int64_t>(u64()); }

  // The text stays where it is in the message.
  std::string_view text() {
    const size_t length = u8();
    const uint8_t* start = take(length);
    return start ? std::string_view(reinterpret_cast<const char*>(start), length) : std::string_view();
  }

  const uint8_t* take(size_t length) {
    if (length > left) {
      isComplete = false;
      left = 0;
      return nullptr;
    }
    const uint8_t* start = at;
    at += length;
    left -= length;
    return start;
  }

 private:
  uint64_t number(size_t length) {
    const uint8_t* bytes = take(length);
    uint64_t value = 0;
    for (size_t index = 0; bytes && index < length; ++index) value |= static_cast<uint64_t>(bytes[index]) << (8 * index);
    return value;
  }

  const uint8_t* at = nullptr;
  size_t left = 0;
  bool isComplete = true;
};

// Writes fields into a buffer of fixed size. What does not fit is left out and makes ok() false.
class ByteWriter {
 public:
  ByteWriter() = default;
  ByteWriter(uint8_t* buffer, size_t capacity) : start(buffer), room(capacity) {}

  bool ok() const { return isComplete; }
  size_t size() const { return used; }
  size_t remaining() const { return room - used; }
  uint8_t* position() { return start + used; }

  ByteWriter& u8(uint8_t value) { return number(value, 1); }
  ByteWriter& u16(uint16_t value) { return number(value, 2); }
  ByteWriter& u32(uint32_t value) { return number(value, 4); }
  ByteWriter& u64(uint64_t value) { return number(value, 8); }
  ByteWriter& i8(int8_t value) { return u8(static_cast<uint8_t>(value)); }
  ByteWriter& i32(int32_t value) { return u32(static_cast<uint32_t>(value)); }
  ByteWriter& i64(int64_t value) { return u64(static_cast<uint64_t>(value)); }

  ByteWriter& text(std::string_view value) {
    if (value.size() > 255) isComplete = false;  // Never cut short: that would be another name.
    return u8(static_cast<uint8_t>(value.size())).bytes(value.data(), value.size());
  }

  ByteWriter& bytes(const void* data, size_t length) {
    if (length > remaining()) {
      isComplete = false;
    } else if (length > 0) {
      std::memcpy(position(), data, length);
      used += length;
    }
    return *this;
  }

  // For contents that were written straight to position().
  void advance(size_t length) { used += length <= remaining() ? length : remaining(); }
  void putU8(size_t offset, uint8_t value) { start[offset] = value; }
  void rewind(size_t size) {
    used = size;
    isComplete = true;
  }

 private:
  ByteWriter& number(uint64_t value, size_t length) {
    uint8_t encoded[8];
    for (size_t index = 0; index < length; ++index) encoded[index] = static_cast<uint8_t>(value >> (8 * index));
    return bytes(encoded, length);
  }

  uint8_t* start = nullptr;
  size_t room = 0, used = 0;
  bool isComplete = true;
};

}  // namespace cyborg::link

#endif  // CYBORG_LINK_BYTES_H
