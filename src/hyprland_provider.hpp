#ifndef PLAINROOT_PANEL_HYPRLAND_PROVIDER_HPP
#define PLAINROOT_PANEL_HYPRLAND_PROVIDER_HPP

#include "compositor_state.hpp"

#include <sys/types.h>

#include <filesystem>
#include <mutex>
#include <optional>
#include <thread>

namespace plainroot::panel {

class HyprlandProvider final {
 public:
  using Updated = void (*)(void *user_data, CompositorState state);

  HyprlandProvider(Updated callback, void *user_data);
  ~HyprlandProvider();

  // The runtime path is normally obtained from the process environment.
  bool start(const std::filesystem::path &instance);
  bool activate_workspace(const Workspace &workspace);

 private:
  void run(const std::filesystem::path &instance, std::stop_token stop);
  void publish(CompositorState state);
  void deliver();

  Updated callback_;
  void *user_data_;
  int command_fd_ = -1;
  int update_fd_ = -1;
  unsigned update_source_ = 0;
  std::mutex mutex_;
  std::optional<Workspace> activation_;
  std::optional<CompositorState> latest_;
  std::jthread worker_;
};

std::filesystem::path hyprland_instance_path();
bool hyprland_matches_compositor(const std::filesystem::path &instance, pid_t compositor_pid);

}  // namespace plainroot::panel

#endif
