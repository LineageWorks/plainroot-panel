#include "status_notifier_host.hpp"
#include "tray_icon_lookup.hpp"

#include <iostream>
#include <string>
#include <string_view>
#include <vector>

using namespace plainroot::panel;

int main(int argc, char **argv) {
  auto *loop = g_main_loop_new(nullptr, false);
  struct State {
    StatusNotifierHost *host = nullptr;
    bool normal_activated = false;
    bool menu_activated = false;
    bool menu_test = false;
    bool menu_started = false;
    TrayMenu menu;
  } state;
  state.menu_test = argc == 2 && std::string_view(argv[1]) == "native-menu";
  StatusNotifierHost host([](void *data, const std::vector<TrayItem> &items) {
    auto &state = *static_cast<State *>(data);
    if (items.empty()) {
      state.menu.close();
      std::cout << "empty" << std::endl;
      return;
    }
    for (const auto &item : items) {
      if (state.menu_test) {
        if (state.menu_started) continue;
        state.menu_started = state.host->open_menu(item.address, state.menu,
            [&state, address = item.address](bool ok, std::vector<TrayMenuItem> entries) {
              if (!ok) {
                std::cout << "menu read failed" << std::endl;
                return;
              }
              for (const auto &entry : entries) {
                std::cout << entry.id << ' ' << entry.enabled << ' ' << entry.separator
                          << ' ' << entry.submenu << ' ' << int(entry.toggle)
                          << ' ' << entry.checked << ' ' << entry.label << std::endl;
              }
              if (!entries.empty() && entries.front().label == "Open updated")
                state.menu.show(4);
              if (!entries.empty() && entries.front().id == 5) {
                state.host->activate_menu_item(address, state.menu.endpoint(), entries.front().id);
                state.menu.close();
              }
            });
        continue;
      }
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
