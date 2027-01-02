#include "PdfFont.h"

#include <algorithm>
#include <atomic>
#include <bit>
#include <cstring>

#include "../vendor/dejavu/spare_letters.h"
#include "../vendor/foxit/fonts.h"
#include "../vendor/freetype/ftobjs.h"
#include "../vendor/freetype/svpscmap.h"
#include "../vendor/freetype/tttables.h"

namespace cyborg::pdf {

namespace {

constexpr size_t largestFont = 3 * 1024 * 1024;
// Letters are loaded at a size where rounding does not matter. Unscaled outlines would be wrong for some kinds of fonts.
constexpr int pixelsLoaded = 256, loading = FT_LOAD_NO_HINTING | FT_LOAD_NO_BITMAP;
constexpr float unit = 1.0f / (pixelsLoaded * 64);
constexpr uint32_t fromSpare = 0x8000;  // Marks glyphs of the spare font.
enum Flags { fixedPitch = 1, serif = 2, symbolic = 4, italic = 64, forcedBold = 1 << 18 };

// Letters 128 to 159 of Windows, and 128 to 255 of the Macintosh.
constexpr uint16_t windowsLetters[32] = {0x20AC, 0x2022, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0x2022, 0x017D, 0x2022,
                                         0x2022, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0x2022, 0x017E, 0x0178};
constexpr uint16_t macLetters[128] = {
    0x00C4, 0x00C5, 0x00C7, 0x00C9, 0x00D1, 0x00D6, 0x00DC, 0x00E1, 0x00E0, 0x00E2, 0x00E4, 0x00E3, 0x00E5, 0x00E7, 0x00E9, 0x00E8, 0x00EA, 0x00EB, 0x00ED, 0x00EC, 0x00EE, 0x00EF, 0x00F1, 0x00F3, 0x00F2, 0x00F4,
    0x00F6, 0x00F5, 0x00FA, 0x00F9, 0x00FB, 0x00FC, 0x2020, 0x00B0, 0x00A2, 0x00A3, 0x00A7, 0x2022, 0x00B6, 0x00DF, 0x00AE, 0x00A9, 0x2122, 0x00B4, 0x00A8, 0x2260, 0x00C6, 0x00D8, 0x221E, 0x00B1, 0x2264, 0x2265,
    0x00A5, 0x00B5, 0x2202, 0x2211, 0x220F, 0x03C0, 0x222B, 0x00AA, 0x00BA, 0x03A9, 0x00E6, 0x00F8, 0x00BF, 0x00A1, 0x00AC, 0x221A, 0x0192, 0x2248, 0x2206, 0x00AB, 0x00BB, 0x2026, 0x00A0, 0x00C0, 0x00C3, 0x00D5,
    0x0152, 0x0153, 0x2013, 0x2014, 0x201C, 0x201D, 0x2018, 0x2019, 0x00F7, 0x25CA, 0x00FF, 0x0178, 0x2044, 0x20AC, 0x2039, 0x203A, 0xFB01, 0xFB02, 0x2021, 0x00B7, 0x201A, 0x201E, 0x2030, 0x00C2, 0x00CA, 0x00C1,
    0x00CB, 0x00C8, 0x00CD, 0x00CE, 0x00CF, 0x00CC, 0x00D3, 0x00D4, 0xF8FF, 0x00D2, 0x00DA, 0x00DB, 0x00D9, 0x0131, 0x02C6, 0x02DC, 0x00AF, 0x02D8, 0x02D9, 0x02DA, 0x00B8, 0x02DD, 0x02DB, 0x02C7};

// The letters 32 to 255 of the two standard fonts that have an order of their own; "-" for none.
constexpr const char* symbolNames =
    "space exclam universal numbersign existential percent ampersand suchthat parenleft parenright asteriskmath plus comma minus period slash zero one two "
    "three four five six seven eight nine colon semicolon less equal greater question congruent Alpha Beta Chi Delta Epsilon Phi Gamma Eta Iota theta1 Kapp"
    "a Lambda Mu Nu Omicron Pi Theta Rho Sigma Tau Upsilon sigma1 Omega Xi Psi Zeta bracketleft therefore bracketright perpendicular underscore radicalex a"
    "lpha beta chi delta epsilon phi gamma eta iota phi1 kappa lambda mu nu omicron pi theta rho sigma tau upsilon omega1 omega xi psi zeta braceleft bar b"
    "raceright similar - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - Euro Upsilon1 minute lessequal fraction infinity florin club diamo"
    "nd heart spade arrowboth arrowleft arrowup arrowright arrowdown degree plusminus second greaterequal multiply proportional partialdiff bullet divide n"
    "otequal equivalence approxequal ellipsis arrowvertex arrowhorizex carriagereturn aleph Ifraktur Rfraktur weierstrass circlemultiply circleplus emptyse"
    "t intersection union propersuperset reflexsuperset notsubset propersubset reflexsubset element notelement angle gradient registerserif copyrightserif "
    "trademarkserif product radical dotmath logicalnot logicaland logicalor arrowdblboth arrowdblleft arrowdblup arrowdblright arrowdbldown lozenge anglele"
    "ft registersans copyrightsans trademarksans summation parenlefttp parenleftex parenleftbt bracketlefttp bracketleftex bracketleftbt bracelefttp bracel"
    "eftmid braceleftbt braceex - angleright integral integraltp integralex integralbt parenrighttp parenrightex parenrightbt bracketrighttp bracketrightex"
    " bracketrightbt bracerighttp bracerightmid bracerightbt -";
constexpr const char* dingbatNames =
    "space a1 a2 a202 a3 a4 a5 a119 a118 a117 a11 a12 a13 a14 a15 a16 a105 a17 a18 a19 a20 a21 a22 a23 a24 a25 a26 a27 a28 a6 a7 a8 a9 a10 a29 a30 a31 a32 "
    "a33 a34 a35 a36 a37 a38 a39 a40 a41 a42 a43 a44 a45 a46 a47 a48 a49 a50 a51 a52 a53 a54 a55 a56 a57 a58 a59 a60 a61 a62 a63 a64 a65 a66 a67 a68 a69 a7"
    "0 a71 a72 a73 a74 a203 a75 a204 a76 a77 a78 a79 a81 a82 a83 a84 a97 a98 a99 a100 - a89 a90 a93 a94 a91 a92 a205 a85 a206 a86 a87 a88 a95 a96 - - - - -"
    " - - - - - - - - - - - - - - a101 a102 a103 a104 a106 a107 a108 a112 a111 a110 a109 a120 a121 a122 a123 a124 a125 a126 a127 a128 a129 a130 a131 a132 a"
    "133 a134 a135 a136 a137 a138 a139 a140 a141 a142 a143 a144 a145 a146 a147 a148 a149 a150 a151 a152 a153 a154 a155 a156 a157 a158 a159 a160 a161 a163 a"
    "164 a196 a165 a192 a166 a167 a168 a169 a170 a171 a172 a173 a162 a174 a175 a176 a177 a178 a179 a193 a180 a199 a181 a200 a182 - a201 a183 a184 a197 a185"
    " a194 a198 a186 a195 a187 a188 a189 a190 a191 -";

FT_Service_PsCMaps namesOfLetters() {
  static const auto service = fontLibrary() ? reinterpret_cast<FT_Service_PsCMaps>(FT_Get_Module_Interface(fontLibrary(), "psnames")) : nullptr;
  return service;
}

void fillEncoding(std::string_view name, uint16_t* unicodes) {
  for (int code = 0; code < 256; ++code) unicodes[code] = code >= 32 && code < 127 ? static_cast<uint16_t>(code) : 0;
  if (name == "MacRomanEncoding") {
    std::copy(std::begin(macLetters), std::end(macLetters), unicodes + 128);
  } else if (name == "WinAnsiEncoding") {
    std::copy(std::begin(windowsLetters), std::end(windowsLetters), unicodes + 128);
    for (int code = 160; code < 256; ++code) unicodes[code] = static_cast<uint16_t>(code);
    unicodes[127] = 0x2022;
  } else if (const auto service = namesOfLetters()) {  // Adobe's own.
    for (int code = 0; code < 256; ++code) unicodes[code] = static_cast<uint16_t>(unicodeOfName(service->adobe_std_strings(service->adobe_std_encoding[code])));
  }
}

FT_CharMap charMap(FT_Face face, int platform, int encoding) {
  for (int index = 0; index < face->num_charmaps; ++index) {
    if (face->charmaps[index]->platform_id == platform && face->charmaps[index]->encoding_id == encoding) return face->charmaps[index];
  }
  return nullptr;
}

uint32_t glyphIn(FT_Face face, FT_CharMap map, uint32_t code) { return map && FT_Set_Charmap(face, map) == 0 ? FT_Get_Char_Index(face, code) : 0; }

std::string lower(std::string_view text) {
  std::string result(text);
  for (char& c : result) c = c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c;
  return result;
}

}  // namespace

uint32_t unicodeOfName(const std::string& name) {
  const auto service = namesOfLetters();
  if (!service || name.empty() || name == ".notdef") return 0;
  return service->unicode_value(name.c_str()) & 0x7FFFFFFF;  // The highest bit marks variants.
}

Font::Font() : number([] {
  static std::atomic<uint32_t> last{0};
  return ++last;
}()) {}

Font::~Font() {
  if (face) FT_Done_Face(face);
  if (spare) FT_Done_Face(spare);
}

// ---- Opening ----

std::shared_ptr<Font> Font::read(File& file, const Value& dictionary) {
  std::shared_ptr<Font> font(new Font());
  const Value kind = file.get(dictionary, "Subtype");
  if (kind.isName("Type3")) {
    font->readDrawn(file, dictionary);
  } else if (kind.isName("Type0")) {
    font->isComposite = true;
    font->readComposite(file, dictionary, file.at(file.get(dictionary, "DescendantFonts"), 0));
  } else {
    font->readSimple(file, dictionary);
  }
  return font;
}

bool Font::openData(File& file, const Value& descriptor) {
  if (!fontLibrary()) return false;
  for (const char* const name : {"FontFile3", "FontFile2", "FontFile"}) {
    const Value stream = file.get(descriptor, name);
    if (!stream.isStream()) continue;
    data = file.read(stream, largestFont);
    if (data.size() < 64 || data.size() >= largestFont) continue;
    if (FT_New_Memory_Face(fontLibrary(), data.data(), static_cast<FT_Long>(data.size()), 0, &face) != 0) {
      face = nullptr;
      continue;
    }
    if (!FT_IS_SCALABLE(face)) {
      FT_Done_Face(face);
      face = nullptr;
      continue;
    }
    FT_Set_Pixel_Sizes(face, 0, pixelsLoaded);
    isTrueType = FT_IS_SFNT(face) && std::memcmp(data.data(), "OTTO", 4) != 0;
    // FreeType wants characters instead of glyphs for this kind.
    isBareCidFont = !FT_IS_SFNT(face) && FT_IS_CID_KEYED(face);
    return true;
  }
  data = {};
  return false;
}

void Font::openSubstitute(const std::string& given, int flags, bool isSymbolic) {
  substitute = true;
  isTrueType = isBareCidFont = false;
  data = {};
  const std::string name = lower(given);
  const auto has = [&](const char* part) { return name.find(part) != std::string::npos; };
  const bool isBold = has("bold") || has("black") || has("heavy") || has("demi") || (flags & forcedBold), isItalic = has("italic") || has("oblique") || has("slanted") || (flags & italic);
  int family = has("courier") || has("mono") || has("consol") || has("typewriter") || (flags & fixedPitch) ? 2
               : has("arial") || has("helvetica") || has("sans") || has("calibri") || has("verdana") || has("tahoma") ? 0
               : has("times") || has("serif") || has("roman") || has("georgia") || has("garamond") || has("palatino") || has("cambria") || has("book") || has("cmr") || (flags & serif) ? 1
                                                                                                                                                                                  : 0;
  int number = family * 4 + (isBold ? 1 : 0) + (isItalic ? 2 : 0);
  if (has("dingbats")) number = 13, ownOrder = dingbatNames;
  else if (name.starts_with("symbol") || (isSymbolic && has("symbol"))) number = 12, ownOrder = symbolNames;
  if (!fontLibrary() || FT_New_Memory_Face(fontLibrary(), foxitFonts[number].data, static_cast<FT_Long>(foxitFonts[number].bytes), 0, &face) != 0) face = nullptr;
  if (face) FT_Set_Pixel_Sizes(face, 0, pixelsLoaded);
}

uint32_t Font::glyphOfLetter(uint32_t letter) const {
  if (letter == 0) return 0;
  if (face && FT_Select_Charmap(face, FT_ENCODING_UNICODE) == 0) {
    if (const uint32_t glyph = FT_Get_Char_Index(face, letter)) return glyph;
  }
  if (letter == 0xA0) return glyphOfLetter(' ');
  if (letter == 0xAD) return glyphOfLetter('-');
  if (!spare && (!fontLibrary() || FT_New_Memory_Face(fontLibrary(), spareLetters, static_cast<FT_Long>(spareLettersBytes), 0, &spare) != 0)) spare = nullptr;
  if (spare) FT_Set_Pixel_Sizes(spare, 0, pixelsLoaded);
  const uint32_t glyph = spare ? FT_Get_Char_Index(spare, letter) : 0;
  return glyph == 0 ? 0 : glyph | fromSpare;
}

uint32_t Font::glyphNamed(const std::string& name) const {
  if (!face) return 0;
  if (FT_HAS_GLYPH_NAMES(face)) {
    if (const uint32_t glyph = FT_Get_Name_Index(face, name.c_str())) return glyph;
  }
  if (const uint32_t code = unicodeOfName(name)) {
    if (FT_Select_Charmap(face, FT_ENCODING_UNICODE) == 0) {
      if (const uint32_t glyph = FT_Get_Char_Index(face, code)) return glyph;
    }
    if (substitute) return glyphOfLetter(code);
  }
  // Subsets sometimes number their letters: "g002a", "g17", "cid42", "glyph5".
  if (name.size() == 5 && name[0] == 'g' && name.find_first_not_of("0123456789abcdefABCDEF", 1) == std::string::npos) {
    const long glyph = std::strtol(name.c_str() + 1, nullptr, 16);
    if (glyph < face->num_glyphs) return static_cast<uint32_t>(glyph);
  }
  size_t digits = name.size();
  while (digits > 0 && name[digits - 1] >= '0' && name[digits - 1] <= '9') --digits;
  if (digits < name.size() && digits > 0 && name.size() - digits <= 5 && (name.substr(0, digits) == "g" || name.substr(0, digits) == "cid" || name.substr(0, digits) == "glyph")) {
    const long glyph = std::atol(name.c_str() + digits);
    if (glyph < face->num_glyphs) return static_cast<uint32_t>(glyph);
  }
  return 0;
}

// ---- Fonts with one byte for each letter ----

void Font::mapNamed(const uint16_t* unicodes, const std::map<int, std::string>& names, bool hasEncoding) {
  FT_CharMap own = nullptr;
  for (int index = 0; index < face->num_charmaps; ++index) {
    const FT_Encoding encoding = face->charmaps[index]->encoding;
    if (encoding == FT_ENCODING_ADOBE_CUSTOM || (!own && encoding == FT_ENCODING_ADOBE_STANDARD)) own = face->charmaps[index];
  }
  for (int code = 0; code < 256; ++code) {
    uint32_t glyph = 0;
    if (const auto named = names.find(code); named != names.end()) {
      glyph = glyphNamed(named->second);
      if (named->second == ".notdef") glyph = 0;
    } else {
      if (!hasEncoding && own) glyph = glyphIn(face, own, static_cast<uint32_t>(code));
      if (glyph == 0 && unicodes[code] != 0 && FT_Select_Charmap(face, FT_ENCODING_UNICODE) == 0) {
        glyph = FT_Get_Char_Index(face, unicodes[code]);
        if (glyph == 0 && unicodes[code] == 0xA0) glyph = FT_Get_Char_Index(face, ' ');
        if (glyph == 0 && unicodes[code] == 0xAD) glyph = FT_Get_Char_Index(face, '-');
        if (glyph == 0 && substitute) glyph = glyphOfLetter(unicodes[code]);
      }
      if (glyph == 0 && own && hasEncoding && unicodes[code] == 0) glyph = glyphIn(face, own, static_cast<uint32_t>(code));
    }
    glyphs[code] = glyph;
  }
}

void Font::mapTrueType(const uint16_t* unicodes, const std::map<int, std::string>& names, bool hasEncoding, bool isSymbolic) {
  const FT_CharMap windows = charMap(face, 3, 1), symbols = charMap(face, 3, 0), mac = charMap(face, 1, 0), unicode = [&] {
    if (windows) return windows;
    for (const int kind : {3, 4, 1, 0, 2}) {
      if (const FT_CharMap map = charMap(face, 0, kind)) return map;
    }
    return charMap(face, 3, 10);
  }();
  const bool usesNames = hasEncoding && !(isSymbolic && symbols && names.empty());
  for (int code = 0; code < 256; ++code) {
    uint32_t glyph = 0;
    const auto named = names.find(code);
    if (usesNames) {
      const uint32_t letter = named != names.end() ? unicodeOfName(named->second) : unicodes[code];
      if (letter != 0) glyph = glyphIn(face, unicode, letter);
      if (glyph == 0 && letter != 0 && mac) {
        const auto* const place = std::find(std::begin(macLetters), std::end(macLetters), letter);
        glyph = letter < 128 ? glyphIn(face, mac, letter) : place != std::end(macLetters) ? glyphIn(face, mac, static_cast<uint32_t>(place - std::begin(macLetters)) + 128) : 0;
      }
      if (glyph == 0 && named != names.end()) glyph = glyphNamed(named->second);
    }
    for (const uint32_t page : {0xF000u, 0u, 0xF100u, 0xF200u}) {
      if (glyph == 0) glyph = glyphIn(face, symbols, page + static_cast<uint32_t>(code));
    }
    if (glyph == 0) glyph = glyphIn(face, mac, static_cast<uint32_t>(code));
    if (glyph == 0) glyph = glyphIn(face, unicode, unicodes[code] != 0 ? unicodes[code] : static_cast<uint32_t>(code));
    if (glyph == 0 && face->num_charmaps == 0 && code < face->num_glyphs) glyph = static_cast<uint32_t>(code);
    glyphs[code] = glyph;
  }
}

void Font::readSimple(File& file, const Value& dictionary) {
  const Value descriptor = file.get(dictionary, "FontDescriptor"), encoding = file.get(dictionary, "Encoding");
  std::string name(file.get(dictionary, "BaseFont").text());
  if (name.size() > 7 && name[6] == '+') name = name.substr(7);
  const int flags = file.get(descriptor, "Flags").toInt();
  bool isSymbolic = (flags & symbolic) != 0;
  if (!openData(file, descriptor)) openSubstitute(name, flags, isSymbolic);

  std::string base;
  std::map<int, std::string> names;
  if (encoding.isName()) base = std::string(encoding.text());
  if (encoding.isDictionary()) {
    base = std::string(file.get(encoding, "BaseEncoding").text());
    const Value differences = file.get(encoding, "Differences");
    int code = 0;
    for (size_t index = 0; index < differences.size(); ++index) {
      const Value item = file.at(differences, index);
      if (item.isNumber()) code = item.toInt();
      else if (item.isName() && code >= 0 && code < 256) names[code++] = std::string(item.text());
    }
  }
  if (!ownOrder.empty() && base.empty()) {
    size_t at = 0;
    for (int code = 32; code < 256 && at < ownOrder.size(); ++code) {
      const size_t end = std::min(ownOrder.find(' ', at), ownOrder.size());
      if (end - at > 1 || ownOrder[at] != '-') names.emplace(code, ownOrder.substr(at, end - at));
      at = end + 1;
    }
  }
  const bool hasEncoding = !base.empty();
  uint16_t unicodes[256];
  fillEncoding(hasEncoding ? base : isTrueType && !isSymbolic ? "WinAnsiEncoding" : "StandardEncoding", unicodes);
  if (face) {
    if (isTrueType) mapTrueType(unicodes, names, hasEncoding || !names.empty() || !isSymbolic, isSymbolic);
    else mapNamed(unicodes, names, hasEncoding);
  }
  const Value list = file.get(dictionary, "Widths");
  const int first = file.get(dictionary, "FirstChar").toInt();
  const float missing = file.get(descriptor, "MissingWidth").toFloat() / 1000;
  hasWidths = list.isArray();
  for (int code = 0; code < 256; ++code) {
    widths[code] = hasWidths && code >= first && static_cast<size_t>(code - first) < list.size() ? file.at(list, static_cast<size_t>(code - first)).toFloat() / 1000 : missing;
    if (!hasWidths && face && !(substitute && (glyphs[code] & fromSpare)) && FT_Load_Glyph(face, glyphs[code], loading) == 0) widths[code] = static_cast<float>(face->glyph->metrics.horiAdvance) * unit;
  }
}

void Font::readDrawn(File& file, const Value& dictionary) {
  procedures = file.get(dictionary, "CharProcs");
  if (!procedures.isDictionary()) procedures = Value::dictionary({});
  ownResources = file.get(dictionary, "Resources");
  const Value matrix = file.get(dictionary, "FontMatrix");
  if (matrix.size() >= 6) glyphMatrix = {file.at(matrix, 0).toFloat(), file.at(matrix, 1).toFloat(), file.at(matrix, 2).toFloat(), file.at(matrix, 3).toFloat(), file.at(matrix, 4).toFloat(), file.at(matrix, 5).toFloat()};
  const Value differences = file.get(file.get(dictionary, "Encoding"), "Differences"), list = file.get(dictionary, "Widths");
  int code = 0;
  for (size_t index = 0; index < differences.size(); ++index) {
    const Value item = file.at(differences, index);
    if (item.isNumber()) code = item.toInt();
    else if (item.isName() && code >= 0 && code < 256) procedureNames[code++] = std::string(item.text());
  }
  const int first = file.get(dictionary, "FirstChar").toInt();
  for (size_t index = 0; index < list.size(); ++index) {
    const int place = first + static_cast<int>(index);
    if (place >= 0 && place < 256) widths[place] = file.at(list, index).toFloat() * glyphMatrix.a;
  }
}

Value Font::procedure(File& file, uint32_t code) const {
  const auto name = procedureNames.find(static_cast<int>(code));
  return name == procedureNames.end() ? Value() : file.get(procedures, name->second);
}

// ---- Fonts with several bytes for each letter ----

bool Font::readCodes(File& file, const Value& encoding, int depth) {
  if (encoding.isName()) {
    const std::string_view name = encoding.text();
    writesDown = name.ends_with("-V");
    if (name == "Identity-H" || name == "Identity-V") return true;
    // The other ready-made lists would need megabytes. Those that go by Unicode can at least find letters by that.
    return false;
  }
  if (!encoding.isStream() || depth > 4) return false;
  isIdentity = false;
  writesDown = file.get(encoding, "WMode").toInt() == 1;
  const Value before = file.get(encoding, "UseCMap");
  if (!before.isNull()) readCodes(file, before, depth + 1);
  const Bytes text = file.read(encoding, 1024 * 1024);
  Parser parser(std::string_view(reinterpret_cast<const char*>(text.data()), text.size()));
  const auto number = [](const Value& value) {
    uint32_t result = 0;
    for (const char c : value.text().substr(0, 4)) result = result << 8 | static_cast<uint8_t>(c);
    return result;
  };
  // Some programs write what belongs into a list of Unicode values.
  const auto character = [&number](const Value& value) { return value.isString() ? number(value) : static_cast<uint32_t>(value.toInt()); };
  enum class Part { None, Spaces, Ranges, Letters } part = Part::None;
  while (!parser.isAtEnd() && codes.size() < 70000) {
    const Value token = parser.next(false);
    if (token.isOperator()) {
      const std::string_view word = token.text();
      part = word == "begincodespacerange" ? Part::Spaces : word == "begincidrange" || word == "beginbfrange" ? Part::Ranges : word == "begincidchar" || word == "beginbfchar" ? Part::Letters : Part::None;
      continue;
    }
    if (part == Part::None || !token.isString()) continue;
    const auto bytes = static_cast<uint8_t>(std::clamp<size_t>(token.text().size(), 1, 4));
    if (part == Part::Letters) {
      codes.push_back({number(token), number(token), character(parser.next(false)), bytes});
      continue;
    }
    const uint32_t last = number(parser.next(false));
    if (part == Part::Spaces) spaces.push_back({number(token), last, 0, bytes});
    else codes.push_back({number(token), last, character(parser.next(false)), bytes});
  }
  std::stable_sort(codes.begin(), codes.end(), [](const Range& a, const Range& b) { return a.bytes != b.bytes ? a.bytes < b.bytes : a.first < b.first; });
  return true;
}

void Font::readComposite(File& file, const Value& dictionary, const Value& descendant) {
  const Value descriptor = file.get(descendant, "FontDescriptor");
  std::string name(file.get(descendant, "BaseFont").text());
  if (name.size() > 7 && name[6] == '+') name = name.substr(7);
  const bool hasCodes = readCodes(file, file.get(dictionary, "Encoding"));
  if (!openData(file, descriptor) || !hasCodes) {
    if (face) FT_Done_Face(face);
    face = nullptr;
    openSubstitute(name, file.get(descriptor, "Flags").toInt(), false);
    // Without the font the numbers of its glyphs say nothing. What the page says about copying its text helps.
    const Value meaning = file.get(dictionary, "ToUnicode");
    const std::string encoding(file.get(dictionary, "Encoding").text());
    if (face && encoding.starts_with("Uni") && encoding.find("U") != std::string::npos && (encoding.find("UCS2") != std::string::npos || encoding.find("UTF16") != std::string::npos)) {
      characterGlyphs.assign(65536, 0);
      for (uint32_t letter = 32; letter < 0x2700; ++letter) characterGlyphs[letter] = static_cast<uint16_t>(glyphOfLetter(letter));
    } else if (face && !meaning.isStream() && isIdentity) {
      // Most likely the glyphs of one of the common fonts, which all begin in the same order.
      characterGlyphs.assign(256, 0);
      for (uint32_t glyph = 3; glyph < 226; ++glyph) characterGlyphs[glyph] = static_cast<uint16_t>(glyphOfLetter(glyph < 98 ? glyph + 29 : macLetters[glyph - 98]));
    }
    if (face && meaning.isStream()) {
      const Bytes text = file.read(meaning, 512 * 1024);
      Parser parser(std::string_view(reinterpret_cast<const char*>(text.data()), text.size()));
      characterGlyphs.assign(65536, 0);
      const auto number = [](const Value& value) { return value.text().size() >= 2 ? static_cast<uint32_t>(static_cast<uint8_t>(value.text()[0]) << 8 | static_cast<uint8_t>(value.text()[1])) : value.text().empty() ? 0u : static_cast<uint8_t>(value.text()[0]); };
      int part = 0;
      while (!parser.isAtEnd()) {
        const Value token = parser.next(false);
        if (token.isOperator()) {
          part = token.text() == "beginbfchar" ? 1 : token.text() == "beginbfrange" ? 2 : 0;
          continue;
        }
        if (part == 0 || !token.isString()) continue;
        const uint32_t first = number(token), last = part == 2 ? number(parser.next(false)) : first;
        const Value to = parser.next(false);
        for (uint32_t code = first; code <= last && code < 65536; ++code) {
          const uint32_t letter = to.isArray() ? number(to[code - first]) : number(to) + code - first;
          characterGlyphs[code] = static_cast<uint16_t>(glyphOfLetter(letter));
        }
      }
    }
  } else {
    const Value map = file.get(descendant, "CIDToGIDMap");
    if (map.isStream()) {
      const Bytes list = file.read(map, 131072);
      characterGlyphs.resize(list.size() / 2);
      for (size_t index = 0; index < characterGlyphs.size(); ++index) characterGlyphs[index] = static_cast<uint16_t>(list[index * 2] << 8 | list[index * 2 + 1]);
    }
  }
  usualWidth = file.get(descendant, "DW").toFloat(1000) / 1000;
  const Value list = file.get(descendant, "W");
  for (size_t index = 0; index + 1 < list.size() && characterWidths.size() < 70000;) {
    const auto first = static_cast<uint32_t>(std::max(0, file.at(list, index).toInt()));
    const Value second = file.at(list, index + 1);
    if (second.isArray()) {
      for (size_t item = 0; item < second.size(); ++item) characterWidths.push_back({first + static_cast<uint32_t>(item), first + static_cast<uint32_t>(item), std::bit_cast<uint32_t>(file.at(second, item).toFloat() / 1000), 0});
      index += 2;
    } else {
      characterWidths.push_back({first, static_cast<uint32_t>(std::max(0, second.toInt())), std::bit_cast<uint32_t>(file.at(list, index + 2).toFloat() / 1000), 0});
      index += 3;
    }
  }
  std::stable_sort(characterWidths.begin(), characterWidths.end(), [](const Range& a, const Range& b) { return a.first < b.first; });
}

// ---- Using it ----

Font::Letter Font::next(std::string_view text) const {
  Letter letter;
  if (!isComposite) {
    letter.code = static_cast<uint8_t>(text[0]);
    letter.glyph = isDrawn() ? letter.code : glyphs[letter.code];
    letter.width = widths[letter.code];
    return letter;
  }
  uint32_t code = 0;
  int bytes = 0;
  if (spaces.empty()) {
    bytes = static_cast<int>(std::min<size_t>(2, text.size()));
    for (int index = 0; index < bytes; ++index) code = code << 8 | static_cast<uint8_t>(text[static_cast<size_t>(index)]);
  } else {
    bool isFound = false;
    while (!isFound && bytes < 4 && static_cast<size_t>(bytes) < text.size()) {
      code = code << 8 | static_cast<uint8_t>(text[static_cast<size_t>(bytes++)]);
      isFound = std::any_of(spaces.begin(), spaces.end(), [&](const Range& space) {
        if (space.bytes != bytes) return false;
        for (int shift = 0; shift < bytes * 8; shift += 8) {  // Each byte has a range of its own.
          const uint32_t byte = code >> shift & 255;
          if (byte < (space.first >> shift & 255) || byte > (space.last >> shift & 255)) return false;
        }
        return true;
      });
    }
  }
  uint32_t character = code;
  if (!isIdentity) {
    character = 0;
    auto range = std::upper_bound(codes.begin(), codes.end(), code, [&](uint32_t wanted, const Range& item) { return bytes != item.bytes ? bytes < item.bytes : wanted < item.first; });
    if (range != codes.begin() && (--range)->bytes == bytes && code >= range->first && code <= range->last) character = range->value + code - range->first;
  }
  letter.code = code;
  letter.bytes = std::max(1, bytes);
  letter.width = usualWidth;
  auto width = std::upper_bound(characterWidths.begin(), characterWidths.end(), character, [](uint32_t wanted, const Range& item) { return wanted < item.first; });
  if (width != characterWidths.begin() && character <= (--width)->last) letter.width = std::bit_cast<float>(width->value);
  letter.glyph = characterGlyphs.empty() ? substitute ? 0 : character : character < characterGlyphs.size() ? characterGlyphs[character] : 0;
  return letter;
}

bool Font::outline(uint32_t glyph, Path& path) const {
  const FT_Face from = substitute && (glyph & fromSpare) ? spare : face;
  if (!from || FT_Load_Glyph(from, substitute ? glyph & ~fromSpare : glyph, loading) != 0 || from->glyph->format != FT_GLYPH_FORMAT_OUTLINE) return false;
  struct Context {
    Path& path;
    float unit;
    Point last;
  } context{path, unit, {}};
  const auto at = [](const FT_Vector* to, void* user) {
    const float unit = static_cast<Context*>(user)->unit;
    return Point{static_cast<float>(to->x) * unit, static_cast<float>(to->y) * unit};
  };
  static constexpr auto point = at;
  FT_Outline_Funcs functions{};
  functions.move_to = [](const FT_Vector* to, void* user) {
    auto& into = *static_cast<Context*>(user);
    into.path.close();
    into.path.moveTo(into.last = point(to, user));
    return 0;
  };
  functions.line_to = [](const FT_Vector* to, void* user) {
    auto& into = *static_cast<Context*>(user);
    into.path.lineTo(into.last = point(to, user));
    return 0;
  };
  functions.conic_to = [](const FT_Vector* control, const FT_Vector* to, void* user) {
    auto& into = *static_cast<Context*>(user);
    const Point middle = point(control, user), end = point(to, user);
    into.path.curveTo({(into.last.x + 2 * middle.x) / 3, (into.last.y + 2 * middle.y) / 3}, {(end.x + 2 * middle.x) / 3, (end.y + 2 * middle.y) / 3}, end);
    into.last = end;
    return 0;
  };
  functions.cubic_to = [](const FT_Vector* first, const FT_Vector* second, const FT_Vector* to, void* user) {
    auto& into = *static_cast<Context*>(user);
    into.path.curveTo(point(first, user), point(second, user), into.last = point(to, user));
    return 0;
  };
  if (FT_Outline_Decompose(&from->glyph->outline, &functions, &context) != 0) return false;
  path.close();
  // Letters of another font are made as wide as the page expects them to be.
  if (substitute && !isComposite && hasWidths) {
    const float natural = static_cast<float>(from->glyph->metrics.horiAdvance) * context.unit;
    for (int code = 0; code < 256; ++code) {
      if (glyphs[code] != glyph || !(widths[code] > 0.01f) || !(natural > 0.01f)) continue;
      const float share = std::clamp(widths[code] / natural, 0.5f, 1.6f);
      if (std::abs(share - 1) > 0.02f) {
        for (Point& item : path.points) item.x *= share;
      }
      break;
    }
  }
  return !path.isEmpty();
}

}  // namespace cyborg::pdf
