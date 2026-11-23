#ifndef PLAINROOT_PANEL_SETTINGS_HPP
#define PLAINROOT_PANEL_SETTINGS_HPP

#include "panel_preferences.hpp"

#include <plainroot/ui/widgets.h>

namespace plainroot::panel {

class PanelSettings final {
 public:
  using Change = bool (*)(void *, const PanelPreferences &);

  plainroot_ui_widget *build(plainroot_ui_context *context, const PanelPreferences &preferences,
                             Change change, void *data);
  void refresh(const PanelPreferences &preferences);

 private:
  void changed(plainroot_ui_widget *control);

  const PanelPreferences *preferences_ = nullptr;
  Change change_ = nullptr;
  void *data_ = nullptr;
  bool refreshing_ = false;
  plainroot_ui_widget *format_ = nullptr;
  plainroot_ui_widget *seconds_ = nullptr;
  plainroot_ui_widget *theme_ = nullptr;
  plainroot_ui_widget *workspaces_ = nullptr;
  plainroot_ui_widget *error_ = nullptr;
};

}  // namespace plainroot::panel

#endif
