#ifndef PLAINROOT_STATUS_BAR_VIEW_HPP
#define PLAINROOT_STATUS_BAR_VIEW_HPP

#include <plainroot/ui/widgets.h>

#include <string_view>

namespace plainroot::panel {

plainroot_ui_context *create_status_bar_context(const char *language);

struct StatusBarView final {
  plainroot_ui_widget *workspaces = nullptr;
  plainroot_ui_widget *title = nullptr;
  plainroot_ui_widget *tray = nullptr;
  plainroot_ui_widget *power = nullptr;
  plainroot_ui_widget *keyboard_layout = nullptr;
  plainroot_ui_widget *clock = nullptr;

  bool build(plainroot_ui_context *context, std::string_view clock_text);
  bool set_compositor_labels(std::string_view window_title,
                             std::string_view keyboard_short,
                             std::string_view keyboard_full);
};

}  // namespace plainroot::panel

#endif
