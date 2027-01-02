#include "PdfPaint.h"

#include <algorithm>
#include <cstring>

#include "../core/Rtos.h"
#include "FontLibrary.h"

namespace cyborg::pdf {

namespace {

constexpr float farAway = 24000;  // Pixels. FreeType counts in 64ths of them.
constexpr size_t mostPoints = 32000;

FT_Vector fixed(Point point, const Target& target) {
  return {static_cast<FT_Pos>(std::lround(std::clamp(point.x - static_cast<float>(target.left), -farAway, farAway) * 64)),
          static_cast<FT_Pos>(std::lround(std::clamp(point.y - static_cast<float>(target.top), -farAway, farAway) * 64))};
}

// Gathers points in the form FreeType wants them in.
struct Outline {
  LargeVector<FT_Vector> points;
  LargeVector<unsigned char> tags;
  LargeVector<unsigned short> ends;
  bool isOpen = false;

  void end() {
    if (isOpen && !points.empty()) ends.push_back(static_cast<unsigned short>(points.size() - 1));
    isOpen = false;
  }
  void add(FT_Vector point, unsigned char tag) {
    points.push_back(point);
    tags.push_back(tag);
  }
  FT_Outline_ view(bool isEvenOdd) {
    FT_Outline_ outline{};
    outline.n_contours = static_cast<decltype(outline.n_contours)>(ends.size());
    outline.n_points = static_cast<decltype(outline.n_points)>(points.size());
    outline.points = points.data();
    outline.tags = tags.data();
    outline.contours = reinterpret_cast<decltype(outline.contours)>(ends.data());
    outline.flags = isEvenOdd ? FT_OUTLINE_EVEN_ODD_FILL : FT_OUTLINE_NONE;
    return outline;
  }
};

uint32_t blended(uint32_t below, uint32_t above, Blend blend) {
  uint32_t result = 0;
  for (int shift = 0; shift <= 16; shift += 8) {
    const uint32_t b = below >> shift & 255, s = above >> shift & 255;
    uint32_t value = s;
    switch (blend) {
      case Blend::Normal:
        break;
      case Blend::Multiply:
        value = b * s / 255;
        break;
      case Blend::Screen:
        value = b + s - b * s / 255;
        break;
      case Blend::Darken:
        value = std::min(b, s);
        break;
      case Blend::Lighten:
        value = std::max(b, s);
        break;
      case Blend::Overlay:
        value = b < 128 ? 2 * b * s / 255 : 255 - 2 * (255 - b) * (255 - s) / 255;
        break;
    }
    result |= value << shift;
  }
  return result;
}

uint32_t toFull(uint16_t pixel) {
  const uint32_t red = pixel >> 11, green = pixel >> 5 & 63, blue = pixel & 31;
  return (red << 3 | red >> 2) << 16 | (green << 2 | green >> 4) << 8 | (blue << 3 | blue >> 2);
}

// Mixes two RGB565 pixels with the share of the second in 32nds.
inline uint16_t mixed(uint16_t below, uint16_t above, uint32_t share) {
  const uint32_t b = (below | static_cast<uint32_t>(below) << 16) & 0x07E0F81F, a = (above | static_cast<uint32_t>(above) << 16) & 0x07E0F81F;
  const uint32_t result = (b + ((a - b) * share >> 5)) & 0x07E0F81F;
  return static_cast<uint16_t>(result | result >> 16);
}

}  // namespace

uint16_t toFiveSixFive(uint32_t color) { return static_cast<uint16_t>((color >> 8 & 0xF800) | (color >> 5 & 0x07E0) | (color >> 3 & 0x001F)); }

bool Matrix::invert(Matrix& result) const {
  const float area = determinant();
  if (!(std::abs(area) > 1e-12f)) return false;
  result = {d / area, -b / area, -c / area, a / area, (c * f - d * e) / area, (b * e - a * f) / area};
  return true;
}

FT_Library fontLibrary() {
  static FT_Library library = [] {
    FT_Library made = nullptr;
    if (FT_Init_FreeType(&made) != 0) made = nullptr;
    return made;
  }();
  return library;
}

// ---- Paths ----

void Path::moveTo(Point point) {
  if (!steps.empty() && steps.back() == Step::Move) {
    points.back() = point;
    return;
  }
  steps.push_back(Step::Move);
  points.push_back(point);
}
void Path::lineTo(Point point) {
  if (points.empty()) return moveTo(point);
  steps.push_back(Step::Line);
  points.push_back(point);
}
void Path::curveTo(Point first, Point second, Point end) {
  if (points.empty()) moveTo(first);
  steps.push_back(Step::Curve);
  points.push_back(first);
  points.push_back(second);
  points.push_back(end);
}
void Path::close() {
  if (!steps.empty() && steps.back() != Step::Close) steps.push_back(Step::Close);
}

void Path::bounds(Point& least, Point& most) const {
  least = {1e9f, 1e9f};
  most = {-1e9f, -1e9f};
  for (const Point& point : points) {
    least = {std::min(least.x, point.x), std::min(least.y, point.y)};
    most = {std::max(most.x, point.x), std::max(most.y, point.y)};
  }
}

bool Path::isRectangle(Point& least, Point& most) const {
  if (points.size() < 4 || points.size() > 5 || (points.size() == 5 && (std::abs(points[4].x - points[0].x) > 0.01f || std::abs(points[4].y - points[0].y) > 0.01f))) return false;
  for (size_t index = 0; index < steps.size(); ++index) {
    if (steps[index] == Step::Curve || (steps[index] == Step::Move) != (index == 0)) return false;
  }
  for (size_t index = 0; index < 4; ++index) {
    const Point &from = points[index], &to = points[(index + 1) % 4], &after = points[(index + 2) % 4];
    const bool isLevel = std::abs(from.y - to.y) < 0.01f, isUpright = std::abs(from.x - to.x) < 0.01f;
    if (!isLevel && !isUpright) return false;
    if (isLevel && !isUpright && std::abs(to.x - after.x) > 0.01f) return false;
    if (isUpright && !isLevel && std::abs(to.y - after.y) > 0.01f) return false;
  }
  bounds(least, most);
  return true;
}

void Path::append(const Path& other, const Matrix& matrix) {
  steps.insert(steps.end(), other.steps.begin(), other.steps.end());
  points.reserve(points.size() + other.points.size());
  for (const Point& point : other.points) points.push_back(matrix.apply(point.x, point.y));
}

// ---- Coverage ----

void Painter::rasterOutline(FT_Outline_& outline, const Clip& clip, const Spans& spans) {
  struct Context {
    const Spans& spans;
    const Target& target;
    const Clip& clip;
  } context{spans, target, clip};
  FT_Raster_Params parameters{};
  parameters.source = &outline;
  parameters.flags = FT_RASTER_FLAG_AA | FT_RASTER_FLAG_DIRECT | FT_RASTER_FLAG_CLIP;
  parameters.user = &context;
  parameters.clip_box = {clip.left - target.left, clip.top - target.top, clip.right - target.left, clip.bottom - target.top};
  parameters.gray_spans = [](int y, int count, const FT_Span* list, void* user) {
    const auto& into = *static_cast<Context*>(user);
    y += into.target.top;
    if (y < into.clip.top || y >= into.clip.bottom) return;
    for (int index = 0; index < count; ++index) {
      const int from = std::max(list[index].x + into.target.left, into.clip.left), to = std::min(list[index].x + into.target.left + list[index].len, into.clip.right);
      if (to > from && list[index].coverage > 0) into.spans(from, y, to - from, list[index].coverage);
    }
  };
  if (fontLibrary()) FT_Outline_Render(fontLibrary(), &outline, &parameters);
}

void Painter::raster(const Path& path, bool isEvenOdd, const Clip& clip, const Spans& spans) {
  if (clip.isEmpty() || path.points.size() < 2) return;
  Point least, most;
  path.bounds(least, most);
  if (most.x < static_cast<float>(clip.left) || least.x > static_cast<float>(clip.right) || most.y < static_cast<float>(clip.top) || least.y > static_cast<float>(clip.bottom)) return;
  Outline outline;
  outline.points.reserve(std::min(path.points.size() + 8, mostPoints));
  outline.tags.reserve(std::min(path.points.size() + 8, mostPoints));
  size_t at = 0;
  const auto flush = [&] {
    outline.end();
    if (outline.points.size() > 2) {
      FT_Outline_ view = outline.view(isEvenOdd);
      rasterOutline(view, clip, spans);
    }
    outline = {};
  };
  for (const Path::Step step : path.steps) {
    switch (step) {
      case Path::Step::Move:
        outline.end();
        if (outline.points.size() > mostPoints / 2) flush();
        outline.add(fixed(path.points[at++], target), FT_CURVE_TAG_ON);
        outline.isOpen = true;
        break;
      case Path::Step::Line:
        if (!outline.isOpen) {  // Goes on after a closed part, from where that began.
          outline.isOpen = true;
        }
        outline.add(fixed(path.points[at++], target), FT_CURVE_TAG_ON);
        break;
      case Path::Step::Curve:
        outline.isOpen = true;
        outline.add(fixed(path.points[at++], target), FT_CURVE_TAG_CUBIC);
        outline.add(fixed(path.points[at++], target), FT_CURVE_TAG_CUBIC);
        outline.add(fixed(path.points[at++], target), FT_CURVE_TAG_ON);
        break;
      case Path::Step::Close:
        outline.end();
        break;
    }
    if (outline.points.size() >= mostPoints - 3) flush();
  }
  flush();
}

void Painter::fill(const Path& path, bool isEvenOdd, const Paint& paint, const Clip& clip) {
  Point least, most;
  if (path.isRectangle(least, most)) {
    // Thin rectangles are the lines of tables. They keep at least some presence.
    if (most.x - least.x < 0.6f || most.y - least.y < 0.6f) {
      Path wider;
      const float x = std::max(0.0f, 0.6f - (most.x - least.x)) / 2, y = std::max(0.0f, 0.6f - (most.y - least.y)) / 2;
      wider.moveTo({least.x - x, least.y - y});
      wider.lineTo({most.x + x, least.y - y});
      wider.lineTo({most.x + x, most.y + y});
      wider.lineTo({least.x - x, most.y + y});
      wider.close();
      return raster(wider, false, clip, [&](int x0, int y0, int length, uint8_t coverage) { span(x0, y0, length, coverage, paint, clip); });
    }
  }
  raster(path, isEvenOdd, clip, [&](int x, int y, int length, uint8_t coverage) { span(x, y, length, coverage, paint, clip); });
}

void Painter::cover(const Path& path, int left, int top, int width, int height, uint8_t* coverage) {
  Painter painter({nullptr, left, top, width, height});
  std::memset(coverage, 0, static_cast<size_t>(width) * static_cast<size_t>(height));
  painter.raster(path, false, painter.whole(), [&](int x, int y, int length, uint8_t value) { std::memset(coverage + static_cast<size_t>(y - top) * static_cast<size_t>(width) + (x - left), value, static_cast<size_t>(length)); });
}

// ---- Lines ----

namespace {

// Cuts a path into the dashes of a line. Curves become short straight pieces on the way.
Path dashed(const Path& path, const Stroke& stroke) {
  Path result;
  float total = 0;
  for (const float dash : stroke.dashes) total += dash;
  if (!(total > 0.05f)) return path;
  size_t number = 0;
  float left = 0;
  bool isOn = true;
  Point here, start;
  const auto restart = [&] {
    float skip = std::fmod(std::max(0.0f, stroke.dashStart), total * (stroke.dashes.size() % 2 == 0 ? 1.0f : 2.0f));
    number = 0;
    isOn = true;
    while (skip >= stroke.dashes[number % stroke.dashes.size()] && number < 1000) {
      skip -= stroke.dashes[number % stroke.dashes.size()];
      ++number;
      isOn = !isOn;
    }
    left = stroke.dashes[number % stroke.dashes.size()] - skip;
  };
  constexpr size_t mostDashes = 20000;
  const auto line = [&](Point to) {
    float length = std::hypot(to.x - here.x, to.y - here.y);
    while (length > left && result.points.size() < mostDashes) {
      const float share = length > 0 ? left / length : 0;
      here = {here.x + (to.x - here.x) * share, here.y + (to.y - here.y) * share};
      length -= left;
      isOn ? result.lineTo(here) : result.moveTo(here);
      isOn = !isOn;
      ++number;
      left = std::max(0.01f, stroke.dashes[number % stroke.dashes.size()]);
    }
    left -= length;
    here = to;
    if (isOn) result.lineTo(here);
  };
  size_t at = 0;
  for (const Path::Step step : path.steps) {
    if (step == Path::Step::Move) {
      here = start = path.points[at++];
      restart();
      result.moveTo(here);
    } else if (step == Path::Step::Line) {
      line(path.points[at++]);
    } else if (step == Path::Step::Curve) {
      const Point from = here, first = path.points[at], second = path.points[at + 1], end = path.points[at + 2];
      at += 3;
      const float size = std::hypot(first.x - from.x, first.y - from.y) + std::hypot(second.x - first.x, second.y - first.y) + std::hypot(end.x - second.x, end.y - second.y);
      const int pieces = std::clamp(static_cast<int>(size / 4), 2, 40);
      for (int piece = 1; piece <= pieces; ++piece) {
        const float t = static_cast<float>(piece) / static_cast<float>(pieces), u = 1 - t;
        line({u * u * u * from.x + 3 * u * u * t * first.x + 3 * u * t * t * second.x + t * t * t * end.x, u * u * u * from.y + 3 * u * u * t * first.y + 3 * u * t * t * second.y + t * t * t * end.y});
      }
    } else {
      line(start);
    }
  }
  return result;
}

}  // namespace

void Painter::strokeSpans(const Path& original, const Stroke& stroke, const Clip& clip, const Spans& given) {
  // Lines thinner than a pixel become fainter instead, but stay visible.
  const auto share = static_cast<uint32_t>(std::clamp(stroke.width, 0.45f, 1.0f) * 256);
  const Spans fainter = [&](int x, int y, int length, uint8_t coverage) { given(x, y, length, static_cast<uint8_t>(coverage * share >> 8)); };
  const Spans& spans = share < 256 ? fainter : given;
  if (clip.isEmpty() || original.isEmpty() || !fontLibrary()) return;
  Point least, most;
  original.bounds(least, most);
  const float width = std::max(stroke.width, 1.0f), reach = width * std::max(1.0f, stroke.join == 0 ? std::min(stroke.miterLimit, 10.0f) : 1.0f);
  if (most.x + reach < static_cast<float>(clip.left) || least.x - reach > static_cast<float>(clip.right) || most.y + reach < static_cast<float>(clip.top) || least.y - reach > static_cast<float>(clip.bottom)) return;
  const Path cut = stroke.dashes.empty() ? Path() : dashed(original, stroke);
  const Path& path = stroke.dashes.empty() ? original : cut;
  FT_Stroker stroker = nullptr;
  if (FT_Stroker_New(fontLibrary(), &stroker) != 0) return;
  const std::unique_ptr<FT_StrokerRec_, void (*)(FT_Stroker)> holder(stroker, FT_Stroker_Done);
  FT_Stroker_Set(stroker, std::max<FT_Fixed>(1, std::lround(width * 32)), stroke.cap == 1 ? FT_STROKER_LINECAP_ROUND : stroke.cap == 2 ? FT_STROKER_LINECAP_SQUARE : FT_STROKER_LINECAP_BUTT,
                 stroke.join == 1 ? FT_STROKER_LINEJOIN_ROUND : stroke.join == 2 ? FT_STROKER_LINEJOIN_BEVEL : FT_STROKER_LINEJOIN_MITER_FIXED, std::lround(std::clamp(stroke.miterLimit, 1.0f, 100.0f) * 65536));
  // One part at a time: many parts together would not fit into one outline.
  size_t at = 0;
  for (size_t index = 0; index < path.steps.size();) {
    if (path.steps[index] == Path::Step::Close) {
      ++index;
      continue;
    }
    size_t end = index + (path.steps[index] == Path::Step::Move ? 1 : 0);
    while (end < path.steps.size() && path.steps[end] != Path::Step::Move && path.steps[end] != Path::Step::Close) ++end;
    const bool isClosed = end < path.steps.size() && path.steps[end] == Path::Step::Close;
    FT_Stroker_Rewind(stroker);
    FT_Vector start = fixed(path.points[at], target);
    size_t used = at;
    if (path.steps[index] == Path::Step::Move) ++used;
    FT_Stroker_BeginSubPath(stroker, &start, !isClosed);
    bool hasLength = false;
    FT_Vector last = start;
    for (size_t step = index; step < end; ++step) {
      if (path.steps[step] == Path::Step::Line) {
        FT_Vector to = fixed(path.points[used++], target);
        hasLength = hasLength || to.x != last.x || to.y != last.y;
        FT_Stroker_LineTo(stroker, &to);
        last = to;
      } else if (path.steps[step] == Path::Step::Curve) {
        FT_Vector first = fixed(path.points[used], target), second = fixed(path.points[used + 1], target), to = fixed(path.points[used + 2], target);
        used += 3;
        hasLength = true;
        FT_Stroker_CubicTo(stroker, &first, &second, &to);
        last = to;
      }
    }
    if (!hasLength && stroke.cap != 0) {  // A dot.
      FT_Vector to{start.x + 1, start.y};
      FT_Stroker_LineTo(stroker, &to);
      hasLength = true;
    }
    at = used;
    index = isClosed ? end + 1 : end;
    if (!hasLength || FT_Stroker_EndSubPath(stroker) != 0) continue;
    FT_UInt points = 0, contours = 0;
    if (FT_Stroker_GetCounts(stroker, &points, &contours) != 0 || points == 0 || points > mostPoints || contours > mostPoints) continue;
    Outline outline;
    outline.points.resize(points);
    outline.tags.resize(points);
    outline.ends.resize(contours);
    FT_Outline_ view = outline.view(false);
    view.n_points = 0;
    view.n_contours = 0;
    FT_Stroker_Export(stroker, &view);
    rasterOutline(view, clip, spans);
  }
}

void Painter::stroke(const Path& path, const Stroke& stroke, const Paint& paint, const Clip& clip) {
  strokeSpans(path, stroke, clip, [&](int x, int y, int length, uint8_t coverage) { span(x, y, length, coverage, paint, clip); });
}

// ---- Clipping ----

void Painter::intersect(Clip& clip, const Path& path, const Stroke& stroke) {
  if (clip.isEmpty()) return;
  auto mask = std::make_shared<Mask>();
  const size_t bytes = static_cast<size_t>(target.width) * static_cast<size_t>(target.height);
  mask->values = allocateLarge<uint8_t>(bytes);
  if (!mask->values) throw std::bad_alloc();
  std::memset(mask->values.get(), 0, bytes);
  strokeSpans(path, stroke, clip, [&](int x, int y, int length, uint8_t coverage) {
    if (y < clip.top || y >= clip.bottom) return;
    const size_t row = static_cast<size_t>(y - target.top) * static_cast<size_t>(target.width);
    for (int at = std::max(x, clip.left); at < std::min(x + length, clip.right); ++at) {
      const size_t index = row + static_cast<size_t>(at - target.left);
      const uint32_t before = clip.mask ? clip.mask->values[index] : 255;
      mask->values[index] = static_cast<uint8_t>(std::max<uint32_t>(mask->values[index], coverage * before / 255));
    }
  });
  clip.mask = std::move(mask);
}

void Painter::intersect(Clip& clip, const Path& path, bool isEvenOdd) {
  Point least, most;
  if (path.isEmpty()) {
    clip.right = clip.left;
    return;
  }
  const bool isRectangle = path.isRectangle(least, most);
  if (!isRectangle) path.bounds(least, most);
  const auto limit = [](float value) { return static_cast<int>(std::clamp(value, -1.0e8f, 1.0e8f)); };
  // A rectangle may cut through pixels. Rounding keeps neighbours apart that share an edge.
  clip.left = std::max(clip.left, limit(isRectangle ? std::floor(least.x + 0.25f) : std::floor(least.x)));
  clip.top = std::max(clip.top, limit(isRectangle ? std::floor(least.y + 0.25f) : std::floor(least.y)));
  clip.right = std::min(clip.right, limit(isRectangle ? std::ceil(most.x - 0.25f) : std::ceil(most.x)));
  clip.bottom = std::min(clip.bottom, limit(isRectangle ? std::ceil(most.y - 0.25f) : std::ceil(most.y)));
  if (clip.isEmpty() || isRectangle) return;
  auto mask = std::make_shared<Mask>();
  const size_t bytes = static_cast<size_t>(target.width) * static_cast<size_t>(target.height);
  mask->values = allocateLarge<uint8_t>(bytes);
  if (!mask->values) throw std::bad_alloc();
  std::memset(mask->values.get(), 0, bytes);
  raster(path, isEvenOdd, clip, [&](int x, int y, int length, uint8_t coverage) {
    const size_t start = static_cast<size_t>(y - target.top) * static_cast<size_t>(target.width) + static_cast<size_t>(x - target.left);
    for (size_t index = start; index < start + static_cast<size_t>(length); ++index) {
      const uint32_t before = clip.mask ? clip.mask->values[index] : 255;
      mask->values[index] = static_cast<uint8_t>(std::max<uint32_t>(mask->values[index], coverage * before / 255));
    }
  });
  clip.mask = std::move(mask);
}

void Painter::intersect(Clip& clip, const std::function<uint8_t(int x, int y)>& coverage) {
  if (clip.isEmpty()) return;
  auto mask = std::make_shared<Mask>();
  const size_t bytes = static_cast<size_t>(target.width) * static_cast<size_t>(target.height);
  mask->values = allocateLarge<uint8_t>(bytes);
  if (!mask->values) throw std::bad_alloc();
  std::memset(mask->values.get(), 0, bytes);
  for (int y = clip.top; y < clip.bottom; ++y) {
    for (int x = clip.left; x < clip.right; ++x) {
      const size_t index = static_cast<size_t>(y - target.top) * static_cast<size_t>(target.width) + static_cast<size_t>(x - target.left);
      mask->values[index] = static_cast<uint8_t>(coverage(x, y) * (clip.mask ? clip.mask->values[index] : 255) / 255);
    }
  }
  clip.mask = std::move(mask);
}

// ---- Pixels ----

void Painter::pixel(int x, int y, uint32_t color, uint8_t alpha, Blend blend, const Clip& clip) {
  if (x < clip.left || x >= clip.right || y < clip.top || y >= clip.bottom) return;
  const size_t index = static_cast<size_t>(y - target.top) * static_cast<size_t>(target.width) + static_cast<size_t>(x - target.left);
  uint32_t share = alpha;
  if (clip.mask) share = share * clip.mask->values[index] / 255;
  if (share == 0) return;
  uint16_t& below = target.pixels[index];
  if (blend != Blend::Normal) color = blended(toFull(below), color, blend);
  const uint16_t above = toFiveSixFive(color);
  below = share >= 252 ? above : mixed(below, above, (share + 4) >> 3);
}

void Painter::span(int x, int y, int length, uint8_t coverage, const Paint& paint, const Clip& clip) {
  const int from = std::max(x, clip.left), to = std::min(x + length, clip.right);
  if (y < clip.top || y >= clip.bottom || from >= to) return;
  const uint32_t share = static_cast<uint32_t>(coverage) * paint.alpha / 255;
  if (paint.shade || paint.blend != Blend::Normal || clip.mask) {
    for (int at = from; at < to; ++at) {
      uint32_t color = paint.color;
      if (paint.shade && !(*paint.shade)(at, y, color)) continue;
      pixel(at, y, color, static_cast<uint8_t>(share), paint.blend, clip);
    }
    return;
  }
  uint16_t* row = target.pixels + static_cast<size_t>(y - target.top) * static_cast<size_t>(target.width) - target.left;
  const uint16_t above = toFiveSixFive(paint.color);
  if (share >= 252) {
    std::fill(row + from, row + to, above);
  } else if (const uint32_t part = (share + 4) >> 3; part > 0) {
    for (int at = from; at < to; ++at) row[at] = mixed(row[at], above, part);
  }
}

void Painter::stamp(const uint8_t* coverage, int x, int y, int width, int height, int stride, const Paint& paint, const Clip& clip) {
  const int top = std::max(y, clip.top), bottom = std::min(y + height, clip.bottom), left = std::max(x, clip.left), right = std::min(x + width, clip.right);
  const bool isPlain = !paint.shade && paint.blend == Blend::Normal && !clip.mask;
  const uint16_t above = toFiveSixFive(paint.color);
  for (int row = top; row < bottom; ++row) {
    const uint8_t* from = coverage + static_cast<ptrdiff_t>(row - y) * stride - x;
    uint16_t* to = target.pixels + static_cast<size_t>(row - target.top) * static_cast<size_t>(target.width) - target.left;
    for (int column = left; column < right; ++column) {
      const uint32_t value = from[column];
      if (value == 0) continue;
      const uint32_t share = paint.alpha == 255 ? value : value * paint.alpha / 255;
      if (isPlain) {
        to[column] = share >= 252 ? above : mixed(to[column], above, (share + 4) >> 3);
        continue;
      }
      uint32_t color = paint.color;
      if (paint.shade && !(*paint.shade)(column, row, color)) continue;
      pixel(column, row, color, static_cast<uint8_t>(share), paint.blend, clip);
    }
  }
}

}  // namespace cyborg::pdf
