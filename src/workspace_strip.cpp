#include "workspace_strip.hpp"

#include <plainroot/i18n/i18n.h>

#include <algorithm>
#include <array>
#include <span>

namespace plainroot::panel {
namespace {

std::string display_name(const Workspace &workspace) {
  if (workspace.id > 0 && workspace.name == std::to_string(workspace.id) &&
      workspace.id < 1000000) {
    std::array<char, 32> text{};
    size_t length = 0;
    if (plainroot_i18n_format_number_for_tag_v1(
            nullptr, static_cast<double>(workspace.id), 1, 0, 0, 0,
            text.data(), text.size(), &length) == PLAINROOT_I18N_RESULT_OK)
      return {text.data(), length};
  }
  return workspace.name;
}

std::span<const Workspace> visible_workspaces(const CompositorOutput &output,
                                              uint32_t width) {
  const std::span list(output.workspaces);
  const std::size_t limit = width < 600 ? 3 : (width < 1000 ? 4 : 6);
  if (list.size() <= limit) return list;
  const auto active = std::ranges::find_if(list, [&](const Workspace &value) {
    return output.active_workspace && value.id == output.active_workspace->id;
  });
  const auto index = static_cast<size_t>(active - list.begin());
  const auto offset = index > limit / 2 ? index - limit / 2 : 0;
  return list.subspan(std::min(offset, list.size() - limit), limit);
}

}  // namespace

bool WorkspaceStrip::update(plainroot_ui_context *context,
                             plainroot_ui_widget *group,
                             const CompositorOutput &output, uint32_t width,
                             Activate activate, void *user_data) {
  const auto visible = visible_workspaces(output, width);
  if (!std::ranges::equal(visible, controls_, {}, std::identity{},
      [](const auto &control) -> const Workspace & { return control->workspace; })) {
    for (const auto &control : controls_)
      plainroot_ui_widget_destroy_subtree_v1(control->widget);
    controls_.clear();
    controls_.reserve(visible.size());
    for (const auto &workspace : visible) {
      auto control = std::make_unique<Control>();
      control->workspace = workspace;
      control->activate = activate;
      control->user_data = user_data;
      const auto text = display_name(workspace);
      control->widget = plainroot_ui_chip_create_v1(context,
          PLAINROOT_UI_CHIP_FILTER, text.data(), static_cast<uint32_t>(text.size()),
          0, 0, [](void *data, plainroot_ui_widget *widget) {
            const auto &control = *static_cast<Control *>(data);
            plainroot_ui_chip_set_selected_v1(widget, control.selected);
            if (!control.selected && control.activate != nullptr)
              control.activate(control.user_data, control.workspace);
          }, control.get());
      if (control->widget == nullptr) return false;
      if (plainroot_ui_widget_add_child_v1(group, control->widget) !=
          PLAINROOT_UI_RESULT_OK) {
        plainroot_ui_widget_destroy_subtree_v1(control->widget);
        return false;
      }
      controls_.push_back(std::move(control));
    }
  }

  for (const auto &control : controls_) {
    const bool selected = output.active_workspace &&
        output.active_workspace->id == control->workspace.id;
    if (control->selected == selected) continue;
    if (plainroot_ui_chip_set_selected_v1(control->widget, selected) !=
        PLAINROOT_UI_RESULT_OK)
      return false;
    control->selected = selected;
  }
  return true;
}

}  // namespace plainroot::panel
