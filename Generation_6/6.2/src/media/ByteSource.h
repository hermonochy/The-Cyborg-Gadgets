#pragma once

#include <algorithm>
#include <cstring>
#include <utility>

#include "../services/FileService.h"

namespace cyborg {

// Where a decoder reads from: a file, or data that is already in memory, such as a picture of a web page.
class ByteSource {
 public:
  virtual ~ByteSource() = default;
  virtual size_t read(void* buffer, size_t length) = 0;
  virtual bool seek(uint32_t position) = 0;
  virtual uint32_t position() const = 0;
  virtual uint32_t size() const = 0;

  bool readExactly(void* buffer, size_t length) { return read(buffer, length) == length; }
  bool skip(uint32_t length) { return length <= size() - std::min(position(), size()) && seek(position() + length); }
};

class FileSource : public ByteSource {
 public:
  explicit FileSource(OpenFile opened) : file(std::move(opened)) {}
  explicit operator bool() const { return static_cast<bool>(file); }
  size_t read(void* buffer, size_t length) override { return file.read(buffer, length); }
  bool seek(uint32_t position) override { return file.seek(position); }
  uint32_t position() const override { return file.position(); }
  uint32_t size() const override { return file.size(); }

 private:
  OpenFile file;
};

// Reads ahead, for decoders that ask for a few bytes at a time.
class BufferedSource : public ByteSource {
 public:
  explicit BufferedSource(ByteSource& from, size_t bytes = 4096) : source(from), buffer(bytes), start(from.position()) {}

  size_t read(void* target, size_t length) override {
    auto* output = static_cast<uint8_t*>(target);
    size_t done = 0;
    while (done < length) {
      if (used == held) {
        start += static_cast<uint32_t>(held);
        used = held = 0;
        if (length - done >= buffer.size()) {
          const size_t received = source.read(output + done, length - done);
          start += static_cast<uint32_t>(received);
          return done + received;
        }
        held = source.read(buffer.data(), buffer.size());
        if (held == 0) break;
      }
      const size_t count = std::min(length - done, held - used);
      std::memcpy(output + done, buffer.data() + used, count);
      used += count;
      done += count;
    }
    return done;
  }
  bool seek(uint32_t position) override {
    if (position >= start && position <= start + held) {
      used = position - start;
      return true;
    }
    if (!source.seek(position)) return false;
    start = position;
    used = held = 0;
    return true;
  }
  uint32_t position() const override { return start + static_cast<uint32_t>(used); }
  uint32_t size() const override { return source.size(); }

 private:
  ByteSource& source;
  LargeVector<uint8_t> buffer;
  uint32_t start;
  size_t held = 0;
  size_t used = 0;
};

class MemorySource : public ByteSource {
 public:
  MemorySource(const void* data, size_t length) : bytes(static_cast<const uint8_t*>(data)), total(static_cast<uint32_t>(length)) {}
  size_t read(void* buffer, size_t length) override {
    const size_t count = std::min<size_t>(length, total - at);
    std::memcpy(buffer, bytes + at, count);
    at += static_cast<uint32_t>(count);
    return count;
  }
  bool seek(uint32_t position) override {
    if (position > total) return false;
    at = position;
    return true;
  }
  uint32_t position() const override { return at; }
  uint32_t size() const override { return total; }

 private:
  const uint8_t* bytes;
  uint32_t total;
  uint32_t at = 0;
};

}  // namespace cyborg
