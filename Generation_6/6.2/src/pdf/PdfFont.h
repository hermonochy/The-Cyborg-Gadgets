#pragma once

#include <map>
#include <memory>
#include <string>

#include "FontLibrary.h"
#include "PdfFile.h"
#include "PdfPaint.h"

namespace cyborg::pdf {

// A font as a page uses it: which shape belongs to which bytes of a text, and how far each one moves on.
class Font {
 public:
  struct Letter {
    uint32_t code = 0;
    uint32_t glyph = 0;
    float width = 0;         // Of the size of the font.
    int bytes = 1;
  };
  bool isVertical() const { return writesDown; }   // Letters stand below each other.

  ~Font();
  Font(const Font&) = delete;
  Font& operator=(const Font&) = delete;

  // Never null, except without memory. A font that cannot be read is replaced by one of the watch's own.
  static std::shared_ptr<Font> read(File& file, const Value& dictionary);

  Letter next(std::string_view text) const;
  // In units of the size of the font, with y upwards. False when there is nothing to draw.
  bool outline(uint32_t glyph, Path& path) const;
  // Fonts of type 3 are drawn like little pages.
  bool isDrawn() const { return !procedures.isNull(); }
  Value procedure(File& file, uint32_t code) const;
  const Matrix& matrix() const { return glyphMatrix; }
  const Value& resources() const { return ownResources; }

  bool isSubstitute() const { return substitute; }  // Letters may look different from what the author chose.
  size_t bytes() const { return data.size() + 4096; }
  const uint32_t number;                            // Tells fonts apart in the cache of glyphs.

 private:
  Font();
  bool openData(File& file, const Value& descriptor);
  void openSubstitute(const std::string& name, int flags, bool isSymbolic);
  void readSimple(File& file, const Value& dictionary);
  void readComposite(File& file, const Value& dictionary, const Value& descendant);
  void readDrawn(File& file, const Value& dictionary);
  void mapTrueType(const uint16_t* unicodes, const std::map<int, std::string>& names, bool hasEncoding, bool isSymbolic);
  void mapNamed(const uint16_t* unicodes, const std::map<int, std::string>& names, bool hasEncoding);
  uint32_t glyphNamed(const std::string& name) const;
  uint32_t glyphOfLetter(uint32_t letter) const;  // Of a font that stands in for another one.
  bool readCodes(File& file, const Value& encoding, int depth = 0);

  FT_Face face = nullptr;
  mutable FT_Face spare = nullptr;                  // Has what the standard fonts lack: other alphabets and symbols.
  Bytes data;
  std::string_view ownOrder;                        // Names of the letters, for the two that have an order of their own.
  bool substitute = false, isTrueType = false, isComposite = false, isBareCidFont = false;
  float slant = 0, embolden = 0;
  uint32_t glyphs[256] = {};
  float widths[256] = {};
  bool hasWidths = false;

  // Of composite fonts.
  struct Range {
    uint32_t first, last;
    uint32_t value;
    uint8_t bytes;
  };
  LargeVector<Range> spaces, codes;       // How long codes are, and which character each one means.
  bool isIdentity = true, writesDown = false;
  LargeVector<uint16_t> characterGlyphs;  // From characters to glyphs, when the font says so.
  LargeVector<Range> characterWidths;     // value is the width as a float's bits.
  float usualWidth = 1;

  Value procedures, ownResources;
  std::map<int, std::string> procedureNames;
  Matrix glyphMatrix{0.001f, 0, 0, 0.001f, 0, 0};
};

// The Unicode value of a letter's name such as "eacute", or zero.
uint32_t unicodeOfName(const std::string& name);

}  // namespace cyborg::pdf
