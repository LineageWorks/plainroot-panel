#include "status_bar_view.hpp"
#include "workspace_strip.hpp"

#include <array>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string_view>

namespace {

bool require(bool condition, const char *message) {
  if (!condition) std::fprintf(stderr, "%s\n", message);
  return condition;
}

plainroot_ui_rect_v1 bounds(plainroot_ui_widget *widget) {
  plainroot_ui_rect_v1 result{};
  result.struct_size = sizeof(result);
  if (plainroot_ui_widget_bounds_v1(widget, &result) != PLAINROOT_UI_RESULT_OK)
    result.width = -1;
  return result;
}

bool set_text(plainroot_ui_widget *widget, std::string_view text) {
  return plainroot_ui_widget_set_text_v1(
      widget, text.data(), static_cast<uint32_t>(text.size())) ==
      PLAINROOT_UI_RESULT_OK;
}

bool add_sample(plainroot_ui_context *context, plainroot_ui_widget *group,
                std::string_view text) {
  auto *widget = plainroot_ui_label_create_v1(
      context, text.data(), static_cast<uint32_t>(text.size()),
      PLAINROOT_UI_COLOR_ON_SURFACE_V3, 0);
  return plainroot_ui_widget_add_child_v1(group, widget) ==
      PLAINROOT_UI_RESULT_OK;
}

bool check_layout(const char *language, bool rtl) {
  using plainroot::panel::PowerActivity;
  using plainroot::panel::StatusBarView;
  const auto context = std::unique_ptr<plainroot_ui_context,
      decltype(&plainroot_ui_context_destroy)>(
          plainroot::panel::create_status_bar_context(language),
          plainroot_ui_context_destroy);
  StatusBarView view;
  if (!require(context && view.build(context.get(), "17:04"),
               "status bar builds using system fonts") ||
      !set_text(view.title, "Notes · ملاحظات") ||
      !view.set_power({PowerActivity::charging, 85, false}) ||
      !set_text(view.keyboard_layout, "EN") ||
      !add_sample(context.get(), view.workspaces, "1  2  3") ||
      !add_sample(context.get(), view.tray, "Mail") ||
      !add_sample(context.get(), view.tray, "Sync"))
    return false;
  for (auto *indicator : {view.tray, view.keyboard_layout})
    if (plainroot_ui_widget_set_visible_v1(indicator, true) != PLAINROOT_UI_RESULT_OK)
      return false;

  const auto layout = [&](float width) {
    const plainroot_ui_rect_v1 rect{sizeof(rect), 0, 0, width, 36};
    return plainroot_ui_context_layout_v1(context.get(), &rect) ==
        PLAINROOT_UI_RESULT_OK;
  };
  const auto before = [rtl](plainroot_ui_rect_v1 first, plainroot_ui_rect_v1 second) {
    return rtl ? first.x >= second.x + second.width
               : first.x + first.width <= second.x;
  };
  for (float width : std::array{390.0F, 768.0F, 844.0F, 1024.0F, 1366.0F}) {
    if (!layout(width)) return false;
    const auto title = bounds(view.title);
    if (!require(title.width > 0, "the active title stays visible") ||
        !require(width < 768 ||
                     std::abs(title.x + title.width / 2 - width / 2) < 1,
                 "the active title aligns to the monitor midpoint when it fits") ||
        !require(before(bounds(view.workspaces), title) &&
                     before(title, bounds(view.tray)) &&
                     before(bounds(view.tray), bounds(view.power)) &&
                     before(bounds(view.power), bounds(view.keyboard_layout)) &&
                     before(bounds(view.keyboard_layout), bounds(view.clock)),
                 "status bar keeps all indicators in fixed logical order"))
      return false;
  }

  if (!set_text(view.title,
      "Meeting notes — تقرير عربي عن المستند المفتوح — "
      "a long English and Arabic title with a long filename and an emoji 📄") ||
      !layout(1366))
    return false;
  const float expanded = bounds(view.title).width;
  if (!layout(390)) return false;
  const auto title = bounds(view.title);
  return require(title.width > 0 && title.width < expanded &&
                     before(bounds(view.workspaces), title) &&
                     before(title, bounds(view.tray)),
                 "a long mixed-direction title stays between the side groups");
}

bool check_workspace_controls() {
  using namespace plainroot::panel;
  const auto context = std::unique_ptr<plainroot_ui_context,
      decltype(&plainroot_ui_context_destroy)>(
          create_status_bar_context("en"), plainroot_ui_context_destroy);
  StatusBarView view;
  if (!context || !view.build(context.get(), "17:04")) return false;
  WorkspaceStrip strip;
  CompositorOutput output;
  for (int id = 1; id <= 7; ++id)
    output.workspaces.push_back({id, std::to_string(id)});
  output.active_workspace = output.workspaces[3];
  int64_t requested_workspace = 0;
  const auto activate = [](void *data, const Workspace &workspace) {
    *static_cast<int64_t *>(data) = workspace.id;
  };
  const plainroot_ui_rect_v1 bar{sizeof(bar), 0, 0, 390, 36};
  if (!strip.update(context.get(), view.workspaces, output, 390,
                    activate, &requested_workspace) ||
      plainroot_ui_context_layout_v1(context.get(), &bar) != PLAINROOT_UI_RESULT_OK)
    return false;
  size_t count = 0;
  const plainroot_ui_widget *current = nullptr;
  const plainroot_ui_widget *next = nullptr;
  if (plainroot_ui_widget_accessibility_child_count_v1(view.workspaces, &count) !=
          PLAINROOT_UI_RESULT_OK ||
      plainroot_ui_widget_accessibility_child_at_v1(view.workspaces, 1, &current) !=
          PLAINROOT_UI_RESULT_OK ||
      plainroot_ui_widget_accessibility_child_at_v1(view.workspaces, 2, &next) !=
          PLAINROOT_UI_RESULT_OK)
    return false;
  uint32_t active = 0;
  uint32_t next_selected = 0;
  return require(count == 3 &&
                     plainroot_ui_chip_get_selected_v1(current, &active) ==
                         PLAINROOT_UI_RESULT_OK && active != 0,
                 "the compact workspace strip preserves the current workspace") &&
         require(plainroot_ui_widget_accessibility_perform_action_v1(
                     const_cast<plainroot_ui_widget *>(next),
                     PLAINROOT_UI_ACCESSIBILITY_ACTION_DEFAULT) == PLAINROOT_UI_RESULT_OK &&
                     requested_workspace == 5 &&
                     plainroot_ui_chip_get_selected_v1(next, &next_selected) ==
                         PLAINROOT_UI_RESULT_OK && next_selected == 0,
                 "activation requests the target and waits for compositor confirmation");
}

bool check_power_emission() {
  using namespace plainroot::panel;
  const auto context = std::unique_ptr<plainroot_ui_context,
      decltype(&plainroot_ui_context_destroy)>(
          create_status_bar_context("en"), plainroot_ui_context_destroy);
  const auto commands = std::unique_ptr<plainroot_render_command_list_v2,
      decltype(&plainroot_render_command_list_v2_destroy)>(
          plainroot_render_command_list_v2_create(),
          plainroot_render_command_list_v2_destroy);
  StatusBarView view;
  if (!context || !commands || !view.build(context.get(), "17:04")) return false;
  const plainroot_ui_rect_v1 bounds{sizeof(bounds), 0, 0, 390, 36};
  const std::array states{
      PowerState{},
      PowerState{PowerActivity::discharging, 72, true},
      PowerState{PowerActivity::charging, 81, false},
      PowerState{PowerActivity::battery, std::nullopt, false},
      PowerState{PowerActivity::empty, 0, true},
      PowerState{PowerActivity::mains, std::nullopt, false},
      PowerState{},
  };
  for (const auto &state : states) {
    plainroot_render_command_list_v2_clear(commands.get());
    if (!require(view.set_power(state) &&
                     plainroot_ui_context_layout_v1(context.get(), &bounds) == PLAINROOT_UI_RESULT_OK &&
                     plainroot_ui_context_emit_v1(context.get(), commands.get()) == PLAINROOT_UI_RESULT_OK,
                 "every power state emits valid render commands"))
      return false;
    uint8_t visible = 0;
    if (!require(plainroot_ui_widget_get_visible_v1(view.power, &visible) ==
                     PLAINROOT_UI_RESULT_OK &&
                     (visible != 0) == (state.activity != PowerActivity::unavailable),
                 "an unavailable power provider leaves the power slot hidden"))
      return false;
  }
  return true;
}

}  // namespace

int main() {
  return check_layout("en", false) && check_layout("ar", true) &&
      check_layout("he", true) && check_workspace_controls() &&
      check_power_emission() ? 0 : 1;
}
