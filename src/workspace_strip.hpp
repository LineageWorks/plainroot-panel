#ifndef PLAINROOT_PANEL_WORKSPACE_STRIP_HPP
#define PLAINROOT_PANEL_WORKSPACE_STRIP_HPP

#include "compositor_state.hpp"
#include "panel_preferences.hpp"

#include <plainroot/ui/widgets.h>

#include <memory>

namespace plainroot::panel {

std::string workspace_label(const Workspace &workspace,
                            WorkspaceDisplay display = WorkspaceDisplay::name);

class WorkspaceStrip final {
 public:
  using Activate = void (*)(void *user_data, const Workspace &workspace);

  using ShowMenu = void (*)(void *user_data, plainroot_ui_widget *anchor);

  bool update(plainroot_ui_context *context, plainroot_ui_widget *group,
              const CompositorOutput &output, uint32_t width,
              Activate activate, void *user_data, ShowMenu show_menu,
              WorkspaceDisplay display = WorkspaceDisplay::name);

 private:
  struct Control {
    Workspace workspace;
    plainroot_ui_widget *widget = nullptr;
    Activate activate = nullptr;
    void *user_data = nullptr;
    bool selected = false;
    bool enabled = true;
    ShowMenu show_menu = nullptr;
  };
  std::vector<std::unique_ptr<Control>> controls_;
  WorkspaceDisplay display_ = WorkspaceDisplay::name;
};

}  // namespace plainroot::panel

#endif
