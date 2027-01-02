#include <algorithm>
#include <cmath>

#include "../../ui/Fonts.h"
#include "../ScriptSession.h"

namespace cyborg {

namespace {

struct Face {
  const char* name;
  const lv_font_t* font;
};
const Face faces[] = {{"small", fonts::caption}, {"medium", fonts::body}, {"large", fonts::title}, {"huge", &cyborg_text_40}, {"mono", fonts::mono}, {"digits", fonts::numberLarge}, {"clock", fonts::clock}, {"icons", fonts::iconLarge}};
constexpr const char* faceNames = "small, medium, large, huge, mono, digits, clock, icons";

const lv_font_t* fontNamed(const CommandCall& call, size_t index) {
  const std::string name = call.text(index, "medium");
  for (const Face& face : faces) {
    if (name == face.name) return face.font;
  }
  throw ScriptError{ScriptValueError, "there is no size " + name + "; use " + faceNames};
}

float real(const CommandCall& call, size_t index) { return static_cast<float>(call.number(index)); }
int whole(const CommandCall& call, size_t index) { return static_cast<int>(std::clamp(call.number(index), -20000.0, 20000.0)); }
int thickness(const CommandCall& call, size_t index) { return static_cast<int>(std::clamp<long long>(call.integer(index, 1), 1, 100)); }

std::vector<Vec2> cornersIn(const CommandCall& call, size_t index) {
  std::vector<Vec2> corners;
  const ScriptValue list = call.value(index);
  if (scriptTypeOf(list) == ScriptList) {
    for (size_t position = 0; position < scriptCount(list) && position < 200; ++position) {
      const ScriptValue point = scriptItem(list, position);
      if (!point || scriptTypeOf(point) != ScriptList || scriptCount(point) != 2) break;
      corners.push_back({static_cast<float>(scriptNumber(scriptItem(point, 0))), static_cast<float>(scriptNumber(scriptItem(point, 1)))});
    }
  }
  if (corners.size() < 2) throw ScriptError{ScriptValueError, "points must be a list such as [(10, 10), (50, 90), (90, 10)]"};
  return corners;
}

// Any shape, also with dents: every row is filled between the edges it crosses.
void fillShape(const Painter& painter, const std::vector<Vec2>& corners, uint16_t color) {
  float top = corners[0].y, bottom = corners[0].y;
  for (const Vec2& corner : corners) top = std::min(top, corner.y), bottom = std::max(bottom, corner.y);
  std::vector<float> crossings;
  for (int y = std::max(0, static_cast<int>(top)); y <= std::min(painter.height() - 1, static_cast<int>(bottom)); ++y) {
    const float middle = static_cast<float>(y) + 0.5f;
    crossings.clear();
    for (size_t index = 0; index < corners.size(); ++index) {
      const Vec2 from = corners[index], to = corners[(index + 1) % corners.size()];
      if ((from.y <= middle) != (to.y <= middle)) crossings.push_back(from.x + (middle - from.y) * (to.x - from.x) / (to.y - from.y));
    }
    std::sort(crossings.begin(), crossings.end());
    for (size_t index = 0; index + 1 < crossings.size(); index += 2) {
      const int left = std::max(0, static_cast<int>(std::lround(crossings[index]))), right = std::min(painter.width(), static_cast<int>(std::lround(crossings[index + 1])));
      if (right > left) std::fill(painter.row(y) + left, painter.row(y) + right, color);
    }
  }
}

DecodedImage& imageOf(CommandCall& call, uint32_t number) {
  const auto known = call.session.images.find(number);
  if (known == call.session.images.end()) throw ScriptError{ScriptValueError, "the image has been released"};
  return *known->second;
}

void loadImage(CommandCall& call) {
  ScriptSession& session = call.session;
  const auto image = std::make_shared<DecodedImage>();
  std::atomic<bool> cancelled{false};
  ImageOptions options;
  const long long width = call.integer(1, 0), height = call.integer(2, 0);
  options.maximumPixels = width > 0 && height > 0 ? static_cast<size_t>(std::clamp<long long>(width * height * 2, 1000, 600000)) : 410 * 502;
  options.background = Sprite::transparent;
  ImageError error = ImageError::None;
  if (scriptTypeOf(call.value(0)) == ScriptBytes) {
    size_t length = 0;
    const char* data = scriptText(call.value(0), &length);
    session.onJobs(session.system.workJobs, [&] {
      MemorySource source(data, length);
      error = decodeImage(source, *image, cancelled, options);
    });
  } else {
    const std::string path = session.pathOf(call.text(0), false);
    session.onFiles([&] {
      FileSource source(session.system.files.open(path));
      error = source ? decodeImage(source, *image, cancelled, options) : ImageError::NotFound;
    });
  }
  if (error != ImageError::None) throw ScriptError{ScriptOsError, describe(error)};
  if (session.images.size() >= 64) throw ScriptError{ScriptMemoryError, "too many images"};
  session.images[session.nextObject] = image;
  call.giveObject("Image", session.nextObject++);
}

void drawImage(CommandCall& call) {
  const DecodedImage& image = imageOf(call, call.objectOf(0, "Image"));
  const Painter painter = call.session.canvas();
  const int x = whole(call, 1), y = whole(call, 2);
  int width = static_cast<int>(call.integer(3, 0)), height = static_cast<int>(call.integer(4, 0));
  if (width <= 0 && height <= 0) width = image.width, height = image.height;
  if (width <= 0) width = image.width * height / image.height;
  if (height <= 0) height = image.height * width / image.width;
  width = std::clamp(width, 1, 4000);
  height = std::clamp(height, 1, 4000);
  const int64_t stepX = (static_cast<int64_t>(image.width) << 16) / width;
  const int left = std::max(0, x), right = std::min(painter.width(), x + width);
  for (int row = std::max(0, y); row < std::min(painter.height(), y + height); ++row) {
    const uint16_t* source = image.pixels.get() + static_cast<size_t>((static_cast<int64_t>(row - y) * image.height) / height) * image.width;
    uint16_t* target = painter.row(row);
    int64_t position = stepX * (left - x);
    for (int column = left; column < right; ++column, position += stepX) {
      const uint16_t pixel = source[position >> 16];
      if (pixel != Sprite::transparent) target[column] = pixel;
    }
  }
}

const CommandRegistration display({"display", "A picture of its own for the script, in pixels from the top left. Nothing is seen before show().", true, {
    {"width", "", "Width of the picture.", [](CommandCall& call) { call.give(call.session.stageWidth()); }},
    {"height", "", "Height of the picture.", [](CommandCall& call) { call.give(call.session.stageHeight()); }},
    {"show", "", "Puts everything drawn so far on the screen, and runs functions that wait for events.",
     [](CommandCall& call) {
       call.session.present();
       call.wait(0);
     }},
    {"clear", "color=black", "Fills the whole picture.", [](CommandCall& call) { call.session.canvas().clear(rgb(call.color(0, 0))); }},
    {"pixel", "x, y, color=white", "Sets one pixel.", [](CommandCall& call) { call.session.canvas().dot(whole(call, 0), whole(call, 1), rgb(call.color(2, 0xFFFFFF))); }},
    {"get_pixel", "x, y", "The colour of a pixel as 0xRRGGBB.",
     [](CommandCall& call) {
       const Painter painter = call.session.canvas();
       const int x = whole(call, 0), y = whole(call, 1);
       if (x < 0 || y < 0 || x >= painter.width() || y >= painter.height()) return;
       const uint32_t value = painter.row(y)[x];
       call.give((value >> 11) * 255 / 31 << 16 | ((value >> 5) & 63) * 255 / 63 << 8 | (value & 31) * 255 / 31);
     }},
    {"line", "x0, y0, x1, y1, color=white, thickness=1", "Draws a line.",
     [](CommandCall& call) { call.session.canvas().line(real(call, 0), real(call, 1), real(call, 2), real(call, 3), rgb(call.color(4, 0xFFFFFF)), thickness(call, 5)); }},
    {"rect", "x, y, width, height, color=white, thickness=1", "Draws the outline of a rectangle.",
     [](CommandCall& call) { call.session.canvas().drawBox(whole(call, 0), whole(call, 1), whole(call, 2), whole(call, 3), rgb(call.color(4, 0xFFFFFF)), thickness(call, 5)); }},
    {"fill_rect", "x, y, width, height, color=white, radius=0", "Draws a filled rectangle, with round corners if a radius is given.",
     [](CommandCall& call) {
       Painter painter = call.session.canvas();
       const uint16_t color = rgb(call.color(4, 0xFFFFFF));
       const int radius = static_cast<int>(call.integer(5, 0));
       radius > 0 ? painter.fillRounded(whole(call, 0), whole(call, 1), whole(call, 2), whole(call, 3), radius, color) : painter.fillBox(whole(call, 0), whole(call, 1), whole(call, 2), whole(call, 3), color);
     }},
    {"circle", "x, y, radius, color=white, thickness=1", "Draws a circle around a point.",
     [](CommandCall& call) { call.session.canvas().drawCircle(real(call, 0), real(call, 1), std::clamp(real(call, 2), 0.0f, 2000.0f), rgb(call.color(3, 0xFFFFFF)), thickness(call, 4)); }},
    {"fill_circle", "x, y, radius, color=white", "Draws a filled circle.",
     [](CommandCall& call) { call.session.canvas().fillCircle(real(call, 0), real(call, 1), std::clamp(real(call, 2), 0.0f, 2000.0f), rgb(call.color(3, 0xFFFFFF))); }},
    {"polygon", "points, color=white, thickness=1", "Joins the points of a list such as [(10, 10), (50, 90), (90, 10)] to a closed shape.",
     [](CommandCall& call) {
       const std::vector<Vec2> corners = cornersIn(call, 0);
       Painter painter = call.session.canvas();
       for (size_t index = 0; index < corners.size(); ++index) painter.line(corners[index], corners[(index + 1) % corners.size()], rgb(call.color(1, 0xFFFFFF)), thickness(call, 2));
     }},
    {"fill_polygon", "points, color=white", "Fills a shape given by its corners.", [](CommandCall& call) { fillShape(call.session.canvas(), cornersIn(call, 0), rgb(call.color(1, 0xFFFFFF))); }},
    {"text", "content, x, y, color=white, size=\"medium\", align=\"left\"", "Writes text; y is its upper edge. Sizes: small, medium, large, huge, mono, digits, clock, icons. Align: left, center, right.",
     [](CommandCall& call) {
       const std::string side = call.text(5, "left");
       const Align align = side == "center" ? Align::Center : side == "right" ? Align::Right : Align::Left;
       const lv_font_t* font = fontNamed(call, 4);
       int y = whole(call, 2);
       const std::string content = call.anyText(0);
       for (size_t at = 0; at <= content.size();) {
         const size_t end = std::min(content.find('\n', at), content.size());
         call.session.canvas().text(whole(call, 1), y, content.substr(at, end - at), font, rgb(call.color(3, 0xFFFFFF)), align);
         y += lv_font_get_line_height(font);
         at = end + 1;
       }
     }},
    {"text_width", "content, size=\"medium\"", "How wide a text would be.", [](CommandCall& call) { call.give(Painter::textWidth(call.anyText(0), fontNamed(call, 1))); }},
    {"text_height", "size=\"medium\"", "The height of a line of text.", [](CommandCall& call) { call.give(static_cast<int>(lv_font_get_line_height(fontNamed(call, 0)))); }},
    {"load_image", "source, width=0, height=0", "Reads a JPEG, PNG, BMP, GIF or WebP picture from a file, or from bytes. With a size, large pictures are shrunk while they are read.", loadImage},
    {"image", "image, x, y, width=0, height=0", "Draws an image, scaled if a size is given.", drawImage},
    {"rgb", "red, green, blue", "Mixes a colour from parts between 0 and 255.",
     [](CommandCall& call) { call.give(static_cast<uint32_t>(call.integer(0, 0, 255) << 16 | call.integer(1, 0, 255) << 8 | call.integer(2, 0, 255))); }},
    {"mix", "first, second, share", "A colour between two others; share goes from 0 to 1.",
     [](CommandCall& call) {
       const uint32_t first = call.color(0), second = call.color(1);
       const double share = std::clamp(call.number(2), 0.0, 1.0);
       uint32_t result = 0;
       for (int shift = 0; shift < 24; shift += 8) result |= static_cast<uint32_t>(std::lround(((first >> shift) & 255) * (1 - share) + ((second >> shift) & 255) * share)) << shift;
       call.give(result);
     }},
    {"scale", "pixels=1", "Makes every pixel of the picture 1 to 4 screen pixels wide, which is quicker for games. Clears the picture.", [](CommandCall& call) { call.session.setCanvasScale(static_cast<int>(call.integer(0, 1, 4))); }},
    {"fullscreen", "on=True", "Hides the title and the status bar. The back button still works.",
     [](CommandCall& call) {
       const bool isFull = call.flag(0, true);
       call.session.onStage([isFull](ScriptStage& stage) { stage.setFullscreen(isFull); });
     }},
    {"orientation", "name=None", "Holds the picture \"portrait\" or \"landscape\"; None follows the watch again.",
     [](CommandCall& call) {
       const std::string name = call.text(0, "");
       if (!name.empty() && name != "portrait" && name != "landscape") throw ScriptError{ScriptValueError, "name must be \"portrait\" or \"landscape\""};
       call.session.onStage([&](ScriptStage& stage) { stage.setOrientation(name.empty() ? OrientationLock::None : name == "portrait" ? OrientationLock::Portrait : OrientationLock::Landscape); });
     }},
    {"on_resize", "function", "Calls function(width, height) when the screen turns. The picture is empty then.",
     [](CommandCall& call) {
       call.session.releaseLater(call.session.resizeCallback);
       call.session.resizeCallback = call.function(0);
     }},
}});

const CommandRegistration image({"Image", "A picture in memory, from display.load_image().", false, {
    {"width", "", "Width in pixels.", [](CommandCall& call) { call.give(imageOf(call, call.object).width); }},
    {"height", "", "Height in pixels.", [](CommandCall& call) { call.give(imageOf(call, call.object).height); }},
    {"release", "", "Frees its memory now instead of when it is no longer used.", [](CommandCall& call) { call.session.images.erase(call.object); }},
}, [](ScriptSession& session, uint32_t object) { session.images.erase(object); }});

}  // namespace

}  // namespace cyborg
