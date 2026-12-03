#pragma once

#include "power_profiles.hpp"
#include <plainroot/render/canvas.hpp>
#include <plainroot/toolkit/toolkit.h>

namespace plainroot::panel {

class PowerProfileControl final {
 public:
  explicit PowerProfileControl(PowerProfiles &profiles) : profiles_(profiles) {}
  bool build(plainroot_ui_context *context, plainroot_ui_widget *parent,
             plainroot_ui_button_activated_fn open, void *data);
  plainroot_ui_widget *build_page(plainroot_ui_context *context);
  void sync_bar();
  void sync_page();
  plainroot_ui_widget *button() const { return button_; }
  plainroot_ui_widget *selected() const;
  static void draw_gauge(render::Canvas2D &canvas, float x, float y, render::Color color,
                         std::optional<PowerMode> mode);

 private:
  PowerProfiles &profiles_;
  plainroot_ui_button_activated_fn open_ = nullptr;
  void *open_data_ = nullptr;
  plainroot_ui_context *bar_ = nullptr;
  plainroot_ui_widget *button_ = nullptr;
  plainroot_ui_widget *group_ = nullptr;
  plainroot_ui_widget *status_ = nullptr;
  std::array<plainroot_ui_widget *, 3> choices_{};
  bool syncing_ = false;
};

} // namespace plainroot::panel
