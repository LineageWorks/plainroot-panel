#include "panel_placement.hpp"

#include <plainroot/toolkit/toolkit.h>

namespace plainroot::panel {
namespace {

enum class PhysicalEdge : size_t {
  kTop = 0,
  kRight = 1,
  kBottom = 2,
  kLeft = 3,
};

PhysicalEdge resolve_edge(PanelAnchor anchor, LayoutDirection direction) {
  switch (anchor) {
    case PanelAnchor::kTop:
      return PhysicalEdge::kTop;
    case PanelAnchor::kBottom:
      return PhysicalEdge::kBottom;
    case PanelAnchor::kStart:
      return direction == LayoutDirection::kRtl ? PhysicalEdge::kRight
                                                 : PhysicalEdge::kLeft;
    case PanelAnchor::kEnd:
      return direction == LayoutDirection::kRtl ? PhysicalEdge::kLeft
                                                 : PhysicalEdge::kRight;
  }
  return PhysicalEdge::kTop;
}

}  // namespace

PanelPlacement make_panel_placement(PanelAnchor anchor,
                                    LayoutDirection direction,
                                    const std::array<uint32_t, 4> &edge_offsets) {
  const auto edge = resolve_edge(anchor, direction);
  PanelPlacement placement;
  placement.edge_index = static_cast<size_t>(edge);
  const uint32_t edge_offset = edge_offsets[placement.edge_index];
  placement.margins[placement.edge_index] =
      static_cast<int32_t>(edge_offset);
  placement.exclusive_zone =
      static_cast<int32_t>(edge_offset + kPanelThickness);

  switch (edge) {
    case PhysicalEdge::kTop:
      placement.anchors = PLAINROOT_TOOLKIT_LAYER_ANCHOR_TOP |
                          PLAINROOT_TOOLKIT_LAYER_ANCHOR_LEFT |
                          PLAINROOT_TOOLKIT_LAYER_ANCHOR_RIGHT;
      placement.height = kPanelThickness;
      break;
    case PhysicalEdge::kRight:
      placement.anchors = PLAINROOT_TOOLKIT_LAYER_ANCHOR_RIGHT |
                          PLAINROOT_TOOLKIT_LAYER_ANCHOR_TOP |
                          PLAINROOT_TOOLKIT_LAYER_ANCHOR_BOTTOM;
      placement.width = kPanelThickness;
      break;
    case PhysicalEdge::kBottom:
      placement.anchors = PLAINROOT_TOOLKIT_LAYER_ANCHOR_BOTTOM |
                          PLAINROOT_TOOLKIT_LAYER_ANCHOR_LEFT |
                          PLAINROOT_TOOLKIT_LAYER_ANCHOR_RIGHT;
      placement.height = kPanelThickness;
      break;
    case PhysicalEdge::kLeft:
      placement.anchors = PLAINROOT_TOOLKIT_LAYER_ANCHOR_LEFT |
                          PLAINROOT_TOOLKIT_LAYER_ANCHOR_TOP |
                          PLAINROOT_TOOLKIT_LAYER_ANCHOR_BOTTOM;
      placement.width = kPanelThickness;
      break;
  }
  return placement;
}

}  // namespace plainroot::panel
