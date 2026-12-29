#pragma once

#include <atomic>
#include <memory>
#include <vector>

#include "../../core/App.h"
#include "../../ui/Widgets.h"
#include "MathsState.h"

namespace cyborg {

// The plot is drawn on a background task into its own picture. While a finger moves the graph, the last picture
// moves along, and a fresh one replaces it as soon as it is ready.
class GraphPage : public Page {
 public:
  explicit GraphPage(MathsState& shared) : state(shared) {}
  ~GraphPage() override;
  std::string title() const override { return "Graph"; }
  bool isFullscreen() const override { return true; }
  void build() override;
  void onTurn() override;
  void onShow() override { requestPicture(); }

 private:
  struct Picture;

  void requestPicture();
  void placePicture();
  void drag(int dx, int dy);
  void zoom(double factor, int aroundX, int aroundY);
  void fitView();
  void editRange();
  void drawGrid(lv_event_t* event) const;
  void drawLabels(lv_event_t* event) const;
  void handlePress(lv_event_code_t code);
  void updateTrace(int pixelX);
  void updateReadout();

  MathsState& state;
  int width = layout::width;
  int height = layout::height;
  lv_obj_t* plane = nullptr;
  lv_obj_t* image = nullptr;
  lv_obj_t* overlay = nullptr;
  lv_obj_t* readout = nullptr;
  lv_obj_t* traceButton = nullptr;
  lv_image_dsc_t imageSource{};
  std::shared_ptr<Picture> shown;
  std::shared_ptr<Picture> working;
  std::vector<std::shared_ptr<const Expression>> parsed;
  bool pictureWanted = false;
  bool isTracing = false;
  double traceX = 0;
  size_t tracedFunction = 0;
  lv_point_t lastPoint{};
  uint32_t lastTapMs = 0;
  bool hasMoved = false;
};

class GraphFunctionsPage : public Page {
 public:
  explicit GraphFunctionsPage(MathsState& shared) : state(shared) {}
  std::string title() const override { return "Functions"; }
  void build() override;

 private:
  void rebuild();
  void edit(size_t index);

  MathsState& state;
  lv_obj_t* list = nullptr;
};

uint32_t graphColor(const GraphFunction& function);

}  // namespace cyborg
