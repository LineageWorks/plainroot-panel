#ifndef PLAINROOT_PANEL_PLACEMENT_HPP
#define PLAINROOT_PANEL_PLACEMENT_HPP

#include "panel_config.hpp"

#include <array>
#include <cstddef>
#include <cstdint>

namespace plainroot::panel {

constexpr uint32_t kPanelThickness = 36;

struct PanelPlacement final {
  uint32_t anchors = 0;
  uint32_t width = 0;
  uint32_t height = 0;
  int32_t exclusive_zone = 0;
  std::array<int32_t, 4> margins{};
  size_t edge_index = 0;
};

PanelPlacement make_panel_placement(PanelAnchor anchor,
                                    LayoutDirection direction,
                                    const std::array<uint32_t, 4> &edge_offsets);

}  // namespace plainroot::panel

#endif
