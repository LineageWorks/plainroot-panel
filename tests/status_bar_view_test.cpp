#include "status_bar_view.hpp"
#include "network_control.hpp"
#include "power_profile_control.hpp"
#include "workspace_strip.hpp"

#include <plainroot/ui/style.h>

#include <glib.h>

#include <algorithm>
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

bool check_traffic_readout(plainroot_ui_context *context, plainroot_ui_rect_v1 graph) {
  plainroot::render::CommandListV2 commands;
  if (plainroot_ui_context_emit_v1(context, commands.native_handle()) != PLAINROOT_UI_RESULT_OK)
    return false;
  float label_bottom = -1;
  float plot_top = graph.y + graph.height;
  unsigned fills = 0;
  for (size_t i = 0; i < commands.size(); ++i) {
    plainroot::render::CommandV2 command{};
    if (!commands.get(i, &command)) return false;
    const auto &draw = command.base;
    if (draw.x < graph.x || draw.x >= graph.x + graph.width) continue;
    if (draw.type == PLAINROOT_RENDER_COMMAND_TEXT_LAYOUT && draw.has_clip)
      label_bottom = label_bottom < 0 ? draw.clip_y + draw.clip_height
          : std::min(label_bottom, draw.clip_y + draw.clip_height);
    if (draw.type == PLAINROOT_RENDER_COMMAND_PATH_FILL) {
      plot_top = std::min(plot_top, draw.y);
      ++fills;
    }
  }
  if (fills != 2 || label_bottom <= graph.y || label_bottom > plot_top) {
    std::fprintf(stderr, "Traffic plot has %u fills, label bottom %.1f, plot top %.1f, graph %.1f×%.1f\n",
                 fills, label_bottom, plot_top, graph.width, graph.height);
    return false;
  }
  return true;
}

