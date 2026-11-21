#ifndef PLAINROOT_PANEL_OUTPUTS_HPP
#define PLAINROOT_PANEL_OUTPUTS_HPP

#include "panel_config.hpp"

#include <plainroot/toolkit/toolkit.h>

#include <map>
#include <memory>
#include <span>
#include <utility>

namespace plainroot::panel {

// Reconcile a complete snapshot by output ID. A scale or geometry change
// updates the existing surface. A reconnected output can have a new ID.
template<class Surface, class Create, class Update>
bool reconcile_output_surfaces(
    const PanelConfiguration &configuration,
    std::span<const plainroot_toolkit_output_v1> outputs,
    std::map<uint64_t, std::unique_ptr<Surface>> &surfaces,
    Create create, Update update) {
  std::map<uint64_t, const plainroot_toolkit_output_v1 *> eligible;
  for (const auto &output : outputs)
    if (configuration.matches(output.name))
      eligible.emplace(output.output_id, &output);

  std::erase_if(surfaces, [&eligible](const auto &entry) {
    return !eligible.contains(entry.first);
  });
  for (const auto &[id, output] : eligible) {
    if (const auto existing = surfaces.find(id); existing != surfaces.end()) {
      update(*existing->second, *output);
      continue;
    }
    auto surface = create(*output);
    if (!surface) return false;
    surfaces.emplace(id, std::move(surface));
  }
  return true;
}

}  // namespace plainroot::panel

#endif
