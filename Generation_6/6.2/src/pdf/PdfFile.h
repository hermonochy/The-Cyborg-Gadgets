#pragma once

#include <atomic>
#include <functional>
#include <list>
#include <map>
#include <string>

#include "../media/ByteSource.h"
#include "PdfValue.h"

namespace cyborg::pdf {

struct Rectangle {
  float left = 0, bottom = 0, right = 0, top = 0;
  float width() const { return right - left; }
  float height() const { return top - bottom; }
};

struct PageInfo {
  Value dictionary;
  Value resources;       // Its own, or those of the group it belongs to.
  Rectangle box;         // The part that is shown, before turning.
  int clockwiseDegrees = 0;
  float width() const { return clockwiseDegrees % 180 == 0 ? box.width() : box.height(); }  // As it is shown, in points.
  float height() const { return clockwiseDegrees % 180 == 0 ? box.height() : box.width(); }
};

// Which decoder a stream still needs after everything general has been undone.
enum class Packing : uint8_t { None, Jpeg, Fax, Jbig2, Jpeg2000, Unknown };

// Finds the objects of a PDF file. Only what is asked for is read, and nothing in the file is trusted: every offset,
// length and count is checked, and a damaged table of contents is made anew from the objects themselves.
class File {
 public:
  enum class Problem : uint8_t { None, NotPdf, Damaged, Protected, NoMemory };

  explicit File(std::unique_ptr<ByteSource> from) : source(std::move(from)) {}
  Problem open();

  int pageCount() const { return static_cast<int>(pages.size()); }
  bool page(int index, PageInfo& info);
  const Value& catalog() const { return root; }
  std::string title();
  int indexOfPage(uint32_t objectNumber) const;  // -1 when it is not a page.

  // Follows a reference, and references to references. Anything else is returned as it is.
  Value resolve(const Value& value);
  Value get(const Value& dictionary, std::string_view key) { return resolve(dictionary[key]); }
  Value get(const Value& dictionary, std::string_view key, std::string_view shortKey);  // Inline images abbreviate.
  Value at(const Value& array, size_t index) { return resolve(array[index]); }

  using Sink = std::function<bool(const uint8_t* data, size_t length)>;
  // Undoes the filters of a stream while it is read. What remains to be done is left in packing, with its parameters.
  bool decode(const Value& stream, const Sink& sink, Packing& packing, Value& parameters);
  // The whole of it, unless it is longer than allowed; then its beginning.
  Bytes read(const Value& stream, size_t longest);
  // Undoes filters of data that is already here, for inline images.
  bool decode(std::string_view data, const Value& dictionary, const Sink& sink, Packing& packing, Value& parameters);

  std::atomic<bool> cancelled{false};

 private:
  struct Entry {
    uint32_t offset = 0;      // In the file, or the number of the object stream that holds it.
    uint16_t generation = 0;  // Or its place in that stream.
    uint8_t kind = 0;         // 0 nothing, 1 in the file, 2 in an object stream.
  };
  struct ObjectStream {
    uint32_t number = 0;
    Bytes data;
    LargeVector<std::pair<uint32_t, uint32_t>> places;  // Object numbers and where they start.
  };

  size_t readAt(uint32_t offset, void* target, size_t length);
  bool readTable(uint32_t offset);
  bool readPlainTable(uint32_t offset, Value& trailer);
  bool readTableStream(const Value& stream);
  void setEntry(uint32_t number, const Entry& entry);
  bool rebuild();
  Value readObject(uint32_t offset, uint32_t expectedNumber, bool isEncrypted = true);
  Value objectFromStream(uint32_t streamNumber, uint32_t number);
  Value load(uint32_t number);
  uint32_t lengthOf(const Value& stream);
  bool collectPages(const Value& node, int depth, const Value& inherited);
  bool takeRoot();
  bool setUpProtection(const Value& trailer);
  void unlock(uint8_t* data, size_t length, uint32_t object, uint16_t generation) const;
  Value unlockStrings(const Value& value, uint32_t object, uint16_t generation) const;

  std::unique_ptr<ByteSource> source;
  LargeVector<Entry> table;
  Value root, information, trailerDictionary;
  LargeVector<uint32_t> pages;           // Object numbers of the pages in their order.
  std::map<uint32_t, Value> directPages; // Pages written into their parent, by a number of our own.
  std::list<std::pair<uint32_t, Value>> known;  // Objects used lately, the latest first.
  std::list<ObjectStream> openStreams;
  int loading = 0;
  bool isRebuilt = false;

  enum class Cipher : uint8_t { None, Rc4, Aes };
  Cipher cipher = Cipher::None;
  std::string key;
  uint32_t encryptObject = 0;
};

const char* describe(File::Problem problem);
std::string textOf(const Value& value, size_t longest);  // A string of the file as UTF-8.

}  // namespace cyborg::pdf
