#ifndef PLAINROOT_PANEL_WAYLAND_COMPOSITOR_PROVIDER_HPP
#define PLAINROOT_PANEL_WAYLAND_COMPOSITOR_PROVIDER_HPP

#include "compositor_state.hpp"

#include <sys/types.h>

#include <memory>

namespace plainroot::panel {

// Reads the optional workspace and activation protocols on a private connection.
// All updates and requests run on the application thread.
class WaylandCompositorProvider final {
 public:
  using Updated = void (*)(void *user_data, CompositorState state);

  WaylandCompositorProvider(Updated callback, void *user_data);
  ~WaylandCompositorProvider();

  bool start();
  void stop();
  pid_t compositor_pid() const;
  bool activate_workspace(const Workspace &workspace);

 private:
  struct Connection;
  std::unique_ptr<Connection> connection_;
  Updated callback_;
  void *user_data_;
};

}  // namespace plainroot::panel

#endif
