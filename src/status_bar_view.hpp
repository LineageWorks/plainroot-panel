#ifndef PLAINROOT_STATUS_BAR_VIEW_HPP
#define PLAINROOT_STATUS_BAR_VIEW_HPP

#include "power_indicator.hpp"

#include <plainroot/toolkit/toolkit.h>

#include <memory>
#include <string_view>

namespace plainroot::panel {

using StatusBarFonts = std::unique_ptr<plainroot_toolkit_font_set,
    decltype(&plainroot_toolkit_font_set_destroy)>;
StatusBarFonts resolve_status_bar_fonts(const char *language);
plainroot_ui_context *create_status_bar_context(
    const char *language,
    const plainroot_toolkit_font_set *prepared_fonts = nullptr);

struct StatusBarView final {
  plainroot_ui_widget *workspaces = nullptr;
  plainroot_ui_widget *edit_actions = nullptr;
  plainroot_ui_widget *title = nullptr;
  plainroot_ui_widget *tray = nullptr;
  plainroot_ui_widget *notifications = nullptr;
  plainroot_ui_widget *battery_button = nullptr;
  plainroot_ui_widget *network = nullptr;
  plainroot_ui_widget *volume = nullptr;
  plainroot_ui_widget *profile = nullptr;
  plainroot_ui_widget *power = nullptr;
  plainroot_ui_widget *keyboard_layout = nullptr;
  plainroot_ui_widget *clock = nullptr;
  plainroot_ui_widget *session_menu = nullptr;

  bool build(plainroot_ui_context *context, std::string_view clock_text,
             plainroot_ui_button_activated_fn exit_edit_mode = nullptr, void *data = nullptr,
             plainroot_ui_button_activated_fn open_status = nullptr);
  void set_compact(bool compact);
  bool set_widget_editing(bool editing, uint32_t width);
  bool set_title(std::string_view window_title);
  bool set_keyboard_label(std::string_view keyboard_short, std::string_view keyboard_full);
  bool set_power(PowerState state);

 private:
  plainroot_ui_widget *exit_button_ = nullptr;
  PowerIndicator power_indicator_;
  bool compact_ = false;
  bool has_battery_ = false;
  bool has_layout_ = false;
};

}  // namespace plainroot::panel

#endif
