#pragma once

#include <lvgl.h>

#include <functional>
#include <string>
#include <vector>

#include "../../web/PageTools.h"

namespace cyborg {

// What the painter has to ask about while it draws.
class PageContent {
 public:
  enum class PictureState : uint8_t { Off, Waiting, Loading, Failed, Ready };
  struct Picture {
    PictureState state = PictureState::Off;
    const lv_image_dsc_t* image = nullptr;
  };
  struct Control {
    std::string text;
    bool isPlaceholder = false;
    bool isChecked = false;
    float share = 0;  // Of a progress bar.
  };

  virtual ~PageContent() = default;
  virtual Picture pictureOf(web::NodeId node) const = 0;
  virtual Control controlOf(web::NodeId node) const = 0;
};

// Draws the part of a page that is on the screen, and nothing else.
struct PagePainter {
  const web::Document& document;
  const web::PageLayout& layout;
  const PageContent& content;
  web::NodeId pressed = web::noNode;                  // The link or control under the finger.
  const std::vector<web::TextMatch>* matches = nullptr;  // Ordered by fragment.
  uint32_t currentMatch = 0;

  void draw(lv_layer_t* layer, int left, int top) const;  // Where the page's corner lies on the layer.

 private:
  void drawText(lv_layer_t* layer, size_t index, int left, int top) const;
  void drawBox(lv_layer_t* layer, const web::Fragment& fragment, const web::ComputedStyle& style, const lv_area_t& area) const;
  void drawPicture(lv_layer_t* layer, const web::Fragment& fragment, const web::ComputedStyle& style, const lv_area_t& area) const;
  void drawControl(lv_layer_t* layer, const web::Fragment& fragment, const web::ComputedStyle& style, const lv_area_t& area) const;
  void drawMedia(lv_layer_t* layer, const web::Fragment& fragment, const lv_area_t& area) const;
  void write(lv_layer_t* layer, uint8_t face, uint32_t textColor, uint8_t opacity, const std::string& text, int x, int y, const lv_area_t* clip = nullptr, uint8_t decoration = 0) const;
  bool isPressed(web::NodeId node) const;
};

int textWidth(uint8_t face, std::string_view text);

}  // namespace cyborg
