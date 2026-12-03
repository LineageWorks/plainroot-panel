#ifndef PLAINROOT_PANEL_COMPOSITOR_STATE_HPP
#define PLAINROOT_PANEL_COMPOSITOR_STATE_HPP

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace plainroot::panel {

inline constexpr std::string_view debug_workspace_prefix = "special:plainroot-debug-";

struct Workspace {
  int64_t id = 0;
  std::string name;
  bool activatable = true;
  bool id_is_number = true;
  bool debug = false;
  bool same_workspace(const Workspace &other) const {
    if (debug || other.debug) return debug && other.debug && name == other.name;
    return id == other.id;
  }
  bool operator==(const Workspace &) const = default;
};

struct CompositorOutput {
  std::optional<Workspace> active_workspace;
  std::vector<Workspace> workspaces;
  std::string active_title;
  bool operator==(const CompositorOutput &) const = default;
};

struct KeyboardLayout {
  std::string short_name;
  std::string full_name;
  bool operator==(const KeyboardLayout &) const = default;
};

struct CompositorState {
  std::map<std::string, CompositorOutput, std::less<>> outputs;
  std::string focused_output;
  KeyboardLayout keyboard_layout;
  bool widget_editing = false;
  bool operator==(const CompositorState &) const = default;
};

using WorkspaceNames = std::map<int64_t, std::string>;

WorkspaceNames parse_hyprland_workspace_names(std::string_view rules);
std::optional<CompositorState> parse_hyprland_state(
    std::string_view monitors, std::string_view workspaces,
    std::string_view active_window, std::string_view devices,
    const WorkspaceNames &default_names = {});

}  // namespace plainroot::panel

#endif
