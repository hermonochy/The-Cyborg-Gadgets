#include "PdfRenderer.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "../core/Rtos.h"

namespace cyborg::pdf {

namespace {

constexpr size_t largestContent = 4 * 1024 * 1024, mostGlyphBytes = 384 * 1024, mostPictureBytes = 2300 * 1024, mostFontBytes = 2500 * 1024;
constexpr int deepest = 14;
constexpr uint32_t mostSteps = 1500000;
constexpr size_t mostSaved = 200, mostOperands = 600;

Matrix matrixOf(File& file, const Value& value) {
  if (!value.isArray() || value.size() < 6) return {};
  return {file.at(value, 0).toFloat(), file.at(value, 1).toFloat(), file.at(value, 2).toFloat(), file.at(value, 3).toFloat(), file.at(value, 4).toFloat(), file.at(value, 5).toFloat()};
}

Path rectangle(const Matrix& matrix, float left, float bottom, float right, float top) {
  Path path;
  path.moveTo(matrix.apply(left, bottom));
  path.lineTo(matrix.apply(right, bottom));
  path.lineTo(matrix.apply(right, top));
  path.lineTo(matrix.apply(left, top));
  path.close();
  return path;
}

Path boxPath(File& file, const Value& box, const Matrix& matrix) { return rectangle(matrix, file.at(box, 0).toFloat(), file.at(box, 1).toFloat(), file.at(box, 2).toFloat(), file.at(box, 3).toFloat()); }

std::shared_ptr<const Mask> combined(const Clip& clip, const std::shared_ptr<const Mask>& veil, const Target& target) {
  if (!veil || !clip.mask) return veil ? veil : clip.mask;
  auto both = std::make_shared<Mask>();
  const size_t count = static_cast<size_t>(target.width) * static_cast<size_t>(target.height);
  both->values = allocateLarge<uint8_t>(count);
  if (!both->values) throw std::bad_alloc();
  for (size_t index = 0; index < count; ++index) both->values[index] = static_cast<uint8_t>(veil->values[index] * clip.mask->values[index] / 255);
  return both;
}

uint8_t toAlpha(float share) { return static_cast<uint8_t>(std::clamp(share, 0.0f, 1.0f) * 255 + 0.5f); }

}  // namespace

Renderer::~Renderer() = default;

void Renderer::freeMemory() {
  glyphs.clear();
  glyphOrder.clear();
  glyphBytes = 0;
  pictures.clear();
  pictureBytes = 0;
  fonts.clear();
  fontOrder.clear();
  content = {};
  contentPage = -1;
}

// ---- Pages ----

bool Renderer::draw(int page, float scale, const Target& target, RenderReport& found) {
  report = &found;
  Painter canvas(target);
  painter = &canvas;
  std::fill_n(target.pixels, static_cast<size_t>(target.width) * static_cast<size_t>(target.height), uint16_t{0xFFFF});
  try {
    if (contentPage != page) {
      contentPage = -1;
      content = {};
      if (!file.page(page, contentInfo)) {
        found.hasDamage = true;
        return !file.cancelled;
      }
      const Value parts = file.get(contentInfo.dictionary, "Contents");
      const size_t count = parts.isArray() ? parts.size() : 1;
      for (size_t index = 0; index < count && content.size() < largestContent; ++index) {
        const Bytes part = file.read(parts.isArray() ? file.at(parts, index) : parts, largestContent - content.size());
        content.insert(content.end(), part.begin(), part.end());
        content.push_back('\n');
      }
      if (file.cancelled) return false;
      contentPage = page;
    }
    const Rectangle& box = contentInfo.box;
    switch (contentInfo.clockwiseDegrees) {
      case 90:
        pageMatrix = {0, scale, scale, 0, -box.bottom * scale, -box.left * scale};
        break;
      case 180:
        pageMatrix = {-scale, 0, 0, scale, box.right * scale, -box.bottom * scale};
        break;
      case 270:
        pageMatrix = {0, -scale, -scale, 0, box.top * scale, box.right * scale};
        break;
      default:
        pageMatrix = {scale, 0, 0, -scale, -box.left * scale, box.top * scale};
        break;
    }
    state = {};
    state.matrix = pageMatrix;
    state.clip = canvas.whole();
    saved.clear();
    savedOutside = 0;
    path.clear();
    textClip.clear();
    isUncolored = isStopped = false;
    hiddenDepth = markedDepth = 0;
    hiddenAt.clear();
    steps = 0;
    run(std::string_view(reinterpret_cast<const char*>(content.data()), content.size()), contentInfo.resources, 0);
    state = {};
    state.matrix = pageMatrix;
    state.clip = canvas.whole();
    saved.clear();
    savedOutside = 0;
    hiddenDepth = 0;
    if (!file.cancelled) drawNotes(contentInfo);
  } catch (const std::bad_alloc&) {
    found.ranOutOfMemory = true;
    freeMemory();
  }
  state = {};
  saved.clear();
  operands.clear();
  painter = nullptr;
  found.wasStopped = found.wasStopped || isStopped;
  return !file.cancelled;
}

// Highlights, stamps, filled forms and whatever else lies on top of the page.
void Renderer::drawNotes(const PageInfo& info) {
  const Value notes = file.get(info.dictionary, "Annots");
  constexpr int isInvisible = 2, isNotShown = 32;
  for (size_t index = 0; index < std::min<size_t>(notes.size(), 500) && !file.cancelled; ++index) {
    const Value note = file.at(notes, index);
    if ((file.get(note, "F").toInt() & (isInvisible | isNotShown)) || file.get(note, "Subtype").isName("Popup") || !isVisible(note["OC"])) continue;
    Value look = file.get(file.get(note, "AP"), "N");
    if (look.kind() == Kind::Dictionary) look = file.get(look, file.get(note, "AS").text());
    const Value place = file.get(note, "Rect"), box = file.get(look, "BBox");
    if (!look.isStream() || place.size() < 4 || box.size() < 4) continue;
    // The picture's own box, once turned, is stretched over the place where the note lies.
    Point least, most;
    boxPath(file, box, matrixOf(file, file.get(look, "Matrix"))).bounds(least, most);
    const float left = std::min(file.at(place, 0).toFloat(), file.at(place, 2).toFloat()), right = std::max(file.at(place, 0).toFloat(), file.at(place, 2).toFloat());
    const float bottom = std::min(file.at(place, 1).toFloat(), file.at(place, 3).toFloat()), top = std::max(file.at(place, 1).toFloat(), file.at(place, 3).toFloat());
    if (most.x - least.x <= 0 || most.y - least.y <= 0) continue;
    const float across = (right - left) / (most.x - least.x), up = (top - bottom) / (most.y - least.y);
    saved.push_back(state);
    state.matrix = pageMatrix.after({across, 0, 0, up, left - least.x * across, bottom - least.y * up});
    drawForm(look, info.resources, 1);
    state = std::move(saved.back());
    saved.pop_back();
  }
}

bool Renderer::isVisible(const Value& reference) {
  if (reference.isNull()) return true;
  if (!knowsLayers) {
    knowsLayers = true;
    const Value layers = file.get(file.catalog(), "OCProperties"), settings = file.get(layers, "D");
    if (file.get(settings, "BaseState").isName("OFF")) {
      const Value all = file.get(layers, "OCGs"), on = file.get(settings, "ON");
      for (size_t index = 0; index < all.size(); ++index) hiddenLayers.insert(all[index].objectNumber());
      for (size_t index = 0; index < on.size(); ++index) hiddenLayers.erase(on[index].objectNumber());
    }
    const Value off = file.get(settings, "OFF");
    for (size_t index = 0; index < off.size(); ++index) hiddenLayers.insert(off[index].objectNumber());
  }
  if (hiddenLayers.empty()) return true;
  const Value layer = file.resolve(reference);
  if (!file.get(layer, "Type").isName("OCMD")) return hiddenLayers.count(reference.objectNumber()) == 0;
  const Value members = layer["OCGs"];
  const Value list = file.resolve(members);
  if (!list.isArray()) return hiddenLayers.count(members.objectNumber()) == 0;
  bool isAnyOn = list.size() == 0;
  for (size_t index = 0; index < list.size(); ++index) isAnyOn = isAnyOn || hiddenLayers.count(list[index].objectNumber()) == 0;
  return isAnyOn;
}

Clip Renderer::visible() const {
  Clip clip = state.clip;
  if (hiddenDepth > 0) clip.right = clip.left;
  else if (state.veil) clip.mask = combined(state.clip, state.veil, painter->area());
  return clip;
}

// ---- Instructions ----

void Renderer::run(std::string_view code, const Value& resources, int depth) {
  if (depth > deepest) return;
  Parser parser(code);
  const size_t savedBefore = saved.size(), outside = std::exchange(savedOutside, savedBefore);
  operands.clear();
  while (!isStopped && !file.cancelled) {
    Value token = parser.next(false);
    if (token.isOperator()) {
      if (++steps % 64 == 0) breathe();
      if (steps > mostSteps) isStopped = true;
      const std::string name(token.text());  // The token may be overwritten by what an instruction reads.
      if (!execute(name, parser, resources, depth)) break;
      operands.clear();
    } else {
      if (parser.isAtEnd() && token.isNull()) break;
      if (operands.size() < mostOperands) operands.push_back(std::move(token));
    }
  }
  while (saved.size() > savedBefore) {
    state = std::move(saved.back());
    saved.pop_back();
  }
  savedOutside = outside;
}

bool Renderer::execute(std::string_view name, Parser& parser, const Value& resources, int depth) {
  const auto at = [&](size_t x) { return state.matrix.apply(value(x), value(x + 1)); };
  const auto is = [&](std::string_view wanted) { return name == wanted; };
  switch (name[0]) {
    case 'q':
      if (saved.size() < mostSaved) saved.push_back(state);
      return true;
    case 'Q':
      if (saved.size() > savedOutside) {
        state = std::move(saved.back());
        saved.pop_back();
      }
      return true;
    case 'c':
      if (is("c")) path.curveTo(at(0), at(2), at(4));
      if (is("cm")) state.matrix = state.matrix.after({value(0), value(1), value(2), value(3), value(4), value(5)});
      if (is("cs") && !isUncolored) setSpace(state.fill, ColorSpace::read(file, operands.empty() ? Value() : operands[0], resources));
      return true;
    case 'C':
      if (is("CS") && !isUncolored) setSpace(state.stroke, ColorSpace::read(file, operands.empty() ? Value() : operands[0], resources));
      return true;
    case 'm':
      if (is("m")) path.moveTo(at(0));
      return true;
    case 'l':
      if (is("l")) path.lineTo(at(0));
      return true;
    case 'v':
      if (is("v") && !path.isEmpty()) path.curveTo(path.points.back(), at(0), at(2));
      return true;
    case 'y':
      if (is("y")) path.curveTo(at(0), at(2), at(2));
      return true;
    case 'h':
      if (is("h")) path.close();
      return true;
    case 'r':
      if (is("re")) {
        const float x = value(0), y = value(1), width = value(2), height = value(3);
        path.moveTo(state.matrix.apply(x, y));
        path.lineTo(state.matrix.apply(x + width, y));
        path.lineTo(state.matrix.apply(x + width, y + height));
        path.lineTo(state.matrix.apply(x, y + height));
        path.close();
      }
      if (is("rg") && !isUncolored) {
        state.fill = {ColorSpace::device(ColorSpace::Kind::Rgb), {}, 0, {}};
        setColor(state.fill, resources);
      }
      return true;
    case 'R':
      if (is("RG") && !isUncolored) {
        state.stroke = {ColorSpace::device(ColorSpace::Kind::Rgb), {}, 0, {}};
        setColor(state.stroke, resources);
      }
      return true;
    case 'g':
      if (is("g") && !isUncolored) {
        state.fill = {};
        setColor(state.fill, resources);
      }
      if (is("gs") && !operands.empty()) applyState(file.get(file.get(resources, "ExtGState"), operands[0].text()), depth);
      return true;
    case 'G':
      if (is("G") && !isUncolored) {
        state.stroke = {};
        setColor(state.stroke, resources);
      }
      return true;
    case 'k':
      if (!isUncolored) {
        state.fill = {ColorSpace::device(ColorSpace::Kind::Cmyk), {}, 0, {}};
        setColor(state.fill, resources);
      }
      return true;
    case 'K':
      if (!isUncolored) {
        state.stroke = {ColorSpace::device(ColorSpace::Kind::Cmyk), {}, 0, {}};
        setColor(state.stroke, resources);
      }
      return true;
    case 's':
      if ((is("sc") || is("scn")) && !isUncolored) setColor(state.fill, resources);
      if (is("s")) {
        path.close();
        strokePath(path);
        finishPath();
      }
      if (is("sh") && !operands.empty()) paintShading(file.get(file.get(resources, "Shading"), operands[0].text()), state.matrix, visible(), state.fillAlpha, false);
      return true;
    case 'S':
      if ((is("SC") || is("SCN")) && !isUncolored) setColor(state.stroke, resources);
      if (is("S")) {
        strokePath(path);
        finishPath();
      }
      return true;
    case 'f':
    case 'F':
      fillPath(path, is("f*"));
      finishPath();
      return true;
    case 'b':
    case 'B':
      if (is("BT")) {
        textMatrix = lineMatrix = {};
        textClip.clear();
        return true;
      }
      if (is("BI")) {
        drawInlinePicture(parser, resources);
        return true;
      }
      if (is("BDC") || is("BMC")) {
        ++markedDepth;
        if (is("BDC") && operands.size() > 1 && operands[0].isName("OC") && !isVisible(file.get(resources, "Properties")[operands[1].text()])) {
          hiddenAt.push_back(markedDepth);
          ++hiddenDepth;
        }
        return true;
      }
      if (is("b") || is("b*") || is("B") || is("B*")) {
        if (name[0] == 'b') path.close();
        fillPath(path, name.size() == 2);
        strokePath(path);
        finishPath();
      }
      return true;
    case 'n':
      finishPath();
      return true;
    case 'W':
      pendingClip = is("W*") ? 2 : 1;
      return true;
    case 'w':
      state.lineWidth = std::abs(value(0));
      return true;
    case 'J':
      state.cap = operands.empty() ? 0 : operands[0].toInt();
      return true;
    case 'j':
      state.join = operands.empty() ? 0 : operands[0].toInt();
      return true;
    case 'M':
      if (is("M")) state.miterLimit = value(0);
      return true;
    case 'd':
      if (is("d") && !operands.empty()) {
        state.dashes.clear();
        for (size_t index = 0; index < std::min<size_t>(operands[0].size(), 32); ++index) state.dashes.push_back(std::max(0.0f, operands[0][index].toFloat()));
        state.dashStart = value(1);
      }
      if (is("d1")) isUncolored = true;
      return true;
    case 'D':
      if (is("Do") && !operands.empty()) {
        const Value reference = file.get(resources, "XObject")[operands[0].text()];
        drawObject(reference, resources, depth);
      }
      return true;
    case 'E':
      if (is("ET") && !textClip.isEmpty()) {
        painter->intersect(state.clip, textClip, false);
        textClip.clear();
      }
      if (is("EMC") && markedDepth > 0) {
        if (!hiddenAt.empty() && hiddenAt.back() == markedDepth) {
          hiddenAt.pop_back();
          --hiddenDepth;
        }
        --markedDepth;
      }
      return true;
    case 'T': {
      if (name.size() < 2) return true;
      const auto move = [&](float x, float y) { textMatrix = lineMatrix = lineMatrix.after({1, 0, 0, 1, x, y}); };
      switch (name[1]) {
        case 'c':
          state.letterSpace = value(0);
          break;
        case 'w':
          state.wordSpace = value(0);
          break;
        case 'z':
          state.stretch = value(0) / 100;
          break;
        case 'L':
          state.leading = value(0);
          break;
        case 's':
          state.rise = value(0);
          break;
        case 'r':
          state.textMode = operands.empty() ? 0 : std::clamp(operands[0].toInt(), 0, 7);
          break;
        case 'f':
          if (operands.size() >= 2) {
            const Value reference = file.get(resources, "Font")[operands[0].text()];
            state.font = fontFor(reference, file.resolve(reference));
            state.fontSize = value(1);
          }
          break;
        case 'd':
          move(value(0), value(1));
          break;
        case 'D':
          state.leading = -value(1);
          move(value(0), value(1));
          break;
        case 'm':
          textMatrix = lineMatrix = {value(0), value(1), value(2), value(3), value(4), value(5)};
          break;
        case '*':
          move(0, -state.leading);
          break;
        case 'j':
          if (!operands.empty()) showText(operands.back().text(), depth);
          break;
        case 'J':
          if (!operands.empty()) {
            const Value list = operands.back();
            for (size_t index = 0; index < list.size(); ++index) {
              if (list[index].isString()) showText(list[index].text(), depth);
              else if (state.font && state.font->isVertical()) textMatrix = textMatrix.after({1, 0, 0, 1, 0, -list[index].toFloat() / 1000 * state.fontSize});
              else textMatrix = textMatrix.after({1, 0, 0, 1, -list[index].toFloat() / 1000 * state.fontSize * state.stretch, 0});
            }
          }
          break;
        default:
          break;
      }
      return true;
    }
    case '\'':
      textMatrix = lineMatrix = lineMatrix.after({1, 0, 0, 1, 0, -state.leading});
      if (!operands.empty()) showText(operands.back().text(), depth);
      return true;
    case '"':
      state.wordSpace = value(0);
      state.letterSpace = value(1);
      textMatrix = lineMatrix = lineMatrix.after({1, 0, 0, 1, 0, -state.leading});
      if (!operands.empty()) showText(operands.back().text(), depth);
      return true;
    default:
      return true;
  }
}

void Renderer::applyState(const Value& dictionary, int depth) {
  for (size_t index = 0; index < dictionary.size(); ++index) {
    const std::string_view key = dictionary.keyAt(index);
    const Value item = file.resolve(dictionary.valueAt(index));
    if (key == "LW") state.lineWidth = std::abs(item.toFloat());
    else if (key == "LC") state.cap = item.toInt();
    else if (key == "LJ") state.join = item.toInt();
    else if (key == "ML") state.miterLimit = item.toFloat();
    else if (key == "ca") state.fillAlpha = std::clamp(item.toFloat(1), 0.0f, 1.0f);
    else if (key == "CA") state.strokeAlpha = std::clamp(item.toFloat(1), 0.0f, 1.0f);
    else if (key == "SMask") applyVeil(item, depth);
    else if (key == "D") {
      const Value list = file.at(item, 0);
      state.dashes.clear();
      for (size_t dash = 0; dash < std::min<size_t>(list.size(), 32); ++dash) state.dashes.push_back(std::max(0.0f, file.at(list, dash).toFloat()));
      state.dashStart = file.at(item, 1).toFloat();
    } else if (key == "Font") {
      state.font = fontFor(item[0], file.at(item, 0));
      state.fontSize = file.at(item, 1).toFloat();
    } else if (key == "BM") {
      const Value mode = item.isArray() ? file.at(item, 0) : item;
      state.blend = mode.isName("Multiply") || mode.isName("ColorBurn") ? Blend::Multiply
                    : mode.isName("Screen") || mode.isName("ColorDodge") ? Blend::Screen
                    : mode.isName("Darken")                              ? Blend::Darken
                    : mode.isName("Lighten")                             ? Blend::Lighten
                    : mode.isName("Overlay") || mode.isName("HardLight") || mode.isName("SoftLight") ? Blend::Overlay
                                                                                                      : Blend::Normal;
    }
  }
}

// Draws the group of a soft mask by itself and keeps how light it is.
void Renderer::applyVeil(const Value& mask, int depth) {
  state.veil = nullptr;
  if (!mask.isDictionary() || depth > 4) return;
  const Value group = file.get(mask, "G");
  if (!group.isStream()) return;
  const Target area = painter->area();
  const size_t count = static_cast<size_t>(area.width) * static_cast<size_t>(area.height);
  const HeapArray<uint16_t> pixels = allocateLarge<uint16_t>(count);
  auto veil = std::make_shared<Mask>();
  veil->values = allocateLarge<uint8_t>(count);
  if (!pixels || !veil->values) throw std::bad_alloc();
  const bool isAlpha = file.get(mask, "S").isName("Alpha");
  uint32_t background = 0;
  if (const Value start = file.get(mask, "BC"); start.isArray() && !isAlpha) {
    const auto space = ColorSpace::read(file, file.get(file.get(group, "Group"), "CS"), {});
    float values[mostValues] = {};
    for (size_t index = 0; index < std::min<size_t>(start.size(), mostValues); ++index) values[index] = file.at(start, index).toFloat();
    if (space) background = space->color(values);
  }
  std::fill_n(pixels.get(), count, toFiveSixFive(background));
  Painter canvas({pixels.get(), area.left, area.top, area.width, area.height});
  Painter* const before = std::exchange(painter, &canvas);
  const State kept = state;
  const std::vector<State> keptStates = std::exchange(saved, {});
  const LargeVector<Value> keptOperands = std::exchange(operands, {});
  const Path keptPath = std::exchange(path, {});
  const bool wasUncolored = isUncolored;
  state = {};
  state.matrix = kept.matrix;
  state.clip = canvas.whole();
  if (isAlpha) {  // Whatever is painted counts, in which colour does not matter.
    isUncolored = true;
    state.fill.color = state.stroke.color = 0xFFFFFF;
  }
  const auto restore = [&] {
    painter = before;
    state = kept;
    saved = keptStates;
    operands = keptOperands;
    path = keptPath;
    isUncolored = wasUncolored;
  };
  try {
    drawForm(group, {}, depth + 1);
  } catch (...) {
    restore();
    throw;
  }
  restore();
  const auto transfer = Function::read(file, file.get(mask, "TR"));
  for (size_t index = 0; index < count; ++index) {
    const uint16_t pixel = pixels[index];
    const uint32_t light = ((pixel >> 11) * 8 * 77 + (pixel >> 5 & 63) * 4 * 151 + (pixel & 31) * 8 * 28) >> 8;
    veil->values[index] = static_cast<uint8_t>(std::min<uint32_t>(255, light + (light >> 5)));
  }
  if (transfer && transfer->inputs == 1) {
    uint8_t changed[256];
    for (int light = 0; light < 256; ++light) {
      const float in = static_cast<float>(light) / 255;
      float out[mostValues] = {};
      transfer->run(&in, out);
      changed[light] = toAlpha(out[0]);
    }
    for (size_t index = 0; index < count; ++index) veil->values[index] = changed[veil->values[index]];
  }
  state.veil = std::move(veil);
}

// ---- Colours ----

void Renderer::setSpace(Paintable& paint, std::shared_ptr<const ColorSpace> space) {
  paint.space = space ? std::move(space) : ColorSpace::device(ColorSpace::Kind::Gray);
  paint.space->start(paint.values);
  paint.color = paint.space->color(paint.values);
  paint.pattern = {};
}

void Renderer::setColor(Paintable& paint, const Value& resources) {
  paint.pattern = {};
  size_t count = operands.size();
  if (count > 0 && operands.back().isName()) {
    paint.pattern = file.get(file.get(resources, "Pattern"), operands.back().text());
    --count;
  }
  for (size_t index = 0; index < std::min<size_t>(count, mostValues); ++index) paint.values[index] = operands[index].toFloat();
  const ColorSpace* space = paint.space.get();
  if (space->kind == ColorSpace::Kind::Pattern) space = space->below().get();
  if (space && count > 0) paint.color = space->color(paint.values);
}

// ---- Paths ----

void Renderer::finishPath() {
  if (pendingClip != 0) painter->intersect(state.clip, path, pendingClip == 2);
  pendingClip = 0;
  path.clear();
}

void Renderer::fillPath(const Path& shape, bool isEvenOdd) {
  if (shape.isEmpty()) return;
  Clip clip = visible();
  if (clip.isEmpty()) return;
  if (!state.fill.pattern.isNull()) {
    painter->intersect(clip, shape, isEvenOdd);
    return paintPattern(state.fill, clip, state.fillAlpha);
  }
  painter->fill(shape, isEvenOdd, {state.fill.color, toAlpha(state.fillAlpha), state.blend}, clip);
}

void Renderer::strokePath(const Path& shape) {
  if (shape.isEmpty()) return;
  Clip clip = visible();
  if (clip.isEmpty()) return;
  Stroke line;
  const float scale = state.matrix.scale();
  line.width = state.lineWidth * scale;
  line.cap = state.cap;
  line.join = state.join;
  line.miterLimit = state.miterLimit;
  float total = 0;
  for (const float dash : state.dashes) line.dashes.push_back(dash * scale), total += dash * scale;
  if (total < 0.3f) line.dashes.clear();
  line.dashStart = state.dashStart * scale;
  if (!state.stroke.pattern.isNull()) {
    painter->intersect(clip, shape, line);
    return paintPattern(state.stroke, clip, state.strokeAlpha);
  }
  painter->stroke(shape, line, {state.stroke.color, toAlpha(state.strokeAlpha), state.blend}, clip);
}

// ---- Patterns ----

void Renderer::paintPattern(const Paintable& paint, const Clip& clip, float alpha) {
  if (clip.isEmpty()) return;
  if (file.get(paint.pattern, "PatternType").toInt() == 2) {
    paintShading(file.get(paint.pattern, "Shading"), pageMatrix.after(matrixOf(file, file.get(paint.pattern, "Matrix"))), clip, alpha, true);
  } else if (paint.pattern.isStream()) {
    drawAsOne(clip, alpha, [&] { paintTiles(paint.pattern, paint.color, clip); });
  }
}

// Lets something shine through as a whole, instead of each of its parts through the others.
void Renderer::drawAsOne(const Clip& clip, float alpha, const std::function<void()>& draw) {
  const Target area = painter->area();
  const int left = std::max(clip.left, area.left), right = std::min(clip.right, area.left + area.width), top = std::max(clip.top, area.top), bottom = std::min(clip.bottom, area.top + area.height);
  const int width = right - left;
  if (toAlpha(alpha) == 255 || width <= 0 || bottom <= top) return draw();
  const HeapArray<uint16_t> before = allocateLarge<uint16_t>(static_cast<size_t>(width) * (bottom - top));
  if (!before) {
    report->ranOutOfMemory = true;
    return draw();
  }
  const auto rowAt = [&](int y) { return area.pixels + static_cast<size_t>(y - area.top) * area.width + (left - area.left); };
  for (int y = top; y < bottom; ++y) std::copy_n(rowAt(y), width, before.get() + static_cast<size_t>(y - top) * width);
  draw();
  const auto share = static_cast<uint32_t>(alpha * 32 + 0.5f);
  constexpr uint32_t apart = 0x07E0F81F;  // Green moves up, so that all three can be counted at once.
  for (int y = top; y < bottom; ++y) {
    uint16_t* const row = rowAt(y);
    const uint16_t* const old = before.get() + static_cast<size_t>(y - top) * width;
    for (int x = 0; x < width; ++x) {
      if (row[x] == old[x]) continue;
      const uint32_t fresh = (row[x] | static_cast<uint32_t>(row[x]) << 16) & apart, below = (old[x] | static_cast<uint32_t>(old[x]) << 16) & apart;
      const uint32_t mixed = ((fresh * share + below * (32 - share)) >> 5) & apart;
      row[x] = static_cast<uint16_t>(mixed | mixed >> 16);
    }
  }
}

// Takes copies, as the state that they come from changes on the way.
void Renderer::paintTiles(Value pattern, uint32_t color, const Clip& clip) {
  const Matrix matrix = pageMatrix.after(matrixOf(file, file.get(pattern, "Matrix")));
  const Value box = file.get(pattern, "BBox");
  const float across = std::abs(file.get(pattern, "XStep").toFloat()), up = std::abs(file.get(pattern, "YStep").toFloat());
  Matrix back;
  if (box.size() < 4 || !(across > 0) || !(up > 0) || !matrix.invert(back)) return;
  Point least, most;
  rectangle(back, static_cast<float>(clip.left), static_cast<float>(clip.top), static_cast<float>(clip.right), static_cast<float>(clip.bottom)).bounds(least, most);
  const float left = file.at(box, 0).toFloat(), bottom = file.at(box, 1).toFloat(), right = file.at(box, 2).toFloat(), top = file.at(box, 3).toFloat();
  const int firstColumn = static_cast<int>(std::floor((least.x - right) / across)), lastColumn = static_cast<int>(std::ceil((most.x - left) / across));
  const int firstRow = static_cast<int>(std::floor((least.y - top) / up)), lastRow = static_cast<int>(std::ceil((most.y - bottom) / up));
  constexpr int64_t mostTiles = 3000;
  if (static_cast<int64_t>(lastColumn - firstColumn + 1) * (lastRow - firstRow + 1) > mostTiles) {  // So fine that it looks like one colour.
    painter->fill(rectangle({}, static_cast<float>(clip.left), static_cast<float>(clip.top), static_cast<float>(clip.right), static_cast<float>(clip.bottom)), false, {color, 128, state.blend}, clip);
    return;
  }
  const Bytes code = file.read(pattern, 512 * 1024);
  const Value resources = file.get(pattern, "Resources");
  const State kept = state;
  const std::vector<State> keptStates = std::exchange(saved, {});
  const LargeVector<Value> keptOperands = std::exchange(operands, {});
  const Path keptPath = std::exchange(path, {});
  const bool wasUncolored = isUncolored;
  const int keptClip = std::exchange(pendingClip, 0);
  for (int row = firstRow; row <= lastRow && !isStopped && !file.cancelled; ++row) {
    for (int column = firstColumn; column <= lastColumn && !isStopped && !file.cancelled; ++column) {
      state = {};
      state.matrix = matrix.after({1, 0, 0, 1, static_cast<float>(column) * across, static_cast<float>(row) * up});
      state.clip = clip;
      const Path edges = rectangle(state.matrix, left, bottom, right, top);
      Point low, high;
      edges.bounds(low, high);
      if (high.x < static_cast<float>(clip.left) || low.x > static_cast<float>(clip.right) || high.y < static_cast<float>(clip.top) || low.y > static_cast<float>(clip.bottom)) continue;
      if (right - left > across * 1.01f || top - bottom > up * 1.01f || !edges.isRectangle(low, high)) painter->intersect(state.clip, edges, false);
      isUncolored = file.get(pattern, "PaintType").toInt() == 2;
      if (isUncolored) {
        state.fill.color = state.stroke.color = color;
        state.fill.pattern = state.stroke.pattern = {};
      }
      run(std::string_view(reinterpret_cast<const char*>(code.data()), code.size()), resources, 4);
    }
  }
  state = kept;
  saved = keptStates;
  operands = keptOperands;
  path = keptPath;
  isUncolored = wasUncolored;
  pendingClip = keptClip;
}

void Renderer::paintShading(const Value& shading, const Matrix& matrix, const Clip& bounds, float alpha, bool isPattern) {
  if (!shading.isDictionary() || bounds.isEmpty()) return;
  Clip clip = bounds;
  if (const Value box = file.get(shading, "BBox"); box.size() >= 4) painter->intersect(clip, boxPath(file, box, matrix), false);
  const auto space = ColorSpace::read(file, shading["ColorSpace"], {});
  const int kind = file.get(shading, "ShadingType").toInt();
  if (!space || clip.isEmpty()) return;
  const uint8_t opacity = toAlpha(alpha);
  if (isPattern) {
    if (const Value background = file.get(shading, "Background"); background.isArray()) {
      float values[mostValues] = {};
      for (size_t index = 0; index < std::min<size_t>(background.size(), mostValues); ++index) values[index] = file.at(background, index).toFloat();
      const uint32_t color = space->color(values);
      for (int y = clip.top; y < clip.bottom; ++y) painter->span(clip.left, y, clip.right - clip.left, 255, {color, opacity, state.blend}, clip);
    }
  }
  if (kind >= 4) return paintMesh(shading, kind, matrix, clip, alpha);
  const auto function = Function::read(file, shading["Function"]);
  Matrix back;
  if (!function || !matrix.invert(back)) return;
  const auto colorAt = [&](const float* in) {
    float out[mostValues] = {};
    function->run(in, out);
    return space->color(out);
  };
  if (kind == 1) {
    const Value domain = file.get(shading, "Domain");
    const float limits[4] = {file.at(domain, 0).toFloat(0), file.at(domain, 1).toFloat(1), file.at(domain, 2).toFloat(0), file.at(domain, 3).toFloat(1)};
    Matrix inner;
    if (!matrixOf(file, file.get(shading, "Matrix")).invert(inner) || function->inputs != 2) return;
    const Matrix whole = inner.after(back);
    for (int y = clip.top; y < clip.bottom && !file.cancelled; ++y) {
      if (y % 8 == 0) breathe();
      for (int x = clip.left; x < clip.right; ++x) {
        const Point point = whole.apply(static_cast<float>(x) + 0.5f, static_cast<float>(y) + 0.5f);
        if (point.x < limits[0] || point.x > limits[1] || point.y < limits[2] || point.y > limits[3]) continue;
        const float in[2] = {point.x, point.y};
        painter->pixel(x, y, colorAt(in), opacity, state.blend, clip);
      }
    }
    return;
  }
  if (function->inputs != 1 || (kind != 2 && kind != 3)) return;
  const Value coordinates = file.get(shading, "Coords"), domain = file.get(shading, "Domain"), extend = file.get(shading, "Extend");
  const float from = file.at(domain, 0).toFloat(0), to = file.at(domain, 1).toFloat(1);
  const bool goesBefore = file.at(extend, 0).toBool(), goesAfter = file.at(extend, 1).toBool();
  uint32_t colors[257];
  for (int index = 0; index <= 256; ++index) {
    const float in = from + (to - from) * static_cast<float>(index) / 256;
    colors[index] = colorAt(&in);
  }
  float c[6];
  for (size_t index = 0; index < 6; ++index) c[index] = file.at(coordinates, index).toFloat();
  const auto paint = [&](int x, int y, float share) {
    if ((share < 0 && !goesBefore) || (share > 1 && !goesAfter)) return;
    painter->pixel(x, y, colors[static_cast<int>(std::clamp(share, 0.0f, 1.0f) * 256)], opacity, state.blend, clip);
  };
  for (int y = clip.top; y < clip.bottom && !file.cancelled; ++y) {
    if (y % 8 == 0) breathe();
    for (int x = clip.left; x < clip.right; ++x) {
      const Point point = back.apply(static_cast<float>(x) + 0.5f, static_cast<float>(y) + 0.5f);
      if (kind == 2) {
        const float dx = c[2] - c[0], dy = c[3] - c[1], length = dx * dx + dy * dy;
        if (length > 0) paint(x, y, ((point.x - c[0]) * dx + (point.y - c[1]) * dy) / length);
        continue;
      }
      // Two circles: the largest share whose circle goes through the point.
      const float dx = c[3] - c[0], dy = c[4] - c[1], dr = c[5] - c[2], px = point.x - c[0], py = point.y - c[1];
      const float qa = dx * dx + dy * dy - dr * dr, qb = px * dx + py * dy + c[2] * dr, qc = px * px + py * py - c[2] * c[2];
      float shares[2];
      int count = 0;
      if (std::abs(qa) < 1e-6f) {
        if (std::abs(qb) > 1e-9f) shares[count++] = qc / (2 * qb);
      } else if (const float root = qb * qb - qa * qc; root >= 0) {
        const float side = std::sqrt(root);
        shares[count++] = std::max((qb + side) / qa, (qb - side) / qa);
        shares[count++] = std::min((qb + side) / qa, (qb - side) / qa);
      }
      for (int index = 0; index < count; ++index) {
        const float share = shares[index];
        if (c[2] + share * dr < 0 || (share < 0 && !goesBefore) || (share > 1 && !goesAfter)) continue;
        paint(x, y, share);
        break;
      }
    }
  }
}

// Triangles and patches whose corners have colours.
void Renderer::paintMesh(const Value& shading, int kind, const Matrix& matrix, const Clip& clip, float alpha) {
  if (!shading.isStream() || kind > 7) return;
  const auto space = ColorSpace::read(file, shading["ColorSpace"], {});
  const auto function = Function::read(file, shading["Function"]);
  const int pointBits = file.get(shading, "BitsPerCoordinate").toInt(), colorBits = file.get(shading, "BitsPerComponent").toInt(), flagBits = kind == 5 ? 0 : file.get(shading, "BitsPerFlag").toInt(8);
  const Value decode = file.get(shading, "Decode");
  const int parts = function ? 1 : space ? space->components : 0;
  if (!space || parts < 1 || parts > 8 || pointBits < 1 || pointBits > 32 || colorBits < 1 || colorBits > 16 || flagBits < 0 || flagBits > 8 || decode.size() < 4 + static_cast<size_t>(parts) * 2) return;
  const Bytes data = file.read(shading, 1024 * 1024);
  size_t bit = 0;
  const auto read = [&](int bits) {
    uint32_t number = 0;
    for (; bits > 0; --bits, ++bit) number = number << 1 | (bit / 8 < data.size() ? data[bit / 8] >> (7 - bit % 8) & 1u : 0u);
    return number;
  };
  const auto scaled = [&](int bits, size_t place) {
    const float least = file.at(decode, place).toFloat(), most = file.at(decode, place + 1).toFloat();
    return least + static_cast<float>(static_cast<double>(read(bits)) / static_cast<double>((uint64_t{1} << bits) - 1)) * (most - least);
  };
  struct Color {
    float parts[8];
  };
  struct Corner {
    Point point;
    Color color;
  };
  const auto readPoint = [&] {
    const float x = scaled(pointBits, 0), y = scaled(pointBits, 2);
    return matrix.apply(x, y);
  };
  const auto readColor = [&] {
    Color color{};
    for (int part = 0; part < parts; ++part) color.parts[part] = scaled(colorBits, 4 + static_cast<size_t>(part) * 2);
    return color;
  };
  const uint8_t opacity = toAlpha(alpha);
  const auto triangle = [&](const Corner& a, const Corner& b, const Corner& c) {
    const float area = (b.point.x - a.point.x) * (c.point.y - a.point.y) - (c.point.x - a.point.x) * (b.point.y - a.point.y);
    if (std::abs(area) < 1e-6f) return;
    const int top = std::max(clip.top, static_cast<int>(std::floor(std::min({a.point.y, b.point.y, c.point.y})))), bottom = std::min(clip.bottom, static_cast<int>(std::ceil(std::max({a.point.y, b.point.y, c.point.y}))) + 1);
    const int left = std::max(clip.left, static_cast<int>(std::floor(std::min({a.point.x, b.point.x, c.point.x})))), right = std::min(clip.right, static_cast<int>(std::ceil(std::max({a.point.x, b.point.x, c.point.x}))) + 1);
    for (int y = top; y < bottom; ++y) {
      for (int x = left; x < right; ++x) {
        const float px = static_cast<float>(x) + 0.5f, py = static_cast<float>(y) + 0.5f;
        const float wb = ((px - a.point.x) * (c.point.y - a.point.y) - (c.point.x - a.point.x) * (py - a.point.y)) / area, wc = ((b.point.x - a.point.x) * (py - a.point.y) - (px - a.point.x) * (b.point.y - a.point.y)) / area, wa = 1 - wb - wc;
        if (wa < -0.001f || wb < -0.001f || wc < -0.001f) continue;
        float in[mostValues] = {}, out[mostValues] = {};
        for (int part = 0; part < parts; ++part) in[part] = wa * a.color.parts[part] + wb * b.color.parts[part] + wc * c.color.parts[part];
        if (function) function->run(in, out);
        painter->pixel(x, y, space->color(function ? out : in), opacity, state.blend, clip);
      }
    }
    breathe();
  };
  const size_t total = data.size() * 8;
  constexpr int mostParts = 20000;
  if (kind == 4) {
    Corner corners[3];
    int held = 0;
    for (int count = 0; count < mostParts * 3 && bit + static_cast<size_t>(flagBits) < total && !file.cancelled; ++count) {
      const uint32_t flag = read(flagBits);
      const Corner corner{readPoint(), readColor()};
      bit = (bit + 7) / 8 * 8;
      if (held < 3 || flag == 0) {
        if (held >= 3) held = 0;
        corners[held++] = corner;
        if (held < 3) continue;
      } else {
        if (flag == 1) corners[0] = corners[1];
        corners[1] = corners[2];
        corners[2] = corner;
      }
      triangle(corners[0], corners[1], corners[2]);
    }
  } else if (kind == 5) {
    const int across = file.get(shading, "VerticesPerRow").toInt();
    if (across < 2 || across > 4096) return;
    LargeVector<Corner> above, row;
    while (bit < total && !file.cancelled) {
      row.clear();
      for (int column = 0; column < across && bit < total; ++column) {
        row.push_back({readPoint(), readColor()});
        bit = (bit + 7) / 8 * 8;
      }
      if (row.size() < static_cast<size_t>(across)) break;
      for (size_t column = 0; column + 1 < above.size(); ++column) {
        triangle(above[column], above[column + 1], row[column]);
        triangle(above[column + 1], row[column], row[column + 1]);
      }
      above = row;
    }
  } else {
    // Patches: the edges are curves. A grid of small triangles comes close enough.
    Point points[16];
    Color colors[4];
    const size_t inner = kind == 7 ? 4 : 0;
    for (int count = 0; count < mostParts / 10 && bit + static_cast<size_t>(flagBits) < total && !file.cancelled; ++count) {
      const uint32_t flag = read(flagBits) & 3;
      Point fresh[16];
      Color shades[4];
      size_t firstPoint = 0, firstColor = 0;
      if (flag != 0 && count > 0) {
        for (size_t index = 0; index < 4; ++index) fresh[index] = points[(flag * 3 + index) % 12];
        shades[0] = colors[flag];
        shades[1] = colors[(flag + 1) % 4];
        firstPoint = 4;
        firstColor = 2;
      }
      for (size_t index = firstPoint; index < 12 + inner; ++index) fresh[index] = readPoint();
      for (size_t index = firstColor; index < 4; ++index) shades[index] = readColor();
      bit = (bit + 7) / 8 * 8;
      std::copy(std::begin(fresh), std::end(fresh), points);
      std::copy(std::begin(shades), std::end(shades), colors);
      const auto curve = [](const Point& a, const Point& b, const Point& c, const Point& d, float t) {
        const float u = 1 - t;
        return Point{u * u * u * a.x + 3 * u * u * t * b.x + 3 * u * t * t * c.x + t * t * t * d.x, u * u * u * a.y + 3 * u * u * t * b.y + 3 * u * t * t * c.y + t * t * t * d.y};
      };
      constexpr int cells = 8;
      LargeVector<Corner> grid((cells + 1) * (cells + 1));
      for (int row = 0; row <= cells; ++row) {
        for (int column = 0; column <= cells; ++column) {
          // Points 0 to 3 are one side, 3 to 6 the next, 6 to 9 and 9 to 0 the others.
          const float v = static_cast<float>(row) / cells, u = static_cast<float>(column) / cells;
          const Point left = curve(points[0], points[1], points[2], points[3], v), right = curve(points[9], points[8], points[7], points[6], v), low = curve(points[0], points[11], points[10], points[9], u),
                      high = curve(points[3], points[4], points[5], points[6], u);
          Corner& corner = grid[static_cast<size_t>(row * (cells + 1) + column)];
          const auto blend = [&](float Point::*axis) {
            return (1 - v) * (low.*axis) + v * (high.*axis) + (1 - u) * (left.*axis) + u * (right.*axis) - ((1 - v) * ((1 - u) * (points[0].*axis) + u * (points[9].*axis)) + v * ((1 - u) * (points[3].*axis) + u * (points[6].*axis)));
          };
          corner.point = {blend(&Point::x), blend(&Point::y)};
          for (int part = 0; part < parts; ++part) corner.color.parts[part] = (1 - v) * ((1 - u) * colors[0].parts[part] + u * colors[3].parts[part]) + v * ((1 - u) * colors[1].parts[part] + u * colors[2].parts[part]);
        }
      }
      for (int row = 0; row < cells; ++row) {
        for (int column = 0; column < cells; ++column) {
          const Corner* corner = &grid[static_cast<size_t>(row * (cells + 1) + column)];
          triangle(corner[0], corner[1], corner[cells + 1]);
          triangle(corner[1], corner[cells + 1], corner[cells + 2]);
        }
      }
    }
  }
}

// ---- Objects ----

void Renderer::drawObject(const Value& reference, const Value& resources, int depth) {
  const Value object = file.resolve(reference);
  if (!object.isStream() || !isVisible(object["OC"])) return;
  if (object["Subtype"].isName("Form") || file.get(object, "Subtype").isName("Form")) {
    const State before = state;
    const Matrix text = textMatrix, line = lineMatrix;
    const int marked = markedDepth, hidden = hiddenDepth;
    drawForm(object, resources, depth + 1);
    state = before;
    textMatrix = text;
    lineMatrix = line;
    markedDepth = marked;
    hiddenDepth = hidden;
    while (!hiddenAt.empty() && hiddenAt.back() > marked) hiddenAt.pop_back();
  } else {
    drawPicture(object, resources);
  }
}

void Renderer::drawForm(const Value& form, const Value& outer, int depth) {
  if (depth > deepest) return;
  state.matrix = state.matrix.after(matrixOf(file, file.get(form, "Matrix")));
  if (const Value box = file.get(form, "BBox"); box.size() >= 4) painter->intersect(state.clip, boxPath(file, box, state.matrix), false);
  if (state.clip.isEmpty()) return;
  const Value own = file.get(form, "Resources");
  const Bytes code = file.read(form, largestContent);
  const LargeVector<Value> keptOperands = std::exchange(operands, {});
  const Path keptPath = std::exchange(path, {});
  const Matrix keptMatrix = std::exchange(pageMatrix, state.matrix);  // Patterns are placed on the form, not on the page.
  const auto draw = [&] { run(std::string_view(reinterpret_cast<const char*>(code.data()), code.size()), own.isDictionary() ? own : outer, depth); };
  if (file.get(form, "Group").isDictionary() && state.blend == Blend::Normal) {
    state.strokeAlpha = 1;
    drawAsOne(state.clip, std::exchange(state.fillAlpha, 1.0f), draw);
  } else {
    draw();
  }
  pageMatrix = keptMatrix;
  operands = keptOperands;
  path = keptPath;
}

void Renderer::drawPicture(const Value& dictionary, const Value& resources, std::string_view data) {
  const Clip clip = visible();
  Point least, most;
  rectangle(state.matrix, 0, 0, 1, 1).bounds(least, most);
  if (clip.isEmpty() || most.x <= static_cast<float>(clip.left) || least.x >= static_cast<float>(clip.right) || most.y <= static_cast<float>(clip.top) || least.y >= static_cast<float>(clip.bottom)) return;
  PictureRequest request;
  request.width = std::hypot(state.matrix.a, state.matrix.b);
  request.height = std::hypot(state.matrix.c, state.matrix.d);
  if (Matrix back; state.matrix.invert(back)) {
    // More than what can be seen now, so that the neighbours need not start again.
    const Target area = painter->area();
    const float around = static_cast<float>(area.height) / 2;
    Point low, high;
    rectangle(back, static_cast<float>(area.left) - around, static_cast<float>(area.top) - around, static_cast<float>(area.left + area.width) + around, static_cast<float>(area.top + area.height) + around).bounds(low, high);
    request.left = low.x;
    request.right = high.x;
    request.top = 1 - high.y;
    request.bottom = 1 - low.y;
  }
  const uint32_t object = data.data() ? 0 : dictionary.objectNumber();
  if (object != 0) {
    for (auto known = pictures.begin(); known != pictures.end(); ++known) {
      const Picture& picture = *known->picture;
      const bool isFineEnough = std::abs(known->width - request.width) < 1 && std::abs(known->height - request.height) < 1;
      const bool isWhole = picture.left <= std::max(0.0f, (static_cast<float>(clip.left) - least.x) / std::max(1.0f, most.x - least.x) - 0.001f) || picture.left == 0;
      const bool covers = isWhole && (picture.left == 0 && picture.top == 0 && picture.right >= 1 && picture.bottom >= 1);
      if (known->object != object || !isFineEnough || !covers) continue;
      pictures.splice(pictures.begin(), pictures, known);
      return paste(*pictures.front().picture);
    }
  }
  PictureProblem problem = PictureProblem::None;
  std::shared_ptr<const Picture> picture = readPicture(file, dictionary, resources, request, problem, data);
  if (!picture && problem == PictureProblem::NoMemory) {
    pictures.clear();
    pictureBytes = 0;
    picture = readPicture(file, dictionary, resources, request, problem, data);
  }
  if (!picture) {
    if (problem == PictureProblem::Cancelled) return;
    report->hasUnknownPictures = report->hasUnknownPictures || problem == PictureProblem::Unsupported;
    report->hasDamage = report->hasDamage || problem == PictureProblem::Damaged;
    report->ranOutOfMemory = report->ranOutOfMemory || problem == PictureProblem::NoMemory;
    // A frame shows that something belongs here.
    const Path frame = rectangle(state.matrix, 0, 0, 1, 1);
    painter->fill(frame, false, {0xEEEEEE, 255, Blend::Normal}, clip);
    painter->stroke(frame, {}, {0xAAAAAA, 255, Blend::Normal}, clip);
    return;
  }
  paste(*picture);
  if (object == 0 || picture->bytes() > mostPictureBytes) return;
  pictureBytes += picture->bytes();
  pictures.push_front({object, request.width, request.height, std::move(picture)});
  while (pictureBytes > mostPictureBytes && !pictures.empty()) {
    pictureBytes -= pictures.back().picture->bytes();
    pictures.pop_back();
  }
}

void Renderer::paste(const Picture& picture) {
  Clip clip = visible();
  Matrix back;
  if (clip.isEmpty() || !state.matrix.invert(back)) return;
  Clip area = clip;
  Point least, most;
  // The lower edge of the unit square is the last row of the picture.
  const Path edges = rectangle(state.matrix, picture.left, 1 - picture.bottom, picture.right, 1 - picture.top);
  edges.bounds(least, most);
  const auto limit = [](float value) { return static_cast<int>(std::clamp(value, -1.0e8f, 1.0e8f)); };
  area.left = std::max(area.left, limit(std::floor(least.x + 0.01f)));
  area.top = std::max(area.top, limit(std::floor(least.y + 0.01f)));
  area.right = std::min(area.right, limit(std::ceil(most.x - 0.01f)));
  area.bottom = std::min(area.bottom, limit(std::ceil(most.y - 0.01f)));
  const float across = static_cast<float>(picture.width) / (picture.right - picture.left), down = static_cast<float>(picture.height) / (picture.bottom - picture.top);
  if (!picture.pixels && !state.fill.pattern.isNull()) {  // A stencil that lets a pattern through.
    painter->intersect(clip, [&](int x, int y) -> uint8_t {
      const float px = static_cast<float>(x) + 0.5f, py = static_cast<float>(y) + 0.5f;
      const float u = (back.a * px + back.c * py + back.e - picture.left) * across, v = (1 - (back.b * px + back.d * py + back.f) - picture.top) * down;
      if (u < 0 || v < 0 || u >= static_cast<float>(picture.width) || v >= static_cast<float>(picture.height)) return 0;
      return picture.alpha[static_cast<size_t>(v) * static_cast<size_t>(picture.width) + static_cast<size_t>(u)];
    });
    return paintPattern(state.fill, clip, state.fillAlpha);
  }
  const uint8_t opacity = toAlpha(state.fillAlpha);
  // Coordinates step along with the pixels, in 65536ths of a pixel of the picture.
  const float stepX = back.a * across, stepY = -back.b * down;
  const bool isUpright = state.matrix.b == 0 && state.matrix.c == 0;
  const bool isEnlarged = std::abs(stepX) < 0.7f && std::abs(back.d * down) < 0.7f && !picture.alpha;
  for (int y = area.top; y < area.bottom; ++y) {
    if (y % 16 == 0) breathe();
    for (int x = area.left; x < area.right; ++x) {
      const float px = static_cast<float>(x) + 0.5f, py = static_cast<float>(y) + 0.5f;
      const float u = (back.a * px + back.c * py + back.e - picture.left) * across, v = (1 - (back.b * px + back.d * py + back.f) - picture.top) * down;
      int column = static_cast<int>(std::floor(u)), row = static_cast<int>(std::floor(v));
      if (!isUpright && (column < 0 || row < 0 || column >= picture.width || row >= picture.height)) continue;
      column = std::clamp(column, 0, picture.width - 1);
      row = std::clamp(row, 0, picture.height - 1);
      const size_t index = static_cast<size_t>(row) * static_cast<size_t>(picture.width) + static_cast<size_t>(column);
      const uint32_t alpha = picture.alpha ? picture.alpha[index] * opacity / 255u : opacity;
      if (alpha == 0) continue;
      uint32_t color = state.fill.color;
      if (picture.pixels) {
        const auto full = [&](int atColumn, int atRow) {
          const uint16_t pixel = picture.pixels[static_cast<size_t>(std::clamp(atRow, 0, picture.height - 1)) * static_cast<size_t>(picture.width) + static_cast<size_t>(std::clamp(atColumn, 0, picture.width - 1))];
          return (static_cast<uint32_t>(pixel & 0xF800) << 8) | (static_cast<uint32_t>(pixel & 0xE000) << 3) | (static_cast<uint32_t>(pixel & 0x07E0) << 5) | (static_cast<uint32_t>(pixel & 0x0600) >> 1) | (static_cast<uint32_t>(pixel & 0x001F) << 3) | (static_cast<uint32_t>(pixel & 0x001C) >> 2);
        };
        if (isEnlarged) {
          const float cu = u - 0.5f, cv = v - 0.5f;
          const int x0 = static_cast<int>(std::floor(cu)), y0 = static_cast<int>(std::floor(cv));
          const auto fx = static_cast<uint32_t>((cu - std::floor(cu)) * 16), fy = static_cast<uint32_t>((cv - std::floor(cv)) * 16);
          const uint32_t corners[4] = {full(x0, y0), full(x0 + 1, y0), full(x0, y0 + 1), full(x0 + 1, y0 + 1)}, weights[4] = {(16 - fx) * (16 - fy), fx * (16 - fy), (16 - fx) * fy, fx * fy};
          color = 0;
          for (int shift = 0; shift <= 16; shift += 8) {
            uint32_t sum = 128;
            for (int corner = 0; corner < 4; ++corner) sum += (corners[corner] >> shift & 255) * weights[corner];
            color |= std::min<uint32_t>(255, sum >> 8) << shift;
          }
        } else {
          color = full(column, row);
        }
      }
      painter->pixel(x, y, color, static_cast<uint8_t>(alpha), state.blend, clip);
    }
  }
  (void)stepY;
}

void Renderer::drawInlinePicture(Parser& parser, const Value& resources) {
  LargeVector<std::pair<Text, Value>> entries;
  while (!parser.isAtEnd()) {
    const Value key = parser.next(false);
    if (key.isOperator() && key.text() == "ID") break;
    if (!key.isName()) continue;
    entries.emplace_back(Text(key.text()), parser.next(false));
  }
  const Value dictionary = Value::dictionary(std::move(entries));
  const std::string_view rest = parser.rest();
  if (rest.empty()) return;
  const std::string_view data = rest.substr(1);
  // The end is a word between spaces. In unpacked data it can turn up by chance, but there the length is known.
  size_t length = 0;
  if (file.get(dictionary, "Filter", "F").isNull()) {
    const auto space = ColorSpace::read(file, file.get(dictionary, "ColorSpace", "CS"), resources);
    const bool isStencil = file.get(dictionary, "ImageMask", "IM").toBool();
    const int bits = (isStencil ? 1 : file.get(dictionary, "BitsPerComponent", "BPC").toInt(8)) * (isStencil || !space ? 1 : space->components);
    length = static_cast<size_t>((static_cast<int64_t>(std::max(0, file.get(dictionary, "Width", "W").toInt())) * bits + 7) / 8 * std::max(0, file.get(dictionary, "Height", "H").toInt()));
  }
  size_t end = std::min(length, data.size());
  for (;; ++end) {
    end = data.find("EI", end);
    if (end == std::string_view::npos) {
      parser.seek(parser.position() + rest.size());
      return;
    }
    const bool startsWell = end == 0 || isSpace(data[end - 1]) || end == length, endsWell = end + 2 >= data.size() || isSpace(data[end + 2]);
    if (!startsWell || !endsWell) continue;
    // What follows has to look like instructions.
    const std::string_view after = data.substr(std::min(end + 2, data.size()), 12);
    if (std::all_of(after.begin(), after.end(), [](char c) { return static_cast<unsigned char>(c) < 127 && (static_cast<unsigned char>(c) >= 32 || isSpace(c)); })) break;
  }
  drawPicture(dictionary, resources, data.substr(0, end));
  parser.seek(parser.position() + 1 + end + 2);
}

// ---- Text ----

std::shared_ptr<Font> Renderer::fontFor(const Value& reference, const Value& dictionary) {
  if (!dictionary.isDictionary()) return nullptr;
  const uint32_t number = reference.isReference() ? reference.objectNumber() : 0;
  if (number != 0) {
    if (const auto known = fonts.find(number); known != fonts.end()) {
      fontOrder.remove(number);
      fontOrder.push_front(number);
      return known->second;
    }
  }
  const std::shared_ptr<Font> font = Font::read(file, dictionary);
  if (number == 0) return font;
  fonts[number] = font;
  fontOrder.push_front(number);
  size_t bytes = 0;
  for (const auto& [key, item] : fonts) bytes += item->bytes();
  while (bytes > mostFontBytes && fontOrder.size() > 1) {
    bytes -= fonts[fontOrder.back()]->bytes();
    fonts.erase(fontOrder.back());
    fontOrder.pop_back();
  }
  return font;
}

void Renderer::showText(std::string_view text, int depth) {
  const std::shared_ptr<Font> font = state.font;
  if (!font) return;
  report->hasOtherFonts = report->hasOtherFonts || font->isSubstitute();
  const Clip clip = visible();
  const float pixels = std::abs(state.fontSize) * state.matrix.after(textMatrix).scale();
  for (size_t at = 0; at < text.size() && !file.cancelled;) {
    const Font::Letter letter = font->next(text.substr(at));
    at += static_cast<size_t>(letter.bytes);
    Matrix place = state.matrix.after(textMatrix).after({state.fontSize * state.stretch, 0, 0, state.fontSize, 0, state.rise});
    if (font->isVertical()) place = place.after({1, 0, 0, 1, -letter.width / 2, -0.88f});
    const float x = place.e, y = place.f, reach = pixels * 3 + 4;
    const bool isNear = x > static_cast<float>(clip.left) - reach && x < static_cast<float>(clip.right) + reach && y > static_cast<float>(clip.top) - reach && y < static_cast<float>(clip.bottom) + reach;
    if (font->isDrawn()) {
      const Value procedure = isNear && depth < deepest && state.textMode != 3 ? font->procedure(file, letter.code) : Value();
      if (procedure.isStream()) {
        const State before = state;
        const Matrix keptText = textMatrix, keptLine = lineMatrix;
        const LargeVector<Value> keptOperands = std::exchange(operands, {});
        const Path keptPath = std::exchange(path, {});
        const bool wasUncolored = isUncolored;
        const Bytes code = file.read(procedure, 256 * 1024);
        state.matrix = place.after(font->matrix());
        state.stroke = state.fill;
        run(std::string_view(reinterpret_cast<const char*>(code.data()), code.size()), font->resources().isDictionary() ? font->resources() : contentInfo.resources, depth + 1);
        state = before;
        textMatrix = keptText;
        lineMatrix = keptLine;
        operands = keptOperands;
        path = keptPath;
        isUncolored = wasUncolored;
      }
    } else if (isNear || state.textMode >= 4) {
      if (letter.glyph == 0 && letter.code != 32 && letter.width > 0) report->hasMissingLetters = true;
      drawLetter(*font, letter.glyph, place);
    }
    const float space = letter.code == 32 && letter.bytes == 1 ? state.wordSpace : 0;
    if (font->isVertical()) {
      textMatrix = textMatrix.after({1, 0, 0, 1, 0, -state.fontSize + state.letterSpace + space});
      continue;
    }
    textMatrix = textMatrix.after({1, 0, 0, 1, (letter.width * state.fontSize + state.letterSpace + space) * state.stretch, 0});
  }
}

const Renderer::Glyph* Renderer::glyphFor(const Font& font, uint32_t number, const Matrix& place, int phase) {
  const auto rounded = [](float value) { return static_cast<int16_t>(std::clamp(std::lround(value * 64), -32000L, 32000L)); };
  const GlyphKey key{font.number, number, rounded(place.a), rounded(place.b), rounded(place.c), rounded(place.d), static_cast<uint8_t>(phase)};
  if (const auto known = glyphs.find(key); known != glyphs.end()) {
    glyphOrder.splice(glyphOrder.begin(), glyphOrder, known->second.place);
    return &known->second.glyph;
  }
  Glyph glyph;
  Path shape, turned;
  if (font.outline(number, shape)) {
    turned.append(shape, {place.a, place.b, place.c, place.d, static_cast<float>(phase) / 4, 0});
    Point least, most;
    turned.bounds(least, most);
    glyph.left = static_cast<int>(std::floor(least.x));
    glyph.top = static_cast<int>(std::floor(least.y));
    glyph.width = static_cast<int>(std::ceil(most.x)) - glyph.left + 1;
    glyph.height = static_cast<int>(std::ceil(most.y)) - glyph.top + 1;
    if (glyph.width <= 0 || glyph.height <= 0 || glyph.width > 400 || glyph.height > 400) return nullptr;
    glyph.coverage = allocateLarge<uint8_t>(static_cast<size_t>(glyph.width) * static_cast<size_t>(glyph.height));
    if (!glyph.coverage) throw std::bad_alloc();
    Painter::cover(turned, glyph.left, glyph.top, glyph.width, glyph.height, glyph.coverage.get());
  }
  glyphBytes += static_cast<size_t>(glyph.width) * static_cast<size_t>(glyph.height) + 80;
  glyphOrder.push_front(key);
  const auto [entry, isNew] = glyphs.insert_or_assign(key, KeptGlyph{std::move(glyph), glyphOrder.begin()});
  while (glyphBytes > mostGlyphBytes && glyphOrder.size() > 1) {
    const auto oldest = glyphs.find(glyphOrder.back());
    glyphBytes -= static_cast<size_t>(oldest->second.glyph.width) * static_cast<size_t>(oldest->second.glyph.height) + 80;
    glyphs.erase(oldest);
    glyphOrder.pop_back();
  }
  return &entry->second.glyph;
}

void Renderer::drawLetter(const Font& font, uint32_t number, const Matrix& place) {
  const int mode = state.textMode;
  const bool isFilled = mode == 0 || mode == 2 || mode == 4 || mode == 6, isStroked = mode == 1 || mode == 2 || mode == 5 || mode == 6;
  constexpr float largestKept = 60;  // Pixels. Larger letters are rare and are drawn directly.
  const Clip clip = visible();
  const bool isPlain = isFilled && state.fill.pattern.isNull() && std::max(std::hypot(place.a, place.b), std::hypot(place.c, place.d)) < largestKept;
  if (isPlain) {
    const float left = std::floor(place.e);
    const int phase = std::clamp(static_cast<int>((place.e - left) * 4), 0, 3);
    if (const Glyph* const glyph = glyphFor(font, number, place, phase)) {
      if (glyph->coverage && !clip.isEmpty()) {
        painter->stamp(glyph->coverage.get(), static_cast<int>(left) + glyph->left, static_cast<int>(std::lround(place.f)) + glyph->top, glyph->width, glyph->height, glyph->width, {state.fill.color, toAlpha(state.fillAlpha), state.blend}, clip);
      }
      if (!isStroked && mode < 4) return;
    }
  }
  Path shape, turned;
  if (mode == 3 || !font.outline(number, shape)) return;
  turned.append(shape, place);
  if (isFilled && !isPlain) fillPath(turned, false);
  if (isStroked) strokePath(turned);
  if (mode >= 4) textClip.append(turned, {});
}

}  // namespace cyborg::pdf
