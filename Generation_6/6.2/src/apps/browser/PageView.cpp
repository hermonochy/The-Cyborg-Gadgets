#include "PageView.h"

#include <algorithm>
#include <cstdlib>

#include "../../ui/Widgets.h"

namespace cyborg {

using web::ControlKind;
using web::Fragment;
using web::Name;
using web::NodeId;

PageView::PageView(lv_obj_t* parent, WebTab& shownTab, Handlers viewHandlers) : tab(shownTab), handlers(std::move(viewHandlers)) {
  container = ui::scrollColumn(parent, 0);
  lv_obj_set_layout(container, LV_LAYOUT_NONE);
  lv_obj_set_style_pad_all(container, 0, 0);
  lv_obj_set_scroll_dir(container, LV_DIR_ALL);
  lv_obj_set_style_bg_opa(container, LV_OPA_COVER, 0);
  sheet = ui::box(container);
  lv_obj_set_pos(sheet, 0, 0);
  lv_obj_add_flag(sheet, LV_OBJ_FLAG_CLICKABLE);
  ui::on(sheet, LV_EVENT_DRAW_MAIN, [this](lv_event_t* event) { draw(event); });
  ui::on(container, LV_EVENT_SCROLL, [this](lv_event_t*) { noteScroll(); });
  ui::on(sheet, LV_EVENT_PRESSED, [this](lv_event_t*) {
    heldTarget = targetAtFinger();
    press(heldTarget.node);
  });
  ui::on(sheet, LV_EVENT_PRESSING, [this](lv_event_t*) {
    if (pressed != web::noNode && lv_indev_get_scroll_obj(lv_indev_active())) press(web::noNode);
  });
  for (const lv_event_code_t code : {LV_EVENT_RELEASED, LV_EVENT_PRESS_LOST}) {
    ui::on(sheet, code, [this](lv_event_t*) { press(web::noNode); });
  }
  ui::on(sheet, LV_EVENT_SHORT_CLICKED, [this](lv_event_t*) { handlers.tapped(heldTarget); });
  ui::on(sheet, LV_EVENT_LONG_PRESSED, [this](lv_event_t*) {
    press(web::noNode);
    handlers.held(heldTarget);
  });
}

void PageView::press(NodeId node) {
  if (pressed == node) return;
  pressed = node;
  redraw();
}

void PageView::refresh() {
  clearMatches();
  const auto layout = tab.layout();
  isPlacing = true;
  lv_obj_stop_scroll_anim(container);
  if (layout) {
    lv_obj_set_style_bg_color(container, color(layout->background), 0);
    lv_obj_set_size(sheet, std::max(layout->width, layout::width), std::max(layout->height + topSpace + bottomSpace, layout::height));
  } else {
    lv_obj_set_style_bg_color(container, color(colors::background), 0);
    lv_obj_set_size(sheet, layout::width, layout::height);
  }
  lv_obj_update_layout(container);
  const int top = tab.scrollY == 0 ? 0 : tab.scrollY + topSpace;
  lv_obj_scroll_to(container, tab.scrollX, top, LV_ANIM_OFF);
  isPlacing = false;
  lastTop = lv_obj_get_scroll_y(container);
  tab.pictures().look(lastTop - topSpace, layout::height);
  redraw();
}

void PageView::setBottomSpace(int pixels) {
  if (bottomSpace == pixels) return;
  bottomSpace = pixels;
  if (const auto layout = tab.layout()) lv_obj_set_height(sheet, std::max(layout->height + topSpace + bottomSpace, layout::height));
}

void PageView::noteScroll() {
  if (isPlacing) return;
  const int top = lv_obj_get_scroll_y(container);
  tab.scrollX = lv_obj_get_scroll_x(container);
  tab.scrollY = std::max(0, top - topSpace);
  tab.noteScroll();
  tab.pictures().look(top - topSpace, layout::height);
  if (top != lastTop) handlers.scrolled(lastTop, top);
  lastTop = top;
}

void PageView::scrollTo(int top, bool isAnimated) {
  lv_obj_scroll_to_y(container, std::clamp<int>(top + topSpace, 0, std::max<int>(0, lv_obj_get_height(sheet) - layout::height)), isAnimated ? LV_ANIM_ON : LV_ANIM_OFF);
}

void PageView::draw(lv_event_t* event) {
  const auto layout = tab.layout();
  const auto page = tab.page();
  if (!layout || !page) return;
  lv_area_t area;
  lv_obj_get_coords(sheet, &area);
  LockGuard guard(page->lock);
  PagePainter{page->document, *layout, *this, pressed, matches.empty() ? nullptr : &matches, currentMatch}.draw(lv_event_get_layer(event), area.x1, area.y1 + topSpace);
}

// ---- Touch ----

PageView::Target PageView::targetAtFinger() const {
  const auto layout = tab.layout();
  const auto page = tab.page();
  Target best;
  if (!layout || !page) return best;
  lv_point_t point;
  lv_indev_get_point(lv_indev_active(), &point);
  lv_area_t area;
  lv_obj_get_coords(sheet, &area);
  const int x = point.x - area.x1, y = point.y - area.y1 - topSpace;
  constexpr int reach = 18;  // Fingers are wider than lines of text.
  int nearest = reach * 2;
  const web::Document& document = page->document;
  NodeId under = web::noNode;
  LockGuard guard(page->lock);
  for (size_t index = layout->firstVisible(y - reach), end = layout->endVisible(y + reach); index < end; ++index) {
    const Fragment& fragment = layout->fragments[index];
    if (x >= fragment.x && x < fragment.x + fragment.width && y >= fragment.y && y < fragment.y + fragment.height) under = fragment.node;  // Later ones lie on top.
    if (fragment.kind == Fragment::Kind::Box || fragment.kind == Fragment::Kind::Marker) continue;
    const int left = fragment.x, upper = static_cast<int>(fragment.y), lower = upper + static_cast<int>(fragment.height);
    const int dx = std::max({left - x, x - left - fragment.width, 0}), dy = std::max({upper - y, y - lower, 0});
    const int distance = dx + dy;
    if (dx > reach || dy > reach || distance >= nearest) continue;
    Target target;
    if (fragment.kind == Fragment::Kind::Control) target = {TargetKind::Control, fragment.node, web::noNode};
    if (fragment.kind == Fragment::Kind::Media) target = {TargetKind::Media, fragment.node, web::noNode};
    if (fragment.kind == Fragment::Kind::Image) target = {TargetKind::Picture, fragment.node, fragment.node};
    if (target.kind != TargetKind::Control && target.kind != TargetKind::Media) {
      for (NodeId node = fragment.node; node != web::noNode; node = document[node].parent) {
        if (document.is(node, Name::a) && document.has(node, Name::href)) {
          target = {TargetKind::Link, node, target.picture};
        } else if (document.is(node, Name::summary)) {
          target = {TargetKind::Summary, node, target.picture};
        } else if (document.is(node, Name::label)) {
          NodeId control = web::noNode;
          if (const std::string_view* wanted = document.attribute(node, Name::for_)) control = document.findById(*wanted);
          for (NodeId inner = node; control == web::noNode && inner != web::noNode; inner = document.following(inner, node)) {
            if (web::controlKindOf(document, inner) != ControlKind::None) control = inner;
          }
          if (control == web::noNode) continue;
          target = {TargetKind::Control, control, web::noNode};
        } else {
          continue;
        }
        break;
      }
    }
    if (target.kind == TargetKind::Nothing) {
      if (distance == 0) {  // Right on ordinary text: a link beside it is not meant.
        best = {};
        break;
      }
      continue;
    }
    nearest = distance;
    best = target;
  }
  while (under != web::noNode && !document.isElement(under)) under = document[under].parent;
  best.under = under;
  return best;
}

// ---- Finding words ----

size_t PageView::find(const std::string& words) {
  matches.clear();
  if (const auto layout = tab.layout()) matches = web::findText(*layout, words);
  matchCount = matches.empty() ? 0 : matches.back().number + 1;
  currentMatch = 0;
  redraw();
  return matchCount;
}

void PageView::showMatch(size_t number) {
  currentMatch = static_cast<uint32_t>(number);
  for (const web::TextMatch& match : matches) {
    if (match.number != number) continue;
    scrollTo(tab.layout()->fragments[match.fragment].y - layout::height / 3, false);
    break;
  }
  redraw();
}

void PageView::clearMatches() {
  if (matches.empty()) return;
  matches.clear();
  matchCount = 0;
  redraw();
}

// ---- Forms ----

std::string PageView::valueOf(NodeId control) const {
  const auto page = tab.page();
  if (!page) return "";
  LockGuard guard(page->lock);
  return page->forms.valueOf(control);
}

void PageView::setValue(NodeId control, const std::string& value) {
  {
    LockGuard guard(tab.page()->lock);
    tab.page()->forms.setValue(control, value);
  }
  redraw();
}

bool PageView::isChecked(NodeId control) const {
  const auto page = tab.page();
  if (!page) return false;
  LockGuard guard(page->lock);
  return page->forms.isChecked(control);
}

void PageView::toggle(NodeId control) {
  {
    LockGuard guard(tab.page()->lock);
    const bool isRadio = web::controlKindOf(tab.page()->document, control) == ControlKind::Radio;
    tab.page()->forms.setChecked(control, isRadio || !tab.page()->forms.isChecked(control));
  }
  redraw();
}

void PageView::resetForm(NodeId form) {
  {
    LockGuard guard(tab.page()->lock);
    tab.page()->forms.reset(form);
  }
  redraw();
}

PageContent::Control PageView::controlOf(NodeId node) const {
  const web::Document& document = tab.page()->document;
  Control result;
  if (document.is(node, Name::progress) || document.is(node, Name::meter)) {
    const auto number = [&](Name name, float fallback) { return document.has(node, name) ? std::strtof(std::string(document.attributeOr(node, name)).c_str(), nullptr) : fallback; };
    const float lowest = number(Name::min, 0), highest = number(Name::max, 1);
    result.share = highest > lowest ? std::clamp((number(Name::value, 0) - lowest) / (highest - lowest), 0.0f, 1.0f) : 0;
    return result;
  }
  if (document.is(node, Name::audio) || document.is(node, Name::video) || document.is(node, Name::iframe) || document.is(node, Name::embed) || document.is(node, Name::object)) {
    const std::string title = std::string(web::trimmed(document.attributeOr(node, Name::title, document.attributeOr(node, Name::ariaLabel))));
    result.text = !title.empty() ? title : document.is(node, Name::audio) ? "Play sound" : document.is(node, Name::video) ? "Play video" : "Open embedded page";
    return result;
  }
  const ControlKind kind = web::controlKindOf(document, node);
  switch (kind) {
    case ControlKind::Button:
    case ControlKind::Submit:
    case ControlKind::Reset:
      result.text = web::buttonText(document, node);
      break;
    case ControlKind::File:
      result.text = "Choose file";
      break;
    case ControlKind::Checkbox:
    case ControlKind::Radio:
      result.isChecked = isChecked(node);
      break;
    case ControlKind::Select: {
      const std::string value = valueOf(node);
      for (NodeId option = document.following(node, node); option != web::noNode; option = document.following(option, node)) {
        if (!document.is(option, Name::option)) continue;
        const std::string text = document.textOf(option, 80);
        if ((document.has(option, Name::value) ? std::string(document.attributeOr(option, Name::value)) : text) != value) continue;
        result.text = text;
        break;
      }
      break;
    }
    default:
      result.text = valueOf(node);
      if (kind == ControlKind::Password) {
        const size_t letters = result.text.size();
        result.text.clear();
        for (size_t index = 0; index < letters; ++index) result.text += "•";
      }
      if (result.text.empty()) {
        result.text = std::string(document.attributeOr(node, Name::placeholder));
        result.isPlaceholder = true;
      }
      break;
  }
  return result;
}

}  // namespace cyborg
