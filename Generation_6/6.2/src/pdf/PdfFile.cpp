#include "PdfFile.h"

#include <algorithm>
#include <cstring>

#include "../core/Log.h"
#include "PdfCipher.h"
#include "PdfFilters.h"

namespace cyborg::pdf {

namespace {

constexpr uint32_t mostObjects = 400000, mostPages = 20000;
constexpr size_t knownObjects = 160, openObjectStreams = 3, largestObject = 2 * 1024 * 1024, largestObjectStream = 3 * 1024 * 1024;
constexpr int deepestTree = 40, mostTables = 200, mostFilters = 6;

bool startsWith(std::string_view text, std::string_view prefix) { return text.substr(0, prefix.size()) == prefix; }

Rectangle rectangleOf(File& file, const Value& value) {
  Rectangle result;
  if (!value.isArray() || value.size() < 4) return result;
  const float a = file.at(value, 0).toFloat(), b = file.at(value, 1).toFloat(), c = file.at(value, 2).toFloat(), d = file.at(value, 3).toFloat();
  return {std::min(a, c), std::min(b, d), std::max(a, c), std::max(b, d)};
}

}  // namespace

const char* describe(File::Problem problem) {
  switch (problem) {
    case File::Problem::None:
      return "";
    case File::Problem::NotPdf:
      return "This is not a PDF file.";
    case File::Problem::Damaged:
      return "The file is damaged and has no pages that could be found.";
    case File::Problem::Protected:
      return "The file is protected with a password.";
    case File::Problem::NoMemory:
      return "There is not enough memory for this file.";
  }
  return "";
}

size_t File::readAt(uint32_t offset, void* target, size_t length) { return offset < source->size() && source->seek(offset) ? source->read(target, length) : 0; }

// ---- Opening ----

File::Problem File::open() {
  try {
    char start[1024];
    const std::string_view head(start, readAt(0, start, sizeof(start)));
    if (head.find("%PDF-") == std::string_view::npos && head.find("%!PS-Adobe") == std::string_view::npos) return Problem::NotPdf;
    // The end of the file says where its table of contents is.
    const uint32_t size = source->size(), tailStart = size > 2048 ? size - 2048 : 0;
    Bytes tail(size - tailStart);
    tail.resize(readAt(tailStart, tail.data(), tail.size()));
    const std::string_view text(reinterpret_cast<const char*>(tail.data()), tail.size());
    const size_t mark = text.rfind("startxref");
    bool isRead = false;
    if (mark != std::string_view::npos) {
      Parser parser(text, mark + 9);
      const Value offset = parser.next();
      isRead = offset.toInt() > 0 && readTable(static_cast<uint32_t>(offset.toInt())) && takeRoot();
    }
    if (!isRead && !(rebuild() && takeRoot())) return cipher == Cipher::None && encryptObject != 0 ? Problem::Protected : Problem::Damaged;
    if (!isRebuilt && (pages.empty() || !resolve(Value::reference(pages.front(), 0)).isDictionary()) && directPages.empty()) {
      if (!rebuild() || !takeRoot()) return Problem::Damaged;
    }
    if (encryptObject != 0 && key.empty()) return Problem::Protected;
    return pages.empty() ? Problem::Damaged : Problem::None;
  } catch (const std::bad_alloc&) {
    return Problem::NoMemory;
  }
}

void File::setEntry(uint32_t number, const Entry& entry) {
  if (number >= mostObjects) return;
  if (number >= table.size()) table.resize(number + 1);
  if (table[number].kind == 0) table[number] = entry;  // Newer tables are read first.
}

bool File::readTable(uint32_t offset) {
  std::vector<uint32_t> seen;
  for (int count = 0; offset != 0 && count < mostTables; ++count) {
    if (offset >= source->size() || std::find(seen.begin(), seen.end(), offset) != seen.end()) break;
    seen.push_back(offset);
    char start[16];
    const std::string_view head(start, readAt(offset, start, sizeof(start)));
    size_t at = 0;
    while (at < head.size() && isSpace(head[at])) ++at;
    Value trailer;
    if (startsWith(head.substr(at), "xref")) {
      if (!readPlainTable(offset + static_cast<uint32_t>(at) + 4, trailer)) return count > 0;
      if (const Value hybrid = trailer["XRefStm"]; hybrid.toInt() > 0) {
        const Value stream = readObject(static_cast<uint32_t>(hybrid.toInt()), 0, false);
        if (stream.isStream()) readTableStream(stream);
      }
    } else {
      trailer = readObject(offset, 0, false);
      if (!trailer.isStream() || !readTableStream(trailer)) return count > 0;
    }
    if (trailerDictionary.isNull()) trailerDictionary = trailer;
    offset = static_cast<uint32_t>(std::max(0, trailer["Prev"].toInt()));
  }
  return !trailerDictionary.isNull();
}

bool File::readPlainTable(uint32_t offset, Value& trailer) {
  constexpr size_t blockBytes = 4096;
  Bytes block(blockBytes);
  for (int section = 0; section < 20000; ++section) {
    const size_t received = readAt(offset, block.data(), blockBytes);
    const std::string_view text(reinterpret_cast<const char*>(block.data()), received);
    Parser parser(text);
    const Value first = parser.next(false);
    if (first.isOperator()) {
      if (first.text() != "trailer") return false;
      size_t bytes = 16 * 1024;
      for (;;) {
        Bytes longer(bytes);
        longer.resize(readAt(offset, longer.data(), bytes));
        Parser again(std::string_view(reinterpret_cast<const char*>(longer.data()), longer.size()));
        again.next(false);
        trailer = again.next();
        if (!again.ranOut() || longer.size() < bytes || bytes >= largestObject) return trailer.isDictionary();
        bytes *= 4;
      }
    }
    const Value count = parser.next(false);
    if (first.kind() != Kind::Integer || count.kind() != Kind::Integer || first.toInt() < 0 || count.toInt() < 0) return false;
    parser.skipSpace();
    offset += static_cast<uint32_t>(parser.position());
    uint32_t number = static_cast<uint32_t>(first.toInt());
    // Lines have twenty bytes, but not everyone counts right.
    for (int left = count.toInt(); left > 0;) {
      const size_t bytes = readAt(offset, block.data(), blockBytes);
      Parser lines(std::string_view(reinterpret_cast<const char*>(block.data()), bytes));
      size_t used = 0;
      while (left > 0) {
        const Value place = lines.next(false), generation = lines.next(false), state = lines.next(false);
        if (lines.ranOut() && bytes == blockBytes) break;
        if (place.kind() != Kind::Integer || !state.isOperator()) return number > 0;
        if (state.text() == "n" && place.toInt() > 0) setEntry(number, {static_cast<uint32_t>(place.toInt()), static_cast<uint16_t>(generation.toInt()), 1});
        ++number;
        --left;
        used = lines.position();
      }
      if (used == 0) return false;
      offset += static_cast<uint32_t>(used);
    }
  }
  return false;
}

bool File::readTableStream(const Value& stream) {
  const Value widths = stream["W"];
  if (!widths.isArray() || widths.size() < 3) return false;
  int bytes[3];
  for (size_t index = 0; index < 3; ++index) {
    bytes[index] = widths[index].toInt();
    if (bytes[index] < 0 || bytes[index] > 8) return false;
  }
  const size_t rowBytes = static_cast<size_t>(bytes[0] + bytes[1] + bytes[2]);
  if (rowBytes == 0) return false;
  Value ranges = stream["Index"];
  size_t range = 0;
  uint32_t number = 0, left = 0;
  const auto nextRange = [&] {
    if (ranges.isArray()) {
      if (range + 1 >= ranges.size()) return false;
      number = static_cast<uint32_t>(std::max(0, ranges[range].toInt()));
      left = static_cast<uint32_t>(std::max(0, ranges[range + 1].toInt()));
      range += 2;
      return true;
    }
    if (range > 0) return false;
    left = static_cast<uint32_t>(std::max(0, stream["Size"].toInt()));
    range = 2;
    return true;
  };
  uint8_t row[24];
  size_t filled = 0;
  Packing packing;
  Value parameters;
  return decode(
      stream,
      [&](const uint8_t* data, size_t length) {
        while (length > 0) {
          const size_t count = std::min(length, rowBytes - filled);
          std::memcpy(row + filled, data, count);
          filled += count;
          data += count;
          length -= count;
          if (filled < rowBytes) return true;
          filled = 0;
          while (left == 0) {
            if (!nextRange()) return false;
          }
          uint32_t fields[3] = {bytes[0] == 0 ? 1u : 0u, 0, 0};
          const uint8_t* at = row;
          for (int field = 0; field < 3; ++field) {
            for (int index = 0; index < bytes[field]; ++index) fields[field] = fields[field] << 8 | *at++;
          }
          if (fields[0] == 1 || fields[0] == 2) setEntry(number, {fields[1], static_cast<uint16_t>(fields[2]), static_cast<uint8_t>(fields[0])});
          ++number;
          --left;
        }
        return true;
      },
      packing, parameters);
}

// Looks for "12 0 obj" all over the file, when its own table is missing or wrong.
bool File::rebuild() {
  if (isRebuilt) return false;
  isRebuilt = true;
  logWarning("pdf", "the table of contents is damaged; looking for the objects");
  table.clear();
  known.clear();
  openStreams.clear();
  pages.clear();
  directPages.clear();
  const Value oldTrailer = std::exchange(trailerDictionary, {});
  constexpr size_t blockBytes = 32 * 1024, overlap = 64;
  Bytes block(blockBytes);
  Value catalogReference;
  std::vector<uint32_t> streams;
  for (uint32_t offset = 0; offset < source->size() && !cancelled; offset += blockBytes - overlap) {
    const size_t received = readAt(offset, block.data(), blockBytes);
    const std::string_view text(reinterpret_cast<const char*>(block.data()), received);
    for (size_t at = text.find("obj"); at != std::string_view::npos; at = text.find("obj", at + 3)) {
      if (at < 4 || (at >= 3 && text.substr(at - 3, 3) == "end")) continue;
      size_t back = at;
      const auto skipBack = [&](auto matches) {
        const size_t end = back;
        while (back > 0 && matches(text[back - 1])) --back;
        return end - back;
      };
      const auto isDigit = [](char c) { return c >= '0' && c <= '9'; };
      skipBack(isSpace);
      const size_t generationDigits = skipBack(isDigit), generationAt = back;
      const size_t spaces = skipBack(isSpace), digits = skipBack(isDigit);
      if (generationDigits == 0 || spaces == 0 || digits == 0 || digits > 8 || (back == 0 && offset > 0)) continue;
      const uint32_t number = static_cast<uint32_t>(std::atoi(std::string(text.substr(back, digits)).c_str()));
      if (number == 0 || number >= mostObjects) continue;
      if (number >= table.size()) table.resize(number + 1);
      table[number] = {offset + static_cast<uint32_t>(back), static_cast<uint16_t>(std::atoi(std::string(text.substr(generationAt, generationDigits)).c_str())), 1};  // The last one counts.
      const std::string_view after = text.substr(at + 3, 300);
      if (after.find("/ObjStm") != std::string_view::npos) streams.push_back(number);
      if (after.find("/Catalog") != std::string_view::npos) catalogReference = Value::reference(number, 0);
    }
    for (size_t at = text.find("trailer"); at != std::string_view::npos; at = text.find("trailer", at + 7)) {
      Parser parser(text, at + 7);
      const Value found = parser.next();
      if (found.isDictionary() && !found["Root"].isNull()) trailerDictionary = found;
    }
  }
  if (trailerDictionary.isNull()) trailerDictionary = oldTrailer;
  if (!trailerDictionary.isNull() && !setUpProtection(trailerDictionary)) return false;
  for (const uint32_t number : streams) {
    const Value stream = resolve(Value::reference(number, 0));
    if (!stream.isStream()) continue;
    objectFromStream(number, UINT32_MAX);
    if (openStreams.empty() || openStreams.front().number != number) continue;
    for (size_t index = 0; index < openStreams.front().places.size(); ++index) {
      const uint32_t inner = openStreams.front().places[index].first;
      if (inner >= mostObjects) continue;
      if (inner >= table.size()) table.resize(inner + 1);
      if (table[inner].kind == 0) table[inner] = {number, static_cast<uint16_t>(index), 2};
    }
  }
  if (!resolve(trailerDictionary["Root"]).isDictionary()) {
    if (catalogReference.isNull()) {
      for (uint32_t number = 1; number < table.size() && catalogReference.isNull(); ++number) {
        if (table[number].kind == 2 && resolve(Value::reference(number, 0))["Type"].isName("Catalog")) catalogReference = Value::reference(number, 0);
      }
    }
    LargeVector<std::pair<Text, Value>> entries;
    entries.emplace_back("Root", catalogReference);
    trailerDictionary = Value::dictionary(std::move(entries));
  }
  return true;
}

bool File::takeRoot() {
  if (encryptObject == 0 && key.empty() && !setUpProtection(trailerDictionary)) return false;
  root = get(trailerDictionary, "Root");
  information = get(trailerDictionary, "Info");
  pages.clear();
  directPages.clear();
  if (root.isDictionary()) collectPages(root["Pages"], 0, {});
  if (pages.empty() && isRebuilt) {  // The tree is gone, but its leaves may still be there.
    for (uint32_t number = 1; number < table.size() && pages.size() < mostPages && !cancelled; ++number) {
      if (table[number].kind != 0 && resolve(Value::reference(number, 0))["Type"].isName("Page")) pages.push_back(number);
    }
  }
  return !pages.empty();
}

bool File::collectPages(const Value& reference, int depth, const Value& parent) {
  if (depth > deepestTree || pages.size() >= mostPages || cancelled) return false;
  const Value node = resolve(reference);
  if (!node.isDictionary()) return false;
  const Value kids = get(node, "Kids");
  if (kids.isArray() && !node["Type"].isName("Page")) {
    for (size_t index = 0; index < kids.size(); ++index) {
      if (kids[index].isReference() && kids[index].objectNumber() == reference.objectNumber()) continue;
      collectPages(kids[index], depth + 1, node);
    }
    return true;
  }
  if (reference.isReference()) {
    pages.push_back(reference.objectNumber());
  } else {
    const uint32_t number = mostObjects + static_cast<uint32_t>(directPages.size());
    directPages[number] = node;
    pages.push_back(number);
  }
  (void)parent;
  return true;
}

bool File::page(int index, PageInfo& info) {
  if (index < 0 || index >= pageCount()) return false;
  const uint32_t number = pages[static_cast<size_t>(index)];
  const auto direct = directPages.find(number);
  info.dictionary = direct != directPages.end() ? direct->second : resolve(Value::reference(number, 0));
  if (!info.dictionary.isDictionary()) return false;
  // Several things may be written once for a whole group of pages.
  const auto inherited = [&](std::string_view name) {
    Value node = info.dictionary;
    for (int depth = 0; depth < deepestTree && node.isDictionary(); ++depth) {
      Value value = get(node, name);
      if (!value.isNull()) return value;
      node = get(node, "Parent");
    }
    return Value();
  };
  info.resources = inherited("Resources");
  const Rectangle sheet = rectangleOf(*this, inherited("MediaBox"));
  info.box = rectangleOf(*this, inherited("CropBox"));
  const bool hasSheet = sheet.width() > 1 && sheet.height() > 1;
  if (info.box.width() <= 1 || info.box.height() <= 1) info.box = sheet;
  else if (hasSheet) info.box = {std::max(info.box.left, sheet.left), std::max(info.box.bottom, sheet.bottom), std::min(info.box.right, sheet.right), std::min(info.box.top, sheet.top)};
  if (!(info.box.width() > 1 && info.box.height() > 1 && info.box.width() < 100000 && info.box.height() < 100000)) info.box = {0, 0, 612, 792};
  info.clockwiseDegrees = ((inherited("Rotate").toInt() / 90 * 90) % 360 + 360) % 360;
  return true;
}

std::string File::title() { return textOf(get(information, "Title"), 200); }

int File::indexOfPage(uint32_t objectNumber) const {
  const auto place = std::find(pages.begin(), pages.end(), objectNumber);
  return place == pages.end() ? -1 : static_cast<int>(place - pages.begin());
}

std::string textOf(const Value& value, size_t longest) {
  std::string result;
  const std::string_view raw = value.text();
  if (raw.size() >= 2 && raw[0] == '\xFE' && raw[1] == '\xFF') {
    for (size_t index = 2; index + 1 < raw.size() && result.size() < longest; index += 2) {
      const uint32_t code = static_cast<uint8_t>(raw[index]) << 8 | static_cast<uint8_t>(raw[index + 1]);
      if (code < 32 || (code >= 0xD800 && code < 0xE000)) continue;
      if (code < 0x80) result += static_cast<char>(code);
      else if (code < 0x800) result += {static_cast<char>(0xC0 | code >> 6), static_cast<char>(0x80 | (code & 63))};
      else result += {static_cast<char>(0xE0 | code >> 12), static_cast<char>(0x80 | (code >> 6 & 63)), static_cast<char>(0x80 | (code & 63))};
    }
  } else if (raw.starts_with("\xEF\xBB\xBF")) {
    result = raw.substr(3, longest);
  } else {
    for (const char c : raw.substr(0, longest)) {
      const auto byte = static_cast<uint8_t>(c);
      if (byte >= 0xA0) result += {static_cast<char>(0xC0 | byte >> 6), static_cast<char>(0x80 | (byte & 63))};
      else if (byte >= 32 && byte < 127) result += c;
      else if (byte == '\n' || byte == '\t') result += ' ';
    }
  }
  return result;
}

// ---- Objects ----

Value File::resolve(const Value& value) {
  Value current = value;
  for (int hops = 0; current.isReference(); ++hops) {
    if (hops > 20) return {};
    current = load(current.objectNumber());
  }
  return current;
}

Value File::get(const Value& dictionary, std::string_view key, std::string_view shortKey) {
  Value value = get(dictionary, key);
  return value.isNull() ? get(dictionary, shortKey) : value;
}

Value File::load(uint32_t number) {
  for (auto entry = known.begin(); entry != known.end(); ++entry) {
    if (entry->first != number) continue;
    known.splice(known.begin(), known, entry);
    return known.front().second;
  }
  if (number >= table.size() || loading > 12) return {};
  const Entry entry = table[number];
  Value value;
  ++loading;
  try {
    if (entry.kind == 1) value = readObject(entry.offset, number);
    if (entry.kind == 2) value = objectFromStream(entry.offset, number);
  } catch (...) {
    --loading;
    throw;
  }
  --loading;
  known.emplace_front(number, value);
  if (known.size() > knownObjects) known.pop_back();
  return value;
}

Value File::readObject(uint32_t offset, uint32_t expected, bool isEncrypted) {
  for (size_t bytes = 2048;; bytes *= 8) {
    Bytes block(bytes);
    block.resize(readAt(offset, block.data(), bytes));
    const bool isAll = block.size() < bytes || bytes >= largestObject;
    Parser parser(std::string_view(reinterpret_cast<const char*>(block.data()), block.size()));
    const Value number = parser.next(false), generation = parser.next(false), word = parser.next(false);
    if (!word.isOperator() || word.text() != "obj" || (expected != 0 && static_cast<uint32_t>(number.toInt()) != expected)) return {};
    Value value = parser.next();
    if (parser.ranOut() && !isAll) continue;
    const auto objectNumber = static_cast<uint32_t>(number.toInt());
    const auto objectGeneration = static_cast<uint16_t>(generation.toInt());
    if (value.isDictionary()) {
      parser.skipSpace();
      std::string_view rest = parser.rest();
      if (rest.size() < 8 && !isAll) continue;
      if (startsWith(rest, "stream")) {
        size_t start = parser.position() + 6;
        if (start < block.size() && block[start] == '\r') ++start;
        if (start < block.size() && block[start] == '\n') ++start;
        if (isEncrypted && !key.empty()) value = unlockStrings(value, objectNumber, objectGeneration);
        return Value::stream(value, offset + static_cast<uint32_t>(start), objectNumber, objectGeneration);
      }
    }
    return isEncrypted && !key.empty() && objectNumber != encryptObject ? unlockStrings(value, objectNumber, objectGeneration) : value;
  }
}

Value File::objectFromStream(uint32_t streamNumber, uint32_t number) {
  auto open = std::find_if(openStreams.begin(), openStreams.end(), [&](const ObjectStream& item) { return item.number == streamNumber; });
  if (open == openStreams.end()) {
    if (streamNumber < table.size() && table[streamNumber].kind == 2) return {};  // One cannot be inside another.
    const Value stream = load(streamNumber);
    if (!stream.isStream()) return {};
    ObjectStream fresh;
    fresh.number = streamNumber;
    fresh.data = read(stream, largestObjectStream);
    const int count = get(stream, "N").toInt(), first = get(stream, "First").toInt();
    if (count < 0 || first < 0) return {};
    if (fresh.data.size() >= largestObjectStream) throw std::bad_alloc();  // The objects at its end would be missing.
    Parser parser(std::string_view(reinterpret_cast<const char*>(fresh.data.data()), fresh.data.size()));
    for (int index = 0; index < count && !parser.isAtEnd(); ++index) {
      const Value object = parser.next(false), place = parser.next(false);
      if (object.kind() != Kind::Integer || place.kind() != Kind::Integer) break;
      fresh.places.emplace_back(static_cast<uint32_t>(object.toInt()), static_cast<uint32_t>(first + std::max(0, place.toInt())));
    }
    openStreams.push_front(std::move(fresh));
    size_t kept = 0, bytes = 0;
    for (const ObjectStream& item : openStreams) kept += (bytes += item.data.size()) <= largestObjectStream && kept < openObjectStreams;
    openStreams.resize(std::max<size_t>(1, kept));
    open = openStreams.begin();
  }
  const auto& places = open->places;
  // The table says at which position it should be.
  const size_t stated = number < table.size() ? table[number].generation : 0;
  const auto place = stated < places.size() && places[stated].first == number ? places.begin() + static_cast<ptrdiff_t>(stated) : std::find_if(places.begin(), places.end(), [number](const auto& item) { return item.first == number; });
  if (place == places.end() || place->second >= open->data.size()) return {};
  Parser parser(std::string_view(reinterpret_cast<const char*>(open->data.data()), open->data.size()), place->second);
  return parser.next();
}

// ---- Streams ----

// The stated length is often wrong, so what follows is checked.
uint32_t File::lengthOf(const Value& stream) {
  const uint32_t start = stream.offset(), size = source->size();
  if (start >= size) return 0;
  const int stated = get(stream, "Length").toInt(-1);
  if (stated >= 0 && static_cast<uint32_t>(stated) <= size - start) {
    char after[24];
    const std::string_view text(after, readAt(start + static_cast<uint32_t>(stated), after, sizeof(after)));
    size_t at = 0;
    while (at < text.size() && isSpace(text[at])) ++at;
    if (startsWith(text.substr(at), "endstream") || startsWith(text.substr(at), "endobj")) return static_cast<uint32_t>(stated);
  }
  constexpr size_t blockBytes = 16 * 1024;
  Bytes block(blockBytes);
  for (uint32_t offset = start; offset < size && !cancelled; offset += blockBytes - 16) {
    const std::string_view text(reinterpret_cast<const char*>(block.data()), readAt(offset, block.data(), blockBytes));
    const size_t end = std::min(text.find("endstream"), text.find("endobj"));
    if (end == std::string_view::npos) continue;
    uint32_t length = offset + static_cast<uint32_t>(end) - start;
    if (end > 0 && text[end - 1] == '\n') --length;
    return length;
  }
  return size - start;
}

namespace {

struct Chain {
  std::vector<std::unique_ptr<Filter>> steps;

