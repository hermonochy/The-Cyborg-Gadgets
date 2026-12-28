#include "App.h"

#include <algorithm>

#include "../ui/Dialogs.h"
#include "../ui/Widgets.h"
#include "System.h"

namespace cyborg {

namespace {

constexpr int pageSlide = 60;

std::vector<AppDescriptor>& registry() {
  static std::vector<AppDescriptor> descriptors;
  return descriptors;
}

}  // namespace

AppRegistration::AppRegistration(AppDescriptor descriptor) {
  for (const FileType& type : descriptor.fileTypes) FileAssociations::instance().add(type.extension, descriptor.id, type.kind);
  std::vector<AppDescriptor>& descriptors = registry();
  const auto position = std::upper_bound(descriptors.begin(), descriptors.end(), descriptor.order,
                                         [](int order, const AppDescriptor& item) { return order < item.order; });
  descriptors.insert(position, std::move(descriptor));
}

const std::vector<AppDescriptor>& AppRegistration::all() { return registry(); }

const AppDescriptor* AppRegistration::find(const std::string& id) {
  const auto found = std::find_if(registry().begin(), registry().end(), [&id](const AppDescriptor& item) { return id == item.id; });
  return found == registry().end() ? nullptr : &*found;
}

Page::~Page() {
  *alive = false;
  for (lv_timer_t* timer : timers) {
    delete static_cast<std::function<void()>*>(lv_timer_get_user_data(timer));
    lv_timer_delete(timer);
  }
  if (root) lv_obj_delete(root);
}

System& Page::system() const { return System::instance(); }
System& App::system() const { return System::instance(); }

void Page::attach(App& application, lv_obj_t* screen) {
  owner = &application;
  root = ui::box(screen);
  lv_obj_set_size(root, layout::width, layout::height);
  if (isFullscreen()) {
    body = root;
    return;
  }
  lv_obj_t* header = ui::row(root, 6);
  lv_obj_set_pos(header, 0, layout::statusBarHeight);
  lv_obj_set_height(header, layout::headerHeight);
  lv_obj_set_style_pad_hor(header, layout::margin - 4, 0);
  ui::iconButton(header, icons::chevronLeft, ui::ButtonLook::Quiet, [this] { back(); }, 52);
  titleLabel = ui::label(header, title(), fonts::title);
  ui::grow(titleLabel);
  lv_label_set_long_mode(titleLabel, LV_LABEL_LONG_MODE_DOTS);
  lv_obj_set_height(titleLabel, lv_font_get_line_height(fonts::title));
  actions = ui::inlineRow(header, 2);
  body = ui::box(root);
  lv_obj_set_pos(body, 0, layout::contentTop);
  lv_obj_set_size(body, layout::width, layout::height - layout::contentTop);
}

void Page::setVisible(bool visible) {
  lv_obj_set_flag(root, LV_OBJ_FLAG_HIDDEN, !visible);
  for (lv_timer_t* timer : timers) visible ? lv_timer_resume(timer) : lv_timer_pause(timer);
  visible ? onShow() : onHide();
}

void Page::setTitle(const std::string& text) {
  if (titleLabel) ui::setText(titleLabel, text);
}

lv_obj_t* Page::addAction(const char* icon, std::function<void()> action) {
  return ui::iconButton(actions, icon, ui::ButtonLook::Quiet, std::move(action), 52);
}

void Page::back() { owner->back(); }

void Page::every(uint32_t milliseconds, std::function<void()> action) {
  lv_timer_t* timer = lv_timer_create([](lv_timer_t* fired) { (*static_cast<std::function<void()>*>(lv_timer_get_user_data(fired)))(); },
                                      milliseconds, new std::function<void()>(std::move(action)));
  timers.push_back(timer);
}

std::function<void()> Page::whileAlive(std::function<void()> action) const {
  return [guard = alive, action = std::move(action)] {
    if (*guard) action();
  };
}

void Page::inBackground(JobRunner& jobs, std::function<void()> work, std::function<void()> whenDone) {
  jobs.submit(std::move(work), whileAlive(std::move(whenDone)));
}

void App::push(std::unique_ptr<Page> page) {
  if (!pages.empty()) pages.back()->setVisible(false);
  page->attach(*this, screen);
  page->build();
  if (!pages.empty()) ui::slideIn(page->body, pageSlide, 0);
  pages.push_back(std::move(page));
  if (isVisible) {
    system().shell.setStatusBarVisible(!pages.back()->isFullscreen());
    pages.back()->onShow();
  }
}

bool App::pop() {
  if (pages.size() < 2) return false;
  ui::dialogs::closeAll();
  if (isVisible) pages.back()->onHide();
  pages.pop_back();
  pages.back()->setVisible(true);
  system().shell.setStatusBarVisible(!pages.back()->isFullscreen());
  return true;
}

void App::back() {
  // Deferred because the caller is usually a handler inside the page that is about to be deleted.
  Page* page = currentPage();
  system().loop.post([this, page, guard = page ? page->alive : nullptr] {
    if (!guard || !*guard || page != currentPage()) return;
    if (page->onBack()) return;
    if (!pop()) system().apps.closeTop();
  });
}

void App::dispatch(const Event& event) {
  onEvent(event);
  if (Page* page = currentPage()) page->onEvent(event);
}

void App::setVisible(bool visible) {
  if (visible == isVisible) return;
  isVisible = visible;
  if (visible) onResume();
  if (Page* page = currentPage()) {
    page->setVisible(visible);
    if (visible) system().shell.setStatusBarVisible(!page->isFullscreen());
  }
  if (!visible) onSuspend();
}

}  // namespace cyborg
