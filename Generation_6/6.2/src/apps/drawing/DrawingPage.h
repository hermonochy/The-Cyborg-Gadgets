#pragma once

#include <memory>
#include <string>

#include "../../core/App.h"
#include "../../graphics/DrawingCanvas.h"
#include "../../services/FileService.h"

namespace cyborg {

// What stays the same from one drawing to the next.
struct DrawingSettings {
  DrawingTool tool = DrawingTool::Brush;
  Brush brush;
  uint16_t paper = 0x0000;
  std::string folder;
};

class DrawingPage : public Page {
 public:
  DrawingPage(DrawingSettings& shared, int canvasWidth, int canvasHeight);  // A new drawing.
  DrawingPage(DrawingSettings& shared, std::string pictureToOpen);
  static std::unique_ptr<DrawingPage> recover(DrawingSettings& shared, std::string draft, std::string originalPath);  // Unsaved work.
  ~DrawingPage() override;

  std::string title() const override { return path.empty() ? "New drawing" : paths::name(path); }
  bool isFullscreen() const override { return true; }
  void build() override;
  void onTurn() override { showWhole(); }
  bool onBack() override;

  bool hasUnsavedChanges() const { return canvas.isModified(); }
  const std::string& filePath() const { return path; }
  // Writes a copy in the background; the page may close meanwhile.
  bool saveCopy(const std::string& target, std::function<void(FileError)> whenDone);

 private:
  void buildTools();
  void updateTools();
  void load(const std::string& source);
  void acceptCanvas();

  void showWhole();
  void placeView();
  void zoomBy(float factor);
  void handleTouch(lv_event_code_t code);
  void refresh(const PixelRect& area);
  void setToolsVisible(bool visible);

  void showMenu();
  void chooseTool();
  void chooseSize();
  void askToLeave(std::function<void()> leave);
  void save(std::function<void()> whenSaved = nullptr);
  void saveAs(std::function<void()> whenSaved);

  DrawingSettings& settings;
  DrawingCanvas canvas;
  std::string path;
  std::string toLoad;
  bool isRecovered = false;
  bool isReduced = false;  // Opened smaller than the original, which must not be overwritten silently.
  bool isSaving = false;
  FileService::Lease lease;

  float scale = 1;
  float originX = 0, originY = 0;
  lv_point_t lastPoint{};
  bool toolsHidden = false;

  lv_image_dsc_t source{};
  lv_obj_t *stage = nullptr, *picture = nullptr, *status = nullptr;
  lv_obj_t *top = nullptr, *bottom = nullptr, *zoomTools = nullptr, *showTools = nullptr;
  lv_obj_t *undoButton = nullptr, *redoButton = nullptr, *toolButton = nullptr, *colorButton = nullptr;
};

}  // namespace cyborg
