#pragma once

#include <plainroot/render/canvas.hpp>
#include <plainroot/toolkit/toolkit.h>

#include <array>
#include <cstdint>

namespace plainroot::panel {

enum class ShellIcon : uint8_t {
  menu, notifications, unread, restart, shutdown, logout, lock, appearance,
  monitor, about, widgets, settings, audio, network, power, clock,
  network_disconnected, wifi_0, wifi_1, wifi_2, wifi_3, wifi_4, count
};

class ShellIcons {
 public:
  void load(plainroot_toolkit_window *window, bool rtl, bool bar);
  bool draw(render::Canvas2D &canvas, ShellIcon icon, double x, double y, render::Color tint) const;

 private:
  std::array<plainroot_render_image_id, static_cast<size_t>(ShellIcon::count)> images_{};
};

}  // namespace plainroot::panel
