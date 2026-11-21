#ifndef PLAINROOT_PANEL_WORKSPACE_STRIP_HPP
#define PLAINROOT_PANEL_WORKSPACE_STRIP_HPP

#include "compositor_state.hpp"

#include <plainroot/ui/widgets.h>

#include <memory>

namespace plainroot::panel {

class WorkspaceStrip final {
 public:
  using Activate = void (*)(void *user_data, const Workspace &workspace);

  bool update(plainroot_ui_context *context, plainroot_ui_widget *group,
              const CompositorOutput &output, uint32_t width,
              Activate activate, void *user_data);

 private:
  struct Control {
    Workspace workspace;
    plainroot_ui_widget *widget = nullptr;
    Activate activate = nullptr;
    void *user_data = nullptr;
    bool selected = false;
  };
  std::vector<std::unique_ptr<Control>> controls_;
};

}  // namespace plainroot::panel

#endif
