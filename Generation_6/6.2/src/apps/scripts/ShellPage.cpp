#include <algorithm>

#include "../../ui/Clipboard.h"
#include "ScriptPages.h"

namespace cyborg {

namespace {

constexpr int entryHeight = 50;
constexpr size_t mostRemembered = 40;

// Lives on after the page, so that the last statements are there the next time.
std::vector<std::string>& history() {
  static std::vector<std::string> statements;
  return statements;
}

// A block goes on until an empty line; the interpreter knows whether brackets and strings are still open.
bool isOpen(const std::string& text) {
  int depth = 0;
  char quote = 0;
  for (size_t at = 0; at < text.size(); ++at) {
    const char c = text[at];
    if (quote) {
      if (c == '\\') ++at;
      if (c == quote || c == '\n') quote = 0;
      continue;
    }
    if (c == '\'' || c == '"') quote = c;
    if (c == '#') {
      at = std::min(text.find('\n', at), text.size());
      continue;
    }
    depth += c == '(' || c == '[' || c == '{' ? 1 : c == ')' || c == ']' || c == '}' ? -1 : 0;
  }
  if (depth > 0) return true;
  std::string last = text.substr(text.rfind('\n') == std::string::npos ? 0 : text.rfind('\n') + 1);
  while (!last.empty() && last.back() == ' ') last.pop_back();
  if (!last.empty() && (last.back() == ':' || last.back() == '\\')) return true;
  const size_t firstEnd = text.find('\n');
  std::string first = text.substr(0, firstEnd);
  while (!first.empty() && first.back() == ' ') first.pop_back();
  const bool isBlock = !first.empty() && (first.back() == ':' || first[0] == '@');
  return isBlock && !last.empty();
}

}  // namespace

ShellPage::~ShellPage() {
  if (session && system().scripts->session() == session) system().scripts->leave();
}

void ShellPage::build() {
  addAction(icons::arrowUp, [this] { recall(-1); });
  addAction(icons::arrowDown, [this] { recall(1); });
  stopButton = addAction(icons::more, [this] { showMenu(); });
  console = std::make_unique<ConsoleView>(content());
  entry = ui::row(content(), 4);
  lv_obj_set_style_bg_color(entry, color(colors::surface), 0);
  lv_obj_set_style_bg_opa(entry, LV_OPA_COVER, 0);
  lv_obj_set_style_pad_hor(entry, 12, 0);
  prompt = ui::label(entry, ">>>", fonts::monoSmall, colors::muted);
  field = lv_textarea_create(entry);
  lv_obj_remove_style_all(field);
  lv_textarea_set_one_line(field, true);
  lv_textarea_set_max_length(field, 2000);
  lv_obj_set_height(field, entryHeight);
  lv_obj_set_style_pad_ver(field, 12, 0);
  lv_obj_set_style_text_font(field, fonts::mono, 0);
  lv_obj_set_style_text_color(field, color(colors::text), 0);
  lv_obj_set_style_border_side(field, LV_BORDER_SIDE_LEFT, LV_PART_CURSOR);
  lv_obj_set_style_border_width(field, 2, LV_PART_CURSOR);
  lv_obj_set_style_border_color(field, color(colors::text), LV_PART_CURSOR);
  lv_obj_add_state(field, LV_STATE_FOCUSED);
  ui::grow(field);
  keys = ui::keyboard(content(), [this](const ui::Key& key) { key.type == ui::Key::Type::Enter ? submit() : ui::applyKey(field, key); });
  ui::fit(entry, [this] { arrange(); });
  historyPlace = history().size();
  startShell();
}

void ShellPage::arrange() {
  const int bottom = ui::keyboardHeight() + entryHeight, space = layout::height - layout::contentTop;
  lv_obj_set_size(console->root(), layout::width, std::max(40, space - bottom));
  lv_obj_set_size(entry, layout::width, entryHeight);
  lv_obj_set_pos(entry, 0, space - bottom);
  lv_obj_update_layout(content());
  console->rearrange();
}

void ShellPage::startShell() {
  if (session && system().scripts->session() == session) session->attach(nullptr);
  session = nullptr;
  pending.clear();
  ScriptProgram program;
  program.name = "The shell";
  program.isShell = true;
  const auto begun = std::make_shared<ScriptSession*>(nullptr);
  system().scripts->start(std::move(program), [begun, apply = whileAlive([this, begun] {
                                                session = *begun;
                                                if (!session) return ui::dialogs::message("Python cannot start", "There is not enough free memory.");
                                                session->console.printLine("MicroPython 1.29 on CyborgOS\nTry help() or 2**100", ScriptConsole::Kind::Notice);
                                                update();
                                              })](ScriptSession* started) {
    *begun = started;
    apply();
  });
}

void ShellPage::submit() {
  if (!session || system().scripts->session() != session) return;
  const std::string line = lv_textarea_get_text(field);
  lv_textarea_set_text(field, "");
  session->console.printLine((pending.empty() ? ">>> " : "... ") + line, ScriptConsole::Kind::Input);
  pending += (pending.empty() ? "" : "\n") + line;
  if (isOpen(pending)) {
    // The next line starts below this one, one step further in after a colon.
    std::string indent = line.substr(0, line.find_first_not_of(' ') == std::string::npos ? 0 : line.find_first_not_of(' '));
    if (!line.empty() && line.back() == ':') indent += "  ";
    lv_textarea_set_text(field, indent.c_str());
    return update();
  }
  if (!pending.empty()) {
    std::erase(history(), pending);
    history().push_back(pending);
    if (history().size() > mostRemembered) history().erase(history().begin());
    session->enter(pending + "\n");
  }
  historyPlace = history().size();
  pending.clear();
  update();
}

void ShellPage::recall(int step) {
  if (history().empty()) return;
  historyPlace = static_cast<size_t>(std::clamp<int>(static_cast<int>(historyPlace) + step, 0, static_cast<int>(history().size())));
  std::string text = historyPlace < history().size() ? history()[historyPlace] : "";
  // All but the last line of a block go where they were typed.
  const size_t lastLine = text.rfind('\n');
  pending = lastLine == std::string::npos ? "" : text.substr(0, lastLine);
  lv_textarea_set_text(field, lastLine == std::string::npos ? text.c_str() : text.c_str() + lastLine + 1);
  if (!pending.empty()) system().shell.toast(text.substr(0, 60));
  update();
}

void ShellPage::onEvent(const Event& event) {
  if (event.type == EventType::ScriptChanged) update();
}

void ShellPage::update() {
  if (!session || system().scripts->session() != session) return;
  console->show(session->console);
  const bool isBusy = session->state() == ScriptSession::State::Running;
  ui::setText(prompt, isBusy ? " … " : pending.empty() ? ">>>" : "...");
}

void ShellPage::showMenu() {
  const bool isMine = session && system().scripts->session() == session;
  std::vector<ui::dialogs::Choice> choices;
  if (isMine && session->state() == ScriptSession::State::Running) choices.push_back({icons::stop, "Interrupt", [this] { session->interrupt(); }, true});
  choices.push_back({icons::help, "Commands of the watch", [this] {
                       if (session) session->enter("help()\n");
                     }});
  choices.push_back({icons::copy, "Copy the output", [this] {
                       if (session) ui::clipboard() = session->console.text();
                       system().shell.toast("Copied");
                     }});
  choices.push_back({icons::paste, "Paste", [this] {
                       std::string text = ui::clipboard();
                       while (!text.empty() && text.back() == '\n') text.pop_back();
                       const size_t last = text.rfind('\n');
                       if (last != std::string::npos) pending = text.substr(0, last);
                       lv_textarea_add_text(field, last == std::string::npos ? text.c_str() : text.c_str() + last + 1);
                       update();
                     }});
  choices.push_back({icons::eraser, "Clear the screen", [this] {
                       if (session) session->console.clear();
                       update();
                     }});
  choices.push_back({icons::refresh, "Reset Python", [this] { startShell(); }});
  ui::dialogs::ChooseOptions options;
  if (isMine) options.text = formatBytes(session->memoryUsed()) + " of " + formatBytes(session->memoryLimit()) + " used by variables and functions";
  ui::dialogs::choose("Python", std::move(choices), options);
}

}  // namespace cyborg
