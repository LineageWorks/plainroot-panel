#ifndef PLAINROOT_PANEL_CONFIG_HPP
#define PLAINROOT_PANEL_CONFIG_HPP

#include <array>
#include <string>
#include <string_view>
#include <vector>

namespace plainroot::panel {

struct MonitorSelection final {
  bool all = false;
  std::vector<std::string> names;

  bool matches(std::string_view name) const;
};

enum class PanelAnchor {
  kTop,
  kBottom,
  kStart,
  kEnd,
};

enum class LayoutDirection {
  kLtr,
  kRtl,
};

struct PanelDefinition final {
  std::string id;
  MonitorSelection monitors;
  MonitorSelection deny_monitors;
  PanelAnchor anchor = PanelAnchor::kTop;
  LayoutDirection direction = LayoutDirection::kLtr;
  std::string background;
  std::array<float, 4> clear_color{0.0F, 0.0F, 0.0F, 1.0F};
};

struct PanelConfiguration final {
  std::vector<PanelDefinition> panels;
};

std::string default_config_path();
bool load_configuration(const std::string &path,
                        PanelConfiguration *configuration,
                        std::string *error,
                        LayoutDirection default_direction =
                            LayoutDirection::kLtr);

}  // namespace plainroot::panel

#endif