  bool write(size_t step, const uint8_t* data, size_t length, const Filter::Sink& sink) {
    if (step == steps.size()) return sink(data, length);
    return steps[step]->write(data, length, [&](const uint8_t* bytes, size_t count) { return count == 0 || write(step + 1, bytes, count, sink); });
  }
  void finish(const Filter::Sink& sink) {
    for (size_t step = 0; step < steps.size(); ++step) steps[step]->finish([&](const uint8_t* bytes, size_t count) { return count == 0 || write(step + 1, bytes, count, sink); });
  }
};

bool makeChain(File& file, const Value& dictionary, Chain& chain, Packing& packing, Value& parameters) {
  packing = Packing::None;
  const Value filters = file.get(dictionary, "Filter", "F"), options = file.get(dictionary, "DecodeParms", "DP");
  const size_t count = filters.isArray() ? filters.size() : filters.isName() ? 1 : 0;
  for (size_t index = 0; index < count; ++index) {
    if (index >= mostFilters) return false;
    const Value filter = filters.isArray() ? file.at(filters, index) : filters;
    const Value option = options.isArray() ? file.at(options, index) : index == 0 ? options : Value();
    const std::string_view name = filter.text();
    if (name == "Crypt") continue;
    if (name == "LZWDecode" || name == "LZW") {
      chain.steps.push_back(makeLzwFilter(file.get(option, "EarlyChange").toInt(1) != 0));
    } else if (auto step = makeFilter(name)) {
      chain.steps.push_back(std::move(step));
    } else {
      packing = name == "DCTDecode" || name == "DCT" ? Packing::Jpeg : name == "CCITTFaxDecode" || name == "CCF" ? Packing::Fax : name == "JBIG2Decode" ? Packing::Jbig2 : name == "JPXDecode" ? Packing::Jpeg2000 : Packing::Unknown;
      parameters = option;
      return index + 1 == count;
    }
    if (option.isDictionary()) {
      if (auto step = makePredictor(file.get(option, "Predictor").toInt(1), file.get(option, "Colors").toInt(1), file.get(option, "BitsPerComponent").toInt(8), file.get(option, "Columns").toInt(1))) chain.steps.push_back(std::move(step));
    }
  }
  return true;
}

}  // namespace

bool File::decode(const Value& stream, const Sink& sink, Packing& packing, Value& parameters) {
  if (!stream.isStream()) return false;
  Chain chain;
  if (!makeChain(*this, stream, chain, packing, parameters)) return false;
  uint32_t left = lengthOf(stream), offset = stream.offset();
  constexpr size_t blockBytes = 16 * 1024;
  Bytes block(std::min<size_t>(blockBytes, std::max<uint32_t>(left, 1)));
  const bool isLocked = !key.empty() && !stream["Type"].isName("XRef");
  const auto unlocker = isLocked ? makeStreamUnlocker(cipher == Cipher::Aes, objectKey(key, stream.objectNumber(), stream.generation(), cipher == Cipher::Aes)) : nullptr;
  while (left > 0 && !cancelled) {
    size_t received = readAt(offset, block.data(), std::min<size_t>(left, blockBytes));
    if (received == 0) break;
    offset += static_cast<uint32_t>(received);
    left -= static_cast<uint32_t>(received);
    if (unlocker) received = unlocker->run(block.data(), received, left == 0);
    if (!chain.write(0, block.data(), received, sink)) return true;
  }
  chain.finish(sink);
  return true;
}

bool File::decode(std::string_view data, const Value& dictionary, const Sink& sink, Packing& packing, Value& parameters) {
  Chain chain;
  if (!makeChain(*this, dictionary, chain, packing, parameters)) return false;
  if (chain.write(0, reinterpret_cast<const uint8_t*>(data.data()), data.size(), sink)) chain.finish(sink);
  return true;
}

Bytes File::read(const Value& stream, size_t longest) {
  Bytes result;
  Packing packing;
  Value parameters;
  decode(
      stream,
      [&](const uint8_t* data, size_t length) {
        const size_t count = std::min(length, longest - result.size());
        result.insert(result.end(), data, data + count);
        return count == length;
      },
      packing, parameters);
  return result;
}

// ---- Protection ----

bool File::setUpProtection(const Value& trailer) {
  const Value reference = trailer["Encrypt"];
  if (reference.isNull()) return true;
  encryptObject = reference.isReference() ? reference.objectNumber() : UINT32_MAX;
  const Value rules = resolve(reference);
  bool isAes = false;
  const Value identifier = at(get(trailer, "ID"), 0);
  key = keyWithoutPassword(*this, rules, identifier.text(), isAes);
  known.clear();
  cipher = key.empty() ? Cipher::None : isAes ? Cipher::Aes : Cipher::Rc4;
  return !key.empty();
}

Value File::unlockStrings(const Value& value, uint32_t object, uint16_t generation) const {
  if (value.isString()) {
    const std::string_view raw = value.text();
    Bytes data(raw.begin(), raw.end());
    data.resize(makeStreamUnlocker(cipher == Cipher::Aes, objectKey(key, object, generation, cipher == Cipher::Aes))->run(data.data(), data.size(), true));
    return Value::string(Text(reinterpret_cast<const char*>(data.data()), data.size()));
  }
  if (value.isArray()) {
    LargeVector<Value> items;
    for (size_t index = 0; index < value.size(); ++index) items.push_back(unlockStrings(value[index], object, generation));
    return Value::array(std::move(items));
  }
  if (value.kind() == Kind::Dictionary) {
    LargeVector<std::pair<Text, Value>> entries;
    for (size_t index = 0; index < value.size(); ++index) entries.emplace_back(Text(value.keyAt(index)), unlockStrings(value.valueAt(index), object, generation));
    return Value::dictionary(std::move(entries));
  }
  return value;
}

}  // namespace cyborg::pdf
