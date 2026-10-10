#ifndef LATTICE_PANEL_CONFIG_HPP
#define LATTICE_PANEL_CONFIG_HPP

#include <array>
#include <string>
#include <vector>

namespace lattice::panel {

struct PanelDefinition final {
  std::string id;
  std::string monitor;
  std::string background;
  std::array<float, 4> clear_color{0.0F, 0.0F, 0.0F, 1.0F};
};

struct PanelConfiguration final {
  std::vector<PanelDefinition> panels;
};

std::string default_config_path();
bool load_configuration(const std::string &path,
                        PanelConfiguration *configuration,
                        std::string *error);

}  // namespace lattice::panel

#endif
