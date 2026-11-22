#ifndef PLAINROOT_STATUS_BAR_VIEW_HPP
#define PLAINROOT_STATUS_BAR_VIEW_HPP

#include "power_indicator.hpp"

#include <plainroot/ui/widgets.h>

#include <string_view>

namespace plainroot::panel {

plainroot_ui_context *create_status_bar_context(const char *language);

struct StatusBarView final {
  plainroot_ui_widget *workspaces = nullptr;
  plainroot_ui_widget *edit_actions = nullptr;
  plainroot_ui_widget *title = nullptr;
  plainroot_ui_widget *tray = nullptr;
  plainroot_ui_widget *volume = nullptr;
  plainroot_ui_widget *power = nullptr;
  plainroot_ui_widget *keyboard_layout = nullptr;
  plainroot_ui_widget *clock = nullptr;
  plainroot_ui_widget *session_menu = nullptr;

  bool build(plainroot_ui_context *context, std::string_view clock_text,
             plainroot_ui_button_activated_fn exit_edit_mode = nullptr, void *data = nullptr);
  bool set_widget_editing(bool editing, uint32_t width);
  bool set_compositor_labels(std::string_view window_title,
                             std::string_view keyboard_short,
                             std::string_view keyboard_full);
  bool set_power(PowerState state) { return power_indicator_.update(state); }

 private:
  plainroot_ui_widget *exit_button_ = nullptr;
  PowerIndicator power_indicator_;
};

}  // namespace plainroot::panel

#endif
