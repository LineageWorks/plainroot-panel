#include "workspace_strip.hpp"

#include <plainroot/i18n/i18n.h>
#include <plainroot/ui/style.h>

#include <algorithm>
#include <array>
#include <charconv>

namespace plainroot::panel {
namespace {

std::string localize_number(std::string_view label) {
  const auto *begin = label.data();
  const auto *end = begin + label.size();
  unsigned number = 0;
  const auto parsed = std::from_chars(begin, end, number);
  if (parsed.ec == std::errc{} && parsed.ptr == end &&
      number > 0 && number < 1000000 && label.front() != '0') {
    std::array<char, 32> text{};
    size_t length = 0;
    if (plainroot_i18n_format_number_for_tag_v1(
            nullptr, static_cast<double>(number), 1, 0, 0, 0,
            text.data(), text.size(), &length) == PLAINROOT_I18N_RESULT_OK)
      return {text.data(), length};
  }
  return std::string(label);
}

std::vector<Workspace> visible_workspaces(const CompositorOutput &output,
                                              uint32_t width, bool menu) {
  std::vector<Workspace> regular, debug;
  for (const auto &workspace : output.workspaces)
    (workspace.debug ? debug : regular).push_back(workspace);
  const std::size_t limit = menu ? 1 : (width < 1000 ? 4 : 6);
  if (regular.size() > limit) {
    const auto active = std::ranges::find_if(regular, [&](const Workspace &value) {
      return output.active_workspace && value.same_workspace(*output.active_workspace);
    });
    const auto index = active == regular.end() ? 0 : static_cast<size_t>(active - regular.begin());
    const auto offset = std::min(index > limit / 2 ? index - limit / 2 : 0, regular.size() - limit);
    regular.erase(regular.begin(), regular.begin() + offset);
    regular.resize(limit);
  }
  regular.insert(regular.end(), debug.begin(), debug.end());
  return regular;
}

}  // namespace

std::string workspace_label(const Workspace &workspace, WorkspaceDisplay display) {
  if (workspace.debug) return workspace.name.substr(debug_workspace_prefix.size());
  if (!workspace.id_is_number || workspace.id <= 0)
    return localize_number(workspace.name);
  const auto id = std::to_string(workspace.id);
  if (display == WorkspaceDisplay::id || workspace.name.empty() || workspace.name == id)
    return localize_number(id);
  if (display == WorkspaceDisplay::id_and_name)
    return localize_number(id) + ": " + workspace.name;
  return localize_number(workspace.name);
}

bool WorkspaceStrip::update(plainroot_ui_context *context,
                             plainroot_ui_widget *group,
                             const CompositorOutput &output, uint32_t width,
                             Activate activate, void *user_data, ShowMenu show_menu,
                             WorkspaceDisplay display) {
  const auto open = width < 600 ? show_menu : nullptr;
  const auto visible = visible_workspaces(output, width, open != nullptr);
  if (display != display_ || !std::ranges::equal(visible, controls_,
          [open](const Workspace &workspace, const auto &control) {
            return control->workspace == workspace && control->show_menu == (workspace.debug ? nullptr : open);
          })) {
    for (const auto &control : controls_)
      plainroot_ui_widget_destroy_subtree_v1(control->widget);
    controls_.clear();
    controls_.reserve(visible.size());
    for (const auto &workspace : visible) {
      auto control = std::make_unique<Control>();
      control->workspace = workspace;
      control->activate = activate;
      control->user_data = user_data;
      const auto text = workspace_label(workspace, display);
      control->show_menu = workspace.debug ? nullptr : open;
      control->widget = plainroot_ui_chip_create_v2(context,
          PLAINROOT_UI_CHIP_FILTER, text.data(), static_cast<uint32_t>(text.size()),
          0, 0, 0, [](void *data, plainroot_ui_widget *widget) {
            const auto &control = *static_cast<Control *>(data);
            plainroot_ui_chip_set_selected_v1(widget, control.selected);
            if (control.show_menu != nullptr) {
              control.show_menu(control.user_data, widget);
              return;
            }
            if ((!control.selected || control.workspace.debug) && control.workspace.activatable && control.activate != nullptr)
              control.activate(control.user_data, control.workspace);
          }, control.get());
      if (control->widget == nullptr) return false;
      if (control->show_menu != nullptr) {
        const std::string_view name = plainroot_i18n_gettext_v1("plainroot-panel", "Workspaces");
        plainroot_ui_widget_set_accessible_name_v1(control->widget, name.data(), name.size());
        plainroot_ui_widget_set_accessible_description_v1(control->widget, text.data(), text.size());
      }
      if (plainroot_ui_widget_add_child_v1(group, control->widget) !=
          PLAINROOT_UI_RESULT_OK) {
        plainroot_ui_widget_destroy_subtree_v1(control->widget);
        return false;
      }
      controls_.push_back(std::move(control));
    }
    display_ = display;
  }

  const bool menu_has_actions = open != nullptr &&
      std::ranges::any_of(output.workspaces, &Workspace::activatable);
  for (const auto &control : controls_) {
    const bool enabled = control->show_menu != nullptr ? menu_has_actions : control->workspace.activatable;
    if (enabled != control->enabled) {
      if (plainroot_ui_widget_set_enabled_v1(control->widget, enabled) != PLAINROOT_UI_RESULT_OK)
        return false;
      control->enabled = enabled;
    }
    const bool selected = output.active_workspace &&
        control->workspace.same_workspace(*output.active_workspace);
    if (control->selected == selected) continue;
    if (plainroot_ui_chip_set_selected_v1(control->widget, selected) !=
        PLAINROOT_UI_RESULT_OK)
      return false;
    control->selected = selected;
  }
  return true;
}

}  // namespace plainroot::panel
