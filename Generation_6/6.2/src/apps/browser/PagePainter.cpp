#include "PagePainter.h"

#include <algorithm>

#include "../../config/Icons.h"
#include "../../ui/Theme.h"
#include "WebFonts.h"

namespace cyborg {

using web::ComputedStyle;
using web::Fragment;
using web::NodeId;

namespace {

lv_opa_t toOpacity(int percent) { return static_cast<lv_opa_t>(std::clamp(percent, 0, 100) * 255 / 100); }

uint32_t mix(uint32_t first, uint32_t second, int percent) {
  uint32_t result = 0;
  for (int shift = 0; shift < 24; shift += 8) {
    const int a = (first >> shift) & 0xFF, b = (second >> shift) & 0xFF;
    result |= static_cast<uint32_t>(a + (b - a) * percent / 100) << shift;
  }
  return result;
}

bool cross(lv_area_t& result, const lv_area_t& first, const lv_area_t& second) {
  result = {std::max(first.x1, second.x1), std::max(first.y1, second.y1), std::min(first.x2, second.x2), std::min(first.y2, second.y2)};
  return result.x1 <= result.x2 && result.y1 <= result.y2;
}

lv_area_t inset(const lv_area_t& area, int amount) { return {area.x1 + amount, area.y1 + amount, area.x2 - amount, area.y2 - amount}; }

// Cuts a text that does not fit and marks it with dots.
std::string fitted(uint8_t face, std::string text, int room) {
  if (textWidth(face, text) <= room) return text;
  const int dots = textWidth(face, "…");
  int width = 0;
  size_t at = 0;
  while (at < text.size()) {
    size_t next = at;
    width += WebFonts::instance().widthOf(face, web::nextCodePoint(text, next));
    if (width + dots > room) break;
    at = next;
  }
  return text.substr(0, at) + "…";
}

}  // namespace

int textWidth(uint8_t face, std::string_view text) {
  int width = 0;
  for (size_t at = 0; at < text.size();) width += WebFonts::instance().widthOf(face, web::nextCodePoint(text, at));
  return width;
}

bool PagePainter::isPressed(NodeId node) const {
  if (pressed == web::noNode) return false;
  for (NodeId at = node; at != web::noNode; at = document[at].parent) {
    if (at == pressed) return true;
  }
  return false;
}

void PagePainter::write(lv_layer_t* layer, uint8_t face, uint32_t textColor, uint8_t opacity, const std::string& text, int x, int y, const lv_area_t* clip, uint8_t decoration) const {
  if (text.empty()) return;
  lv_draw_label_dsc_t label;
  lv_draw_label_dsc_init(&label);
  label.font = WebFonts::instance().fontOf(face);
  label.color = color(textColor);
  label.opa = toOpacity(opacity);
  label.text = text.c_str();
  label.text_local = true;
  label.text_static = false;
  label.flag = LV_TEXT_FLAG_EXPAND;
  label.decor = static_cast<lv_text_decor_t>((decoration & web::decorationUnderline ? LV_TEXT_DECOR_UNDERLINE : 0) |
                                             (decoration & web::decorationLineThrough ? LV_TEXT_DECOR_STRIKETHROUGH : 0));
  const lv_area_t area = {x, y, x + 8000, y + lv_font_get_line_height(label.font) - 1};
  const lv_area_t before = layer->_clip_area;
  if (clip && !cross(layer->_clip_area, before, *clip)) {
    layer->_clip_area = before;
    return;
  }
  lv_draw_label(layer, &label, &area);
  layer->_clip_area = before;
}

void PagePainter::drawText(lv_layer_t* layer, size_t index, int left, int top) const {
  const Fragment& fragment = layout.fragments[index];
  const ComputedStyle& style = layout.styles[fragment.style];
  const WebFonts& fonts = WebFonts::instance();
  const int x = left + fragment.x, y = top + fragment.y;
  const std::string text = fragment.kind == Fragment::Kind::Text ? web::visibleText(fragment, style) : std::string(fragment.text);

  lv_draw_rect_dsc_t box;
  lv_draw_rect_dsc_init(&box);
  if (fragment.backdrop != 0) {
    const ComputedStyle& behind = layout.styles[fragment.backdrop];
    const lv_area_t area = {x - 3, y, x + fragment.width + 2, y + fragment.height - 1};
    if (behind.hasBackground) {
      box.bg_color = color(behind.background);
      box.radius = std::min<int>(behind.radius, 8);
      lv_draw_rect(layer, &box, &area);
    }
    if (behind.border[web::Bottom] > 0) {
      const lv_area_t line = {x, area.y2, x + fragment.width - 1, area.y2 + std::min<int>(behind.border[web::Bottom], 3) - 1};
      box.bg_color = color(behind.hasBorderColor ? behind.borderColor : behind.color);
      box.radius = 0;
      lv_draw_rect(layer, &box, &line);
    }
  }
  if (isPressed(fragment.node)) {
    box.bg_color = Theme::instance().accent();
    box.bg_opa = LV_OPA_40;
    box.radius = 4;
    const lv_area_t area = {x - 3, y - 1, x + fragment.width + 2, y + fragment.height};
    lv_draw_rect(layer, &box, &area);
  }

  bool hasMarks = false;
  if (matches) {
    const auto compare = [](const web::TextMatch& match, uint32_t number) { return match.fragment < number; };
    for (auto match = std::lower_bound(matches->begin(), matches->end(), static_cast<uint32_t>(index), compare); match != matches->end() && match->fragment == index; ++match) {
      const int from = textWidth(fragment.face, std::string_view(text).substr(0, match->start));
      const int width = textWidth(fragment.face, std::string_view(text).substr(match->start, match->end - match->start));
      box.bg_color = match->number == currentMatch ? Theme::instance().accent() : color(0xFFE066);
      box.bg_opa = LV_OPA_COVER;
      box.radius = 3;
      const lv_area_t area = {x + from - 1, y, x + from + width, y + fragment.height - 1};
      lv_draw_rect(layer, &box, &area);
      hasMarks = true;
      write(layer, fragment.face, style.color, style.opacity, text, x, y, nullptr, style.decoration);
      write(layer, fragment.face, 0x000000, 100, text.substr(match->start, match->end - match->start), x + from, y);
    }
  }
  if (hasMarks) return;
  write(layer, fragment.face, style.color, style.opacity, text, x, y, nullptr, style.decoration);
  if (fonts.looksBold(fragment.face, style)) write(layer, fragment.face, style.color, style.opacity, text, x + 1, y);
}

void PagePainter::drawBox(lv_layer_t* layer, const Fragment& fragment, const ComputedStyle& style, const lv_area_t& area) const {
  lv_draw_rect_dsc_t box;
  lv_draw_rect_dsc_init(&box);
  const int radius = std::min<int>({style.radius, fragment.width / 2, fragment.height / 2});
  const int least = std::min({style.border[0], style.border[1], style.border[2], style.border[3]}), most = std::max({style.border[0], style.border[1], style.border[2], style.border[3]});
  const lv_color_t lineColor = color(style.hasBorderColor ? style.borderColor : style.color);
  box.bg_color = color(style.background);
  box.bg_opa = style.hasBackground ? toOpacity(style.opacity) : static_cast<lv_opa_t>(LV_OPA_TRANSP);
  box.radius = radius;
  if (most > 0 && least == most) {
    box.border_color = lineColor;
    box.border_width = most;
    box.border_opa = toOpacity(style.opacity);
  }
  if (box.bg_opa > 0 || box.border_width > 0) lv_draw_rect(layer, &box, &area);
  if (most == 0 || least == most) return;
  box = {};
  lv_draw_rect_dsc_init(&box);
  box.bg_color = lineColor;
  box.bg_opa = toOpacity(style.opacity);
  const auto draw = [&](const lv_area_t& line) { lv_draw_rect(layer, &box, &line); };
  if (style.border[web::Top] > 0) draw({area.x1, area.y1, area.x2, area.y1 + style.border[web::Top] - 1});
  if (style.border[web::Bottom] > 0) draw({area.x1, area.y2 - style.border[web::Bottom] + 1, area.x2, area.y2});
  if (style.border[web::Left] > 0) draw({area.x1, area.y1, area.x1 + style.border[web::Left] - 1, area.y2});
  if (style.border[web::Right] > 0) draw({area.x2 - style.border[web::Right] + 1, area.y1, area.x2, area.y2});
}

void PagePainter::drawPicture(lv_layer_t* layer, const Fragment& fragment, const ComputedStyle& style, const lv_area_t& area) const {
  const PageContent::Picture picture = content.pictureOf(fragment.node);
  if (picture.state == PageContent::PictureState::Ready && picture.image) {
    lv_draw_image_dsc_t image;
    lv_draw_image_dsc_init(&image);
    image.src = picture.image;
    image.opa = toOpacity(style.opacity);
    const int width = picture.image->header.w, height = picture.image->header.h;
    lv_area_t place = {area.x1, area.y1, area.x1 + width - 1, area.y1 + height - 1};
    if (width != fragment.width || height != fragment.height) {
      image.scale_x = std::max(1, static_cast<int>(static_cast<int64_t>(fragment.width) * LV_SCALE_NONE / width));
      image.scale_y = std::max(1, static_cast<int>(static_cast<int64_t>(fragment.height) * LV_SCALE_NONE / height));
      image.pivot = {0, 0};
    }
    const lv_area_t before = layer->_clip_area;
    if (cross(layer->_clip_area, before, area)) lv_draw_image(layer, &image, &place);
    layer->_clip_area = before;
    if (!isPressed(fragment.node)) return;
    lv_draw_rect_dsc_t shade;
    lv_draw_rect_dsc_init(&shade);
    shade.bg_color = Theme::instance().accent();
    shade.bg_opa = LV_OPA_30;
    lv_draw_rect(layer, &shade, &area);
    return;
  }
  const uint32_t frame = mix(layout.background, style.color, 25);
  lv_draw_rect_dsc_t box;
  lv_draw_rect_dsc_init(&box);
  box.bg_color = color(mix(layout.background, style.color, isPressed(fragment.node) ? 30 : 7));
  box.border_color = color(frame);
  box.border_width = 1;
  box.radius = 6;
  lv_draw_rect(layer, &box, &area);
  const std::string_view description = web::trimmed(document.attributeOr(fragment.node, web::Name::alt));
  const bool isFailed = picture.state == PageContent::PictureState::Failed || picture.state == PageContent::PictureState::Off;
  if (fragment.width < 30 || fragment.height < 24) return;
  lv_draw_label_dsc_t icon;
  lv_draw_label_dsc_init(&icon);
  icon.font = fonts::iconSmall;
  icon.color = color(mix(layout.background, style.color, 55));
  icon.text = isFailed ? icons::photoOff : icons::photo;
  if (description.empty() || fragment.width < 90) {
    icon.align = LV_TEXT_ALIGN_CENTER;
    const int middle = (area.y1 + area.y2) / 2;
    const lv_area_t spot = {area.x1, middle - 12, area.x2, middle + 12};
    lv_draw_label(layer, &icon, &spot);
    return;
  }
  const lv_area_t spot = {area.x1 + 6, area.y1 + 6, area.x1 + 30, area.y1 + 30};
  lv_draw_label(layer, &icon, &spot);
  // The description over as many lines as there is room for.
  const WebFonts& fonts = WebFonts::instance();
  const int line = fonts.ascentOf(fragment.face) + fonts.descentOf(fragment.face);
  std::string rest(description);
  int indent = 30;
  for (int y = area.y1 + 6; y + line <= area.y2 && !rest.empty(); y += line, indent = 0) {
    const int room = fragment.width - 14 - indent;
    size_t cut = 0, lastSpace = 0;
    int width = 0;
    while (cut < rest.size()) {
      size_t next = cut;
      const uint32_t code = web::nextCodePoint(rest, next);
      width += fonts.widthOf(fragment.face, code);
      if (width > room) break;
      if (code == ' ') lastSpace = cut;
      cut = next;
    }
    const bool isLast = y + 2 * line > area.y2;
    if (cut < rest.size() && !isLast && lastSpace > 0) cut = lastSpace;
    write(layer, fragment.face, mix(layout.background, style.color, 75), 100, isLast ? fitted(fragment.face, rest, room) : rest.substr(0, cut), area.x1 + 7 + indent, y);
    if (isLast) break;
    rest = std::string(web::trimmed(std::string_view(rest).substr(cut)));
  }
}

void PagePainter::drawMedia(lv_layer_t* layer, const Fragment& fragment, const lv_area_t& area) const {
  const uint32_t ink = layout.textColor;
  lv_draw_rect_dsc_t box;
  lv_draw_rect_dsc_init(&box);
  box.bg_color = color(mix(layout.background, ink, isPressed(fragment.node) ? 30 : 10));
  box.radius = 10;
  lv_draw_rect(layer, &box, &area);
  const web::Name name = document[fragment.node].name;
  lv_draw_label_dsc_t icon;
  lv_draw_label_dsc_init(&icon);
  icon.font = fonts::iconSmall;
  icon.color = color(ink);
  icon.text = name == web::Name::audio ? icons::music : name == web::Name::video ? icons::movie : icons::externalLink;
  const int middle = (area.y1 + area.y2) / 2;
  const lv_area_t spot = {area.x1 + 12, middle - 12, area.x1 + 40, middle + 12};
  lv_draw_label(layer, &icon, &spot);
  const std::string text = content.controlOf(fragment.node).text;
  write(layer, fragment.face, ink, 100, fitted(fragment.face, text, fragment.width - 60), area.x1 + 48, area.y1 + fragment.baseline - WebFonts::instance().ascentOf(fragment.face));
}

void PagePainter::drawControl(lv_layer_t* layer, const Fragment& fragment, const ComputedStyle& style, const lv_area_t& area) const {
  using web::ControlKind;
  const ControlKind kind = web::controlKindOf(document, fragment.node);
  const PageContent::Control control = content.controlOf(fragment.node);
  const bool isDown = isPressed(fragment.node);
  const bool isDisabled = document.has(fragment.node, web::Name::disabled);
  const lv_color_t accent = Theme::instance().accent();
  const uint32_t ink = layout.textColor, paper = layout.background;
  const int textTop = area.y1 + fragment.baseline - WebFonts::instance().ascentOf(fragment.face);
  const uint8_t strength = isDisabled ? 45 : 100;

  lv_draw_rect_dsc_t box;
  lv_draw_rect_dsc_init(&box);
  if (kind == ControlKind::None) {  // progress and meter
    const int middle = (area.y1 + area.y2) / 2;
    const lv_area_t track = {area.x1, middle - 5, area.x2, middle + 5};
    box.bg_color = color(mix(paper, ink, 20));
    box.radius = LV_RADIUS_CIRCLE;
    lv_draw_rect(layer, &box, &track);
    const lv_area_t done = {track.x1, track.y1, track.x1 + static_cast<int>(static_cast<float>(fragment.width) * control.share), track.y2};
    box.bg_color = accent;
    if (control.share > 0) lv_draw_rect(layer, &box, &done);
    return;
  }
  const bool isButton = kind == ControlKind::Button || kind == ControlKind::Submit || kind == ControlKind::Reset || kind == ControlKind::File;
  box.radius = kind == ControlKind::Radio ? LV_RADIUS_CIRCLE : isButton ? 10 : 6;
  box.border_width = isDown ? 2 : 1;
  box.border_color = isDown ? accent : color(mix(paper, ink, 45));
  box.bg_color = color(mix(paper, ink, isDown ? 25 : isButton ? 14 : 4));
  uint32_t textColor = ink;
  if (isButton && style.hasBackground && !isDown) {
    box.bg_color = color(style.background);
    box.border_width = 0;
    textColor = style.color;
  }
  box.bg_opa = toOpacity(strength);
  if (kind == ControlKind::Checkbox || kind == ControlKind::Radio) {
    const lv_area_t shape = inset(area, 2);
    if (control.isChecked) box.bg_color = accent;
    lv_draw_rect(layer, &box, &shape);
    if (!control.isChecked) return;
    if (kind == ControlKind::Radio) {
      const lv_area_t dot = inset(area, 9);
      lv_draw_rect_dsc_init(&box);
      box.radius = LV_RADIUS_CIRCLE;
      box.bg_color = lv_color_black();
      lv_draw_rect(layer, &box, &dot);
      return;
    }
    lv_draw_label_dsc_t tick;
    lv_draw_label_dsc_init(&tick);
    tick.font = fonts::iconSmall;
    tick.text = icons::check;
    tick.color = lv_color_black();
    const lv_area_t spot = {area.x1 + 2, area.y1 + 2, area.x1 + 26, area.y1 + 26};
    lv_draw_label(layer, &tick, &spot);
    return;
  }
  lv_draw_rect(layer, &box, &area);
  if (isButton) {
    const std::string text = fitted(fragment.face, control.text, fragment.width - 12);
    write(layer, fragment.face, textColor, strength, text, area.x1 + (fragment.width - textWidth(fragment.face, text)) / 2, textTop);
    return;
  }
  const uint32_t shown = control.isPlaceholder ? mix(paper, ink, 55) : ink;
  if (kind == ControlKind::TextArea) {
    const lv_area_t inside = inset(area, 5);
    const int line = WebFonts::instance().ascentOf(fragment.face) + WebFonts::instance().descentOf(fragment.face);
    int y = textTop;
    for (size_t start = 0; start <= control.text.size() && y < inside.y2; y += line) {
      const size_t end = std::min(control.text.find('\n', start), control.text.size());
      write(layer, fragment.face, shown, strength, fitted(fragment.face, control.text.substr(start, end - start), fragment.width - 18), area.x1 + 9, y, &inside);
      start = end + 1;
    }
    return;
  }
  const int room = fragment.width - (kind == ControlKind::Select ? 42 : 18);
  write(layer, fragment.face, shown, strength, fitted(fragment.face, control.text, room), area.x1 + 9, textTop);
  if (kind != ControlKind::Select) return;
  lv_draw_label_dsc_t arrow;
  lv_draw_label_dsc_init(&arrow);
  arrow.font = fonts::iconSmall;
  arrow.text = icons::chevronDown;
  arrow.color = color(mix(paper, ink, 70));
  const int middle = (area.y1 + area.y2) / 2;
  const lv_area_t spot = {area.x2 - 30, middle - 12, area.x2 - 6, middle + 12};
  lv_draw_label(layer, &arrow, &spot);
}

void PagePainter::draw(lv_layer_t* layer, int left, int top) const {
  const lv_area_t& clip = layer->_clip_area;
  const int from = clip.y1 - top, to = clip.y2 - top;
  const auto& fragments = layout.fragments;
  for (size_t index = layout.firstVisible(from - 4), end = layout.endVisible(to + 4); index < end; ++index) {
    const Fragment& fragment = fragments[index];
    if (fragment.y - 4 > to || fragment.y + fragment.height + 4 < from) continue;
    const lv_area_t area = {left + fragment.x, top + fragment.y, left + fragment.x + fragment.width - 1, top + fragment.y + fragment.height - 1};
    if (area.x1 > clip.x2 || area.x2 + 4 < clip.x1) continue;
    const ComputedStyle& style = layout.styles[fragment.style];
    switch (fragment.kind) {
      case Fragment::Kind::Text:
      case Fragment::Kind::Marker:
        drawText(layer, index, left, top);
        break;
      case Fragment::Kind::Box:
        drawBox(layer, fragment, style, area);
        break;
      case Fragment::Kind::Image:
        drawPicture(layer, fragment, style, area);
        break;
      case Fragment::Kind::Control:
        drawControl(layer, fragment, style, area);
        break;
      case Fragment::Kind::Media:
        drawMedia(layer, fragment, area);
        break;
    }
  }
}

}  // namespace cyborg
