#ifndef PLAINROOT_PANEL_CONFIG_HPP
#define PLAINROOT_PANEL_CONFIG_HPP

#include <string>
#include <string_view>
#include <vector>

namespace plainroot::panel {

struct MonitorSelection final {
  bool all = false;
  std::vector<std::string> names;

  bool matches(std::string_view name) const;
};

struct OutputFilter final {
  MonitorSelection monitors;
  MonitorSelection deny_monitors;
};

struct PanelConfiguration final {
  std::vector<OutputFilter> filters;
  bool migrated_layout = false;

  bool matches(std::string_view output_name) const;
};

std::string default_config_path();
bool load_configuration(const std::string &path,
                        PanelConfiguration *configuration,
                        std::string *error);

}  // namespace plainroot::panel

#endif
