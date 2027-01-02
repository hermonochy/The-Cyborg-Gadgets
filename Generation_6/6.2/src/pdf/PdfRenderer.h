#pragma once

#include <list>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "PdfColor.h"
#include "PdfFile.h"
#include "PdfFont.h"
#include "PdfPaint.h"
#include "PdfPicture.h"

namespace cyborg::pdf {

// What a page asked for and did not get.
struct RenderReport {
  bool hasOtherFonts = false;         // The file does not bring its fonts along, so similar ones were used.
  bool hasMissingLetters = false;
  bool hasUnknownPictures = false;    // In a format that is not known here.
  bool hasDamage = false;
  bool ranOutOfMemory = false;
  bool wasStopped = false;            // The page is so elaborate that only a part of it was drawn.
};

// Draws pages. Keeps the fonts, glyphs and pictures used lately, within limits. Everything has to run on one task whose
// stack is large.
class Renderer {
 public:
  explicit Renderer(File& pdf) : file(pdf) {}
  ~Renderer();

  // Draws the part of a page that target covers, on white, with scale pixels for each point. False when cancelled.
  bool draw(int page, float scale, const Target& target, RenderReport& report);
  void freeMemory();

 private:
  static constexpr int mostValues = Function::mostValues;
  struct Paintable {                  // What fills and strokes are done with.
    std::shared_ptr<const ColorSpace> space = ColorSpace::device(ColorSpace::Kind::Gray);
    float values[mostValues] = {};
    uint32_t color = 0;
    Value pattern;
  };
  struct State {
    Matrix matrix;
    Clip clip;
    std::shared_ptr<const Mask> veil;  // From a soft mask; part of every clip while it is in force.
    Paintable fill, stroke;
    float fillAlpha = 1, strokeAlpha = 1;
    Blend blend = Blend::Normal;
    float lineWidth = 1, miterLimit = 10, dashStart = 0;
    int cap = 0, join = 0;
    LargeVector<float> dashes;
    std::shared_ptr<Font> font;
    float fontSize = 0, letterSpace = 0, wordSpace = 0, stretch = 1, leading = 0, rise = 0;
    int textMode = 0;
  };
  struct Glyph {
    HeapArray<uint8_t> coverage;
    int left = 0, top = 0, width = 0, height = 0;
  };
  struct GlyphKey {
    uint32_t font, glyph;
    int16_t a, b, c, d;
    uint8_t phase;
    auto operator<=>(const GlyphKey&) const = default;
  };

  void run(std::string_view code, const Value& resources, int depth);
  bool execute(std::string_view name, Parser& parser, const Value& resources, int depth);
  void finishPath();
  void fillPath(const Path& path, bool isEvenOdd);
  void strokePath(const Path& path);
  void paintPattern(const Paintable& paint, const Clip& clip, float alpha);
  void paintShading(const Value& shading, const Matrix& matrix, const Clip& clip, float alpha, bool isPattern);
  void paintMesh(const Value& shading, int kind, const Matrix& matrix, const Clip& clip, float alpha);
  void paintTiles(Value pattern, uint32_t color, const Clip& clip);
  void drawAsOne(const Clip& clip, float alpha, const std::function<void()>& draw);
  void setColor(Paintable& paint, const Value& resources);
  void setSpace(Paintable& paint, std::shared_ptr<const ColorSpace> space);
  void applyState(const Value& dictionary, int depth);
  void applyVeil(const Value& mask, int depth);
  void drawObject(const Value& object, const Value& resources, int depth);
  void drawForm(const Value& form, const Value& resources, int depth);
  void drawPicture(const Value& dictionary, const Value& resources, std::string_view data = {});
  void drawInlinePicture(Parser& parser, const Value& resources);
  void paste(const Picture& picture);
  void showText(std::string_view text, int depth);
  void drawLetter(const Font& font, uint32_t glyph, const Matrix& place);
  const Glyph* glyphFor(const Font& font, uint32_t glyph, const Matrix& place, int phase);
  std::shared_ptr<Font> fontFor(const Value& reference, const Value& dictionary);
  void drawNotes(const PageInfo& info);
  bool isVisible(const Value& reference);
  Clip visible() const;
  float value(size_t index) const { return index < operands.size() ? operands[index].toFloat() : 0; }

  File& file;
  RenderReport* report = nullptr;
  Painter* painter = nullptr;
  Matrix pageMatrix;
  State state;
  std::vector<State> saved;
  size_t savedOutside = 0;  // Those that belong to whoever runs the present instructions.
  LargeVector<Value> operands;
  Path path;
  int pendingClip = 0;                // 1 for "W", 2 for "W*".
  Matrix textMatrix, lineMatrix;
  Path textClip;
  bool isUncolored = false;           // Inside a glyph or tile that takes its colour from outside.
  int hiddenDepth = 0, markedDepth = 0;
  std::vector<int> hiddenAt;
  uint32_t steps = 0;
  bool isStopped = false;

  std::map<uint32_t, std::shared_ptr<Font>> fonts;  // By object number.
  std::list<uint32_t> fontOrder;
  struct KeptGlyph {
    Glyph glyph;
    std::list<GlyphKey>::iterator place;
  };
  std::map<GlyphKey, KeptGlyph> glyphs;
  std::list<GlyphKey> glyphOrder;     // Used last first.
  size_t glyphBytes = 0;
  struct KeptPicture {
    uint32_t object;
    float width, height;
    std::shared_ptr<const Picture> picture;
  };
  std::list<KeptPicture> pictures;
  size_t pictureBytes = 0;
  std::set<uint32_t> hiddenLayers;
  bool knowsLayers = false;

  int contentPage = -1;               // The page whose instructions are kept.
  Bytes content;
  PageInfo contentInfo;
};

}  // namespace cyborg::pdf
