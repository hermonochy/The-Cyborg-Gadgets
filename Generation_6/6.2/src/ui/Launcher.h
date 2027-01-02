#pragma once

#include <lvgl.h>

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace cyborg {

class System;

// Puts what is there into the order that the user has chosen. Something new comes after the one it follows by default.
std::vector<std::string> arranged(const std::vector<std::string>& byDefault, const std::vector<std::string>& chosen);

// The icons of all applications. Holding one picks it up; it can then be dragged to another place.
class Launcher : public std::enable_shared_from_this<Launcher> {
 public:
  // The launcher lives as long as the returned object. close() is asked for when it is pulled down at the top.
  static lv_obj_t* create(System& system, lv_obj_t* parent, std::function<void()> close);

  explicit Launcher(System& owner) : system(owner) {}

 private:
  struct Entry {
    std::string key;  // The id of an application, or "script:" and the path.
    const char* icon;
    std::string name;
  };

  void build(lv_obj_t* parent, std::function<void()> close);
  std::vector<Entry> entries() const;  // In the default order.
  lv_obj_t* addTile(lv_obj_t* parent, const Entry& entry);
  void start(const std::string& key);
  void pickUp(lv_obj_t* cell);
  void drag();
  void drop();
  void offerPlaces(lv_obj_t* cell);
  void moveTo(lv_obj_t* cell, int index);
  void save();
  void store(const std::vector<std::string>& order);
  int indexUnder(lv_point_t point) const;

  System& system;
  lv_obj_t* grid = nullptr;
  std::vector<std::pair<lv_obj_t*, Entry>> cells;  // Their order on the screen is that of the grid's children.

  lv_obj_t* moving = nullptr;  // Leaves its place empty while a copy follows the finger.
  lv_obj_t* copy = nullptr;
  lv_point_t pickedAt = {0, 0};
  bool hasMoved = false;
  bool ignoresClick = false;
};

}  // namespace cyborg
