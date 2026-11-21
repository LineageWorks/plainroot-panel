#ifndef PLAINROOT_PANEL_POWER_INDICATOR_HPP
#define PLAINROOT_PANEL_POWER_INDICATOR_HPP

#include "power_state.hpp"

#include <plainroot/ui/widgets.h>

namespace plainroot::panel {

class PowerIndicator final {
 public:
  plainroot_ui_widget *build(plainroot_ui_context *context);
  bool update(PowerState state);

 private:
  int draw(const plainroot_ui_rect_v1 &bounds,
           plainroot_render_command_list_v2 *commands) const;

  plainroot_ui_context *context_ = nullptr;
  plainroot_ui_widget *group_ = nullptr;
  plainroot_ui_widget *percentage_ = nullptr;
  PowerState state_;
};

}  // namespace plainroot::panel

#endif
