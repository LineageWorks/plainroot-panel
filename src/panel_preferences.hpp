#ifndef PLAINROOT_PANEL_PREFERENCES_HPP
#define PLAINROOT_PANEL_PREFERENCES_HPP

#include <cstdint>
#include <filesystem>
#include <string>

namespace plainroot::panel {

enum class PanelTheme : int32_t { system, light, dark };
enum class WorkspaceDisplay : int32_t { name, id, id_and_name };

struct PanelPreferences {
  bool twelve_hour_clock = false;
  bool show_seconds = false;
  PanelTheme theme = PanelTheme::system;
  WorkspaceDisplay workspaces = WorkspaceDisplay::name;
  std::string theme_id;

  bool operator==(const PanelPreferences &) const = default;
};

std::filesystem::path panel_preferences_path();
PanelPreferences load_panel_preferences(const std::filesystem::path &path);
bool save_panel_preferences(const std::filesystem::path &path, const PanelPreferences &preferences);
std::string panel_clock_text(unsigned hour, unsigned minute, unsigned second,
                             const PanelPreferences &preferences);

}  // namespace plainroot::panel

#endif
