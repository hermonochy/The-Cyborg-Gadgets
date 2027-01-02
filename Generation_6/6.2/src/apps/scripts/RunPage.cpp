#include <algorithm>

#include "../../ui/Clipboard.h"
#include "ScriptPages.h"

namespace cyborg {

namespace {
constexpr int headerTop = layout::statusBarHeight, headerSize = layout::headerHeight, resultHeight = 76;
constexpr size_t largestScript = 256 * 1024;
}  // namespace

RunPage::~RunPage() {
  if (session && system().scripts->session() == session) system().scripts->leave();
}

void RunPage::build() {
  stageBox = ui::box(content());
  picture = lv_image_create(stageBox);
  lv_obj_add_flag(picture, static_cast<lv_obj_flag_t>(LV_OBJ_FLAG_HIDDEN | LV_OBJ_FLAG_CLICKABLE));
  lv_obj_remove_flag(picture, static_cast<lv_obj_flag_t>(LV_OBJ_FLAG_SCROLL_CHAIN | LV_OBJ_FLAG_GESTURE_BUBBLE));
  lv_image_set_antialias(picture, false);
  lv_image_set_pivot(picture, 0, 0);
  const auto touch = [this](bool isDown) {
    if (!session) return;
    lv_point_t point;
    lv_area_t area;
    lv_indev_get_point(lv_indev_active(), &point);
    lv_obj_get_coords(picture, &area);
    session->touched(std::clamp<int>(point.x - area.x1, 0, width() - 1), std::clamp<int>(point.y - area.y1, 0, height() - 1), isDown);
  };
  for (const lv_event_code_t code : {LV_EVENT_PRESSED, LV_EVENT_PRESSING}) ui::on(picture, code, [touch](lv_event_t*) { touch(true); });
  for (const lv_event_code_t code : {LV_EVENT_RELEASED, LV_EVENT_PRESS_LOST}) ui::on(picture, code, [touch](lv_event_t*) { touch(false); });

  console = std::make_unique<ConsoleView>(content());
  lv_obj_set_style_bg_color(console->root(), color(colors::background), 0);
  lv_obj_set_style_bg_opa(console->root(), LV_OPA_COVER, 0);

  header = ui::row(content(), 2);
  lv_obj_set_height(header, headerSize);
  lv_obj_set_style_pad_hor(header, 8, 0);
  ui::backButton(header, [this] { back(); });
  caption = ui::label(header, paths::stem(path), fonts::title);
  lv_label_set_long_mode(caption, LV_LABEL_LONG_MODE_DOTS);
  lv_obj_set_height(caption, lv_font_get_line_height(fonts::title));
  ui::grow(caption);
  consoleButton = ui::iconButton(header, icons::terminal, ui::ButtonLook::Quiet, [this] {
    hasChosenView = true;
    showConsole(!showsConsole);
  }, 54);
  runButton = ui::iconButton(header, icons::stop, ui::ButtonLook::Quiet, [this] {
    if (system().scripts->isRunning() && !isOver) return system().scripts->stop();
    run();
  }, 54);
  ui::iconButton(header, icons::more, ui::ButtonLook::Quiet, [this] { showMenu(); }, 54);

  resultBar = ui::row(content(), 8);
  lv_obj_set_height(resultBar, resultHeight);
  lv_obj_set_style_pad_hor(resultBar, 42, 0);
  lv_obj_set_style_pad_bottom(resultBar, 14, 0);
  lv_obj_set_style_bg_color(resultBar, color(colors::raised), 0);
  lv_obj_set_style_bg_opa(resultBar, LV_OPA_COVER, 0);
  resultText = ui::label(resultBar, "", fonts::caption);
  lv_label_set_long_mode(resultText, LV_LABEL_LONG_MODE_DOTS);
  ui::grow(resultText);
  lv_obj_add_flag(resultBar, LV_OBJ_FLAG_HIDDEN);
  arrange();
  // The clock of a running script, and its end when nothing else happens.
  every(500, [this] { update(); });
  run();
}

void RunPage::onShow() { system().shell.setStatusBarVisible(!isFull); }

void RunPage::run() {
  if (isStarting) return;
  isStarting = true;
  isOver = false;
  hasChosenView = false;
  const auto source = std::make_shared<LargeVector<char>>();
  const auto error = std::make_shared<FileError>();
  FileService& files = system().files;
  inBackground(
      system().fileJobs, [&files, path = path, source, error] { *error = files.read(path, *source, largestScript); },
      [this, source, error] {
        if (*error != FileError::None) {
          isStarting = false;
          isOver = true;
          return ui::dialogs::message("Cannot run this script", describe(*error));
        }
        std::string text(source->begin(), source->end());
        uint32_t version = 2166136261u;
        for (const char c : text) version = (version ^ static_cast<uint8_t>(c)) * 16777619u;
        if (isApproved || system().scripts->isApproved(path, version)) {
          system().scripts->approve(path, version);
          isApproved = true;
          return launch(std::move(text));
        }
        isStarting = false;
        ui::dialogs::ChooseOptions options;
        const ScriptHeader header = readScriptHeader(text, path);
        options.text = (header.description.empty() ? "" : header.description + "\n") + "This script is new here, or it has changed since it was run last.";
        ui::dialogs::choose("Run " + header.name + "?", {{icons::play, "Run", [this] {
                                                            isApproved = true;
                                                            run();
                                                          }},
                                                         {icons::code, "Look at it first", [this] { editScript(0); }}},
                            options);
      });
}

void RunPage::launch(std::string source) {
  ScriptProgram program;
  program.path = path;
  program.name = paths::name(path);
  program.source = std::move(source);
  if (session && system().scripts->session() == session) session->attach(nullptr);
  session = nullptr;
  const auto begun = std::make_shared<ScriptSession*>(nullptr);
  system().scripts->start(std::move(program), [begun, apply = whileAlive([this, begun] { began(*begun); })](ScriptSession* started) {
    *begun = started;
    apply();
  });
}

void RunPage::began(ScriptSession* started) {
  isStarting = false;
  session = started;
  ++runs;
  if (widgets) lv_obj_delete(widgets);
  widgets = nullptr;
  isFull = false;
  lockOrientation(OrientationLock::None);
  if (!session) {
    isOver = true;
    return ui::dialogs::message("Cannot run this script", "There is not enough free memory. Give scripts less memory in the settings, or restart the watch.");
  }
  session->attach(this);
  arrange();
  showConsole(true);
  update();
}

void RunPage::onEvent(const Event& event) {
  if (event.type == EventType::ScriptChanged) update();
}

void RunPage::update() {
  if (!session || system().scripts->session() != session) return;
  if (showsConsole) console->show(session->console);
  if (session->usesStage && !hasChosenView && showsConsole && !isOver) showConsole(false);
  const bool isRunning = system().scripts->isRunning();
  ui::setButtonText(runButton, "", isRunning ? icons::stop : icons::play);
  lv_obj_set_flag(consoleButton, LV_OBJ_FLAG_HIDDEN, !session->usesStage);
  if (isRunning || isOver) return;
  // The script has ended.
  isOver = true;
  session->attach(nullptr);
  const ScriptSession::State state = session->state();
  char seconds[24];
  std::snprintf(seconds, sizeof(seconds), "%.1f s", session->runningMs() / 1000.0);
  std::string text = state == ScriptSession::State::Failed ? "Ended with an error" : state == ScriptSession::State::Stopped ? "Stopped" : "Finished";
  if (state == ScriptSession::State::Failed && session->errorLine() > 0) text += " in line " + std::to_string(session->errorLine());
  ui::setText(resultText, text + " after " + seconds);
  lv_obj_set_flag(resultBar, LV_OBJ_FLAG_HIDDEN, false);
  while (lv_obj_get_child_count(resultBar) > 1) lv_obj_delete(lv_obj_get_child(resultBar, 1));
  if (state == ScriptSession::State::Failed) {
    const int line = session->errorFile().empty() || session->errorFile() == session->program.name ? session->errorLine() : 0;
    lv_obj_set_height(ui::button(resultBar, "Edit", ui::ButtonLook::Primary, [this, line] { editScript(line); }, icons::edit), 48);
  }
  if (isFull) setFullscreen(false);
  arrange();
  if (state == ScriptSession::State::Failed || !session->usesStage) showConsole(true);
}

void RunPage::arrange() {
  const int top = isFull ? 0 : headerTop + headerSize;
  const int bottom = lv_obj_has_flag(resultBar, LV_OBJ_FLAG_HIDDEN) || !isOver ? 0 : resultHeight;
  if (!isOver) lv_obj_add_flag(resultBar, LV_OBJ_FLAG_HIDDEN);
  lv_obj_set_flag(header, LV_OBJ_FLAG_HIDDEN, isFull);
  lv_obj_set_pos(header, 0, headerTop);
  lv_obj_set_width(header, layout::width);
  lv_obj_set_pos(stageBox, 0, top);
  lv_obj_set_size(stageBox, layout::width, layout::height - top);
  if (widgets) lv_obj_set_size(widgets, layout::width, layout::height - top);
  lv_obj_set_pos(console->root(), 0, top);
  lv_obj_set_size(console->root(), layout::width, layout::height - top - bottom);
  lv_obj_set_width(resultBar, layout::width);
  lv_obj_set_pos(resultBar, 0, layout::height - resultHeight);
  lv_obj_update_layout(content());
  console->rearrange();
}

void RunPage::onTurn() {
  arrange();
  if (session && !isOver) session->stageResized();
}

void RunPage::showConsole(bool isWanted) {
  showsConsole = isWanted;
  lv_obj_set_flag(console->root(), LV_OBJ_FLAG_HIDDEN, !isWanted);
  ui::setLook(consoleButton, isWanted ? ui::ButtonLook::Secondary : ui::ButtonLook::Quiet);
  if (isWanted && session) console->show(session->console);
}

void RunPage::showMenu() {
  std::vector<ui::dialogs::Choice> choices = {{icons::refresh, "Run again", [this] { run(); }}, {icons::edit, "Edit", [this] { editScript(0); }}};
  if (session && system().scripts->session() == session) {
    choices.push_back({icons::copy, "Copy the output", [this] {
                         ui::clipboard() = session->console.text();
                         system().shell.toast("Copied");
                       }});
    if (!isOver) choices.push_back({icons::bolt, "Interrupt", [this] { session->interrupt(); }});
  }
  ui::dialogs::ChooseOptions options;
  if (session && system().scripts->session() == session) options.text = formatBytes(session->memoryUsed()) + " of " + formatBytes(session->memoryLimit()) + " used when last measured";
  ui::dialogs::choose(paths::name(path), std::move(choices), options);
}

void RunPage::editScript(int line) {
  LaunchArguments arguments;
  arguments.path = path;
  if (line > 0) arguments.text = std::to_string(line);
  system().apps.openOnTop("notepad", arguments);
}

// ---- What the script asks for ----

int RunPage::width() const { return lv_obj_get_width(stageBox); }
int RunPage::height() const { return lv_obj_get_height(stageBox); }

lv_obj_t* RunPage::panel() {
  if (widgets) return widgets;
  widgets = ui::scrollColumn(stageBox);
  lv_obj_set_size(widgets, width(), height());
  // Over a picture, touches beside the widgets belong to the picture.
  if (!lv_obj_has_flag(picture, LV_OBJ_FLAG_HIDDEN)) lv_obj_remove_flag(widgets, static_cast<lv_obj_flag_t>(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));
  return widgets;
}

void RunPage::showPicture(const lv_image_dsc_t* image) {
  lv_image_set_src(picture, nullptr);
  if (image) {
    lv_image_cache_drop(image);
    lv_image_set_src(picture, image);
    lv_image_set_scale(picture, static_cast<uint32_t>(LV_SCALE_NONE * session->canvasScale()));
    lv_obj_set_size(picture, width(), height());
    lv_image_set_inner_align(picture, LV_IMAGE_ALIGN_TOP_LEFT);
    if (widgets) lv_obj_remove_flag(widgets, static_cast<lv_obj_flag_t>(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));
  }
  lv_obj_set_flag(picture, LV_OBJ_FLAG_HIDDEN, !image);
}

void RunPage::refreshPicture() { lv_obj_invalidate(picture); }

void RunPage::setTitle(const std::string& text) { ui::setText(caption, text); }

void RunPage::setFullscreen(bool full) {
  if (isFull == full) return;
  isFull = full;
  system().shell.setStatusBarVisible(!full);
  arrange();
  if (session && !isOver) session->stageResized();
}

void RunPage::setOrientation(OrientationLock lock) { lockOrientation(lock); }

void RunPage::leave() { system().loop.post(whileAlive([this] { back(); })); }

}  // namespace cyborg