bool check_layout(const char *language, bool rtl, bool enlarged = false) {
  using plainroot::panel::PowerActivity;
  using plainroot::panel::StatusBarView;
  const auto context = std::unique_ptr<plainroot_ui_context,
      decltype(&plainroot_ui_context_destroy)>(
          plainroot::panel::create_status_bar_context(language),
          plainroot_ui_context_destroy);
  StatusBarView view;
  if (enlarged) {
    plainroot_ui_theme_v3 theme{};
    theme.struct_size = sizeof(theme);
    if (!context || plainroot_ui_theme_default_v3(PLAINROOT_UI_THEME_DARK, &theme) !=
                        PLAINROOT_UI_RESULT_OK)
      return false;
    theme.base.base.font_size = 22;
    if (plainroot_ui_context_set_theme_v3(context.get(), &theme) != PLAINROOT_UI_RESULT_OK)
      return false;
  }
  plainroot::panel::NetworkTraffic traffic;
  plainroot::panel::NetworkProvider provider([](void *) {}, nullptr);
  plainroot::panel::NetworkControl network(nullptr, provider, traffic);
  traffic.update(plainroot::system_info::NetworkSnapshot{1, {{2, "eth0", 0, 0}}});
  traffic.update(plainroot::system_info::NetworkSnapshot{1'000'000'001, {{2, "eth0", 2'500'000, 250'000}}});
  traffic.update(plainroot::system_info::NetworkSnapshot{2'000'000'001, {{2, "eth0", 2'600'000, 1'850'000}}});
  if (!require(context && view.build(context.get(), "17:04"),
               "status bar builds using system fonts") ||
      !require(set_text(view.title, "Notes · ملاحظات") &&
                   view.set_power({PowerActivity::charging, 85, false}) &&
                   set_text(view.keyboard_layout, "EN") &&
                   add_sample(context.get(), view.tray, "Mail") &&
                   network.build(context.get(), view.network, [](void *, plainroot_ui_widget *) {}, nullptr) &&
                   add_sample(context.get(), view.volume, "Vol"),
               "status bar sample content builds"))
    return false;
  network.sync_traffic();
  auto *second_tray_item = plainroot_ui_label_create_v1(
      context.get(), "Sync", 4, PLAINROOT_UI_COLOR_ON_SURFACE_V3, 0);
  if (plainroot_ui_widget_add_child_v1(view.tray, second_tray_item) != PLAINROOT_UI_RESULT_OK)
    return false;
  auto *menu = plainroot_ui_button_create_v1(context.get(), "", 0, 0, nullptr, nullptr);
  if (plainroot_ui_widget_set_minimum_size_v1(menu, 36, 0) != PLAINROOT_UI_RESULT_OK ||
      plainroot_ui_widget_set_style_classes_v1(menu, "panel-action-icon", 17) != PLAINROOT_UI_RESULT_OK ||
      plainroot_ui_widget_add_child_v1(view.session_menu, menu) != PLAINROOT_UI_RESULT_OK)
    return false;
  for (auto *indicator : {view.tray, view.keyboard_layout})
    if (plainroot_ui_widget_set_visible_v1(indicator, true) != PLAINROOT_UI_RESULT_OK)
      return false;

  auto *workspace = plainroot_ui_label_create_v1(context.get(), "", 0, PLAINROOT_UI_COLOR_ON_SURFACE_V3, 1);
  if (plainroot_ui_widget_add_child_v1(view.workspaces, workspace) != PLAINROOT_UI_RESULT_OK) return false;
  const auto layout = [&](float width) {
    if (!set_text(workspace, width < 600 ? " 1 " : "1  2  3")) return false;
    if (plainroot_ui_widget_set_visible_v1(second_tray_item, width >= 420) != PLAINROOT_UI_RESULT_OK)
      return false;
    const plainroot_ui_rect_v1 rect{sizeof(rect), 0, 0, width, 36};
    const auto result = plainroot_ui_context_layout_v1(context.get(), &rect);
    if (result == PLAINROOT_UI_RESULT_OK) return true;
    std::fprintf(stderr, "Status bar layout failed for %s at %.0f with enlarged=%d (%d)\n",
                 language, width, enlarged, static_cast<int>(result));
    return false;
  };
  const auto before = [rtl](plainroot_ui_rect_v1 first, plainroot_ui_rect_v1 second) {
    return rtl ? first.x >= second.x + second.width
               : first.x + first.width <= second.x;
  };
  if (!layout(1366)) return false;
  const float natural_title_width = bounds(view.title).width;
  for (float width : std::array{390.0F, 768.0F, 844.0F, 1024.0F, 1366.0F}) {
    if (!layout(width) || !check_traffic_readout(context.get(), bounds(network.button()))) return false;
    const auto title = bounds(view.title);
    const auto workspaces = bounds(view.workspaces);
    const auto tray = bounds(view.tray);
    const float left = rtl ? tray.x + tray.width : workspaces.x + workspaces.width;
    const float right = rtl ? workspaces.x : tray.x;
    const bool fits_at_center = (width - natural_title_width) / 2 >= left + 8 &&
        (width + natural_title_width) / 2 <= right - 8;
    if (!require(title.width > 0, "the active title stays visible") ||
        !require((width < 1366 && !fits_at_center) ||
                     std::abs(title.x + title.width / 2 - width / 2) < 1,
                 "the active title aligns to the monitor midpoint when it fits") ||
        !require(before(bounds(view.workspaces), title) &&
                     before(title, bounds(view.tray)) &&
                     before(bounds(view.tray), bounds(view.volume)) &&
                     before(bounds(view.volume), bounds(view.network)) &&
                     before(bounds(view.network), bounds(view.power)) &&
                     before(bounds(view.power), bounds(view.keyboard_layout)) &&
                     before(bounds(view.keyboard_layout), bounds(view.clock)) &&
                     before(bounds(view.clock), bounds(view.session_menu)),
                 "status bar keeps all indicators in fixed logical order"))
      return false;
  }

  for (uint32_t width : {390u, 844u, 1366u}) {
    uint8_t show_workspaces = 1;
    uint8_t show_exit = 0;
    const plainroot_ui_widget *exit = nullptr;
    size_t actions = 0;
    if (!require(view.set_widget_editing(true, width) && layout(width) &&
                     plainroot_ui_widget_get_visible_v1(view.workspaces, &show_workspaces) ==
                         PLAINROOT_UI_RESULT_OK && !show_workspaces &&
                     plainroot_ui_widget_get_visible_v1(view.edit_actions, &show_exit) ==
                         PLAINROOT_UI_RESULT_OK && show_exit &&
                     plainroot_ui_widget_accessibility_child_count_v1(view.edit_actions, &actions) ==
                         PLAINROOT_UI_RESULT_OK && actions == 1 &&
                     plainroot_ui_widget_accessibility_child_at_v1(view.edit_actions, 0, &exit) ==
                         PLAINROOT_UI_RESULT_OK &&
                     plainroot_ui_widget_accessibility_perform_action_v1(
                         const_cast<plainroot_ui_widget *>(exit), PLAINROOT_UI_ACCESSIBILITY_ACTION_FOCUS) ==
                         PLAINROOT_UI_RESULT_OK &&
                     before(bounds(view.edit_actions), bounds(view.tray)),
                 "one keyboard reachable exit action replaces workspace controls at the logical start"))
      return false;
  }
  if (!view.set_widget_editing(false, 0)) return false;

  constexpr std::string_view mixed_title =
      "Meeting notes — تقرير عربي عن المستند المفتوح — "
      "a long English and Arabic title with a long filename and an emoji 📄";
  if (plainroot_ui_label_set_overflow_tooltip_v1(view.title, 1) != PLAINROOT_UI_RESULT_OK ||
      plainroot_ui_context_set_overflow_tooltip_callback_v1(context.get(),
          [](void *, const plainroot_ui_widget *, const char *, uint32_t, uint32_t) {},
          nullptr) != PLAINROOT_UI_RESULT_OK || !layout(1366))
    return false;
  const auto focus_title = [&] {
    return plainroot_ui_widget_accessibility_perform_action_v1(
        view.title, PLAINROOT_UI_ACCESSIBILITY_ACTION_FOCUS);
  };
  const auto title_needs_tooltip = [&](uint32_t expected) {
    uint32_t needed = 0;
    return plainroot_ui_label_get_overflow_tooltip_needed_v1(
               view.title, &needed) == PLAINROOT_UI_RESULT_OK && needed == expected;
  };
  if (!require(title_needs_tooltip(0) && focus_title() != PLAINROOT_UI_RESULT_OK,
               "a fully visible title adds no keyboard stop"))
    return false;
  if (!set_text(view.title, mixed_title) || !layout(1366)) return false;
  const float expanded = bounds(view.title).width;
  if (!layout(390)) return false;
  const auto title = bounds(view.title);
  plainroot_ui_accessibility_info_v1 accessible{};
  accessible.struct_size = sizeof(accessible);
  if (!require(title_needs_tooltip(1) && focus_title() == PLAINROOT_UI_RESULT_OK,
               "a truncated title is keyboard reachable") ||
      !require(plainroot_ui_widget_accessibility_v1(view.title, &accessible) ==
                   PLAINROOT_UI_RESULT_OK && accessible.name_utf8 != nullptr &&
               std::string_view(accessible.name_utf8, accessible.name_length) == mixed_title,
               "a truncated title exposes its complete text in accessibility"))
    return false;
  return require(title.width > 0 && title.width < expanded &&
                     before(bounds(view.workspaces), title) &&
                     before(title, bounds(view.tray)),
                 "a long mixed-direction title stays between the side groups");
}

bool check_profile_entry() {
  using namespace plainroot::panel;
  const auto context = std::unique_ptr<plainroot_ui_context, decltype(&plainroot_ui_context_destroy)>(
      create_status_bar_context("en"), plainroot_ui_context_destroy);
  StatusBarView view;
  PowerProfiles provider([](void *) {}, nullptr);
  PowerProfileControl profile(provider);
  bool opened = false;
  if (!context || !view.build(context.get(), "17:04") ||
      !profile.build(context.get(), view.profile, [](void *data, plainroot_ui_widget *) {
        *static_cast<bool *>(data) = true;
      }, &opened)) return false;
  const plainroot_ui_rect_v1 rect{sizeof(rect), 0, 0, 390, 36};
  return require(view.set_power({PowerActivity::charging, 81, false}) &&
                     plainroot_ui_context_layout_v1(context.get(), &rect) == PLAINROOT_UI_RESULT_OK &&
                     bounds(profile.button()).width >= 24 &&
                     plainroot_ui_widget_accessibility_perform_action_v1(
                         profile.button(), PLAINROOT_UI_ACCESSIBILITY_ACTION_DEFAULT) == PLAINROOT_UI_RESULT_OK &&
                     opened,
                 "the profile icon opens its menu while charging even without a profile service");
}

bool check_workspace_controls(const char *language) {
  using namespace plainroot::panel;
  const auto context = std::unique_ptr<plainroot_ui_context,
      decltype(&plainroot_ui_context_destroy)>(
          create_status_bar_context(language), plainroot_ui_context_destroy);
  StatusBarView view;
  if (!context || !view.build(context.get(), "17:04")) return false;
  WorkspaceStrip strip;
  CompositorOutput output;
  for (int id = 1; id <= 7; ++id)
    output.workspaces.push_back({id, std::to_string(id)});
  output.active_workspace = output.workspaces[3];
  struct Interaction {
    int64_t requested = 0;
    bool opened = false;
  } interaction;
  const auto activate = [](void *data, const Workspace &workspace) {
    static_cast<Interaction *>(data)->requested = workspace.id;
  };
  const auto show = [](void *data, plainroot_ui_widget *) {
    static_cast<Interaction *>(data)->opened = true;
  };
  const auto layout = [&](uint32_t width) {
    const plainroot_ui_rect_v1 bar{sizeof(bar), 0, 0, float(width), 36};
    return strip.update(context.get(), view.workspaces, output, width,
                        activate, &interaction, show) &&
        plainroot_ui_context_layout_v1(context.get(), &bar) == PLAINROOT_UI_RESULT_OK;
  };
  size_t count = 0;
  const auto child = [&](size_t index) -> plainroot_ui_widget * {
    const plainroot_ui_widget *widget = nullptr;
    plainroot_ui_widget_accessibility_child_at_v1(view.workspaces, index, &widget);
    return const_cast<plainroot_ui_widget *>(widget);
  };
  const auto selected = [](plainroot_ui_widget *widget) {
    uint32_t value = 0;
    return plainroot_ui_chip_get_selected_v1(widget, &value) == PLAINROOT_UI_RESULT_OK &&
           value != 0;
  };
  const auto invoke = [](plainroot_ui_widget *widget) {
    return plainroot_ui_widget_accessibility_perform_action_v1(
               widget, PLAINROOT_UI_ACCESSIBILITY_ACTION_DEFAULT) ==
           PLAINROOT_UI_RESULT_OK;
  };
  if (!layout(390) ||
      plainroot_ui_widget_accessibility_child_count_v1(view.workspaces, &count) !=
          PLAINROOT_UI_RESULT_OK ||
      !require(count == 1 && selected(child(0)) && invoke(child(0)) &&
                   interaction.opened && interaction.requested == 0,
               "compact workspace control opens the menu without switching"))
    return false;
  if (!layout(1366) ||
      plainroot_ui_widget_accessibility_child_count_v1(view.workspaces, &count) !=
          PLAINROOT_UI_RESULT_OK)
    return false;
  auto *next = child(4);
  if (!require(count == 6 && selected(child(3)) && invoke(next) &&
                   interaction.requested == 5 && !selected(next),
               "expanded workspace strip requests a switch and waits for confirmation"))
    return false;

  const float active_width = bounds(child(3)).width;
  output.active_workspace = output.workspaces[2];
  if (!layout(1366) ||
      !require(selected(child(2)) && !selected(child(3)) &&
                   std::abs(bounds(child(3)).width - active_width) < 0.01F,
               "workspace selection highlights the chip without adding icon space"))
    return false;
  output.active_workspace = output.workspaces[3];

  output.workspaces[4].activatable = false;
  interaction.requested = 0;
  if (!layout(1366) ||
      !require(!invoke(child(4)) && interaction.requested == 0 &&
                   selected(child(3)) && invoke(child(5)) && interaction.requested == 6,
               "a read-only workspace cannot activate and other chips remain usable"))
    return false;

  output.workspaces.push_back({0, "special:plainroot-debug-editor-42", true, false, true});
  output.active_workspace = output.workspaces.back();
  for (const auto width : {390U, 768U, 1366U}) {
    interaction.opened = false;
    interaction.requested = -1;
    if (!layout(width) ||
        plainroot_ui_widget_accessibility_child_count_v1(view.workspaces, &count) != PLAINROOT_UI_RESULT_OK ||
        !require(selected(child(count - 1)) && invoke(child(count - 1)) &&
                     interaction.requested == 0 && !interaction.opened,
                 "debug workspace has a direct toggle at every panel width"))
      return false;
  }
  output.workspaces.pop_back();

  for (auto &workspace : output.workspaces) workspace.activatable = false;
  output.active_workspace = output.workspaces[3];
  interaction.opened = false;
  if (!layout(390) ||
      !require(selected(child(0)) && !invoke(child(0)) && !interaction.opened,
               "the compact chip still shows the active workspace without an action"))
    return false;
  output.workspaces[0].activatable = true;
  return layout(390) && require(selected(child(0)) && invoke(child(0)) && interaction.opened,
                               "gaining an activation capability enables the workspace menu");
}

bool check_display_preferences() {
  using namespace plainroot::panel;
  const Workspace named{4, "Work"};
  const Workspace unnamed{8, "8"};
  const Workspace wayland{10, "Web", true, false};
  PanelPreferences clock;
  if (!require(workspace_label({0, "special:plainroot-debug-editor-42", true, false, true}) == "editor-42" &&
               workspace_label(named, WorkspaceDisplay::id) == "4" &&
               workspace_label(named, WorkspaceDisplay::id_and_name) == "4: Work" &&
               workspace_label(named) == "Work" &&
               workspace_label(unnamed, WorkspaceDisplay::id_and_name) == "8" &&
               workspace_label(wayland, WorkspaceDisplay::id) == "Web",
               "format workspace labels and preserve names without a compositor ID") ||
      !require(panel_clock_text(0, 5, 9, clock) == "00:05", "use a 24-hour clock by default"))
    return false;
  clock.twelve_hour_clock = true;
  clock.show_seconds = true;
  return require(panel_clock_text(0, 5, 9, clock) == "12:05:09 AM" &&
                 panel_clock_text(12, 5, 9, clock) == "12:05:09 PM" &&
                 panel_clock_text(13, 5, 9, clock) == "1:05:09 PM",
                 "format a 12-hour clock at midnight, noon, and in the afternoon");
}

bool check_preferences_storage() {
  using namespace plainroot::panel;
  const std::unique_ptr<char, decltype(&g_free)> temporary(
      g_dir_make_tmp("plainroot-panel-preferences-XXXXXX", nullptr), g_free);
  if (!temporary) return false;
  const auto path = std::filesystem::path(temporary.get()) / "plainroot" / "panel.ini";
  const PanelPreferences selected{true, true, PanelTheme::dark, WorkspaceDisplay::id_and_name,
                                  "generated:palette:blue:default"};
  const bool passed = require(load_panel_preferences(path) == PanelPreferences{},
                              "start with defaults when no preferences exist") &&
      require(save_panel_preferences(path, selected) && load_panel_preferences(path) == selected,
              "save and restore all panel preferences");
  std::error_code error;
  std::filesystem::remove_all(temporary.get(), error);
  return passed && !error;
}

bool check_network_rates() {
  using plainroot::system_info::NetworkSnapshot;
  plainroot::panel::NetworkTraffic traffic;
  traffic.update(NetworkSnapshot{0, {{1, "lo", 0, 0}, {2, "eth0", 50, 0}, {3, "wifi", 0, 0}}});
  if (!require(!traffic.history().back(), "first counters establish a baseline")) return false;
  traffic.update(NetworkSnapshot{2'000'000'000, {
      {1, "lo", 1'000'000, 4'000'000}, {2, "eth0", 3'000'050, 0}, {3, "wifi", 1'000'000, 500'000}}});
  if (!require(traffic.history().back() == plainroot::panel::TransferRates{2, .25},
               "rates sum matching external interfaces using elapsed time and decimal MB")) return false;
  traffic.update(NetworkSnapshot{3'000'000'000, {{2, "eth0", 3, 5}, {4, "wifi", 99'000'000, 900'000}}});
  if (!require(!traffic.history().back(), "replaced and reset counters require a new baseline")) return false;
  traffic.update(std::nullopt);
  traffic.update(NetworkSnapshot{5'000'000'000, {{2, "eth0", 99'000, 800}}});
  return require(!traffic.history().back(), "missing samples break the trace and reset its baseline");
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
    const bool expected = state.activity != PowerActivity::mains && state.activity != PowerActivity::unavailable;
    for (auto *indicator : {view.power, view.profile}) {
      uint8_t visible = 0;
      if (!require(plainroot_ui_widget_get_visible_v1(indicator, &visible) == PLAINROOT_UI_RESULT_OK &&
                       (visible != 0) == expected,
                   "both power slots follow battery presence"))
        return false;
    }
  }
  return true;
}

}  // namespace

int main() {
  return check_profile_entry() && check_network_rates() && check_display_preferences() && check_preferences_storage() &&
      check_layout("en", false) && check_layout("ar", true) &&
      check_layout("he", true) && check_layout("en", false, true) &&
      check_layout("ar", true, true) && check_workspace_controls("en") &&
      check_workspace_controls("ar") &&
      check_power_emission() ? 0 : 1;
}
