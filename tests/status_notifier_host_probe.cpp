#include "status_notifier_host.hpp"
#include "tray_icon_lookup.hpp"

#include <iostream>
#include <string>
#include <vector>

using namespace plainroot::panel;

int main() {
  auto *loop = g_main_loop_new(nullptr, false);
  struct State {
    StatusNotifierHost *host = nullptr;
    bool normal_activated = false;
    bool menu_activated = false;
  } state;
  StatusNotifierHost host([](void *data, const std::vector<TrayItem> &items) {
    auto &state = *static_cast<State *>(data);
    if (items.empty()) {
      std::cout << "empty" << std::endl;
      return;
    }
    for (const auto &item : items) {
      std::cout << item.title;
      if (const auto icon = load_tray_icon(item)) {
        std::cout << ' ' << icon->width << 'x' << icon->height;
        for (size_t i = 0; i < 4; ++i) std::cout << ' ' << int(icon->rgba.at(i));
      }
      std::cout << ' ' << (item.menu_only ? "menu" : "normal") << std::endl;
      if (item.menu_only && !state.menu_activated) {
        state.menu_activated = true;
        state.host->activate(item.address, 345, -20);
      } else if (!item.menu_only && !state.normal_activated) {
        state.normal_activated = true;
        state.host->activate(item.address, 123, 36);
      }
    }
  }, &state);
  state.host = &host;
  host.start();
  g_main_loop_run(loop);
  g_main_loop_unref(loop);
}
