#include "status_bar_view.hpp"

#include <plainroot/i18n/i18n.h>
#include <plainroot/toolkit/toolkit.h>
#include <plainroot/ui/style.h>

#include <memory>

namespace plainroot::panel {
namespace {

const char *_(const char *message) {
  return plainroot_i18n_gettext_v1("plainroot-panel", message);
}

bool add(plainroot_ui_widget *parent, plainroot_ui_widget *child) {
  return plainroot_ui_widget_add_child_v1(parent, child) ==
         PLAINROOT_UI_RESULT_OK;
}

bool style_class(plainroot_ui_widget *widget, std::string_view name) {
  return plainroot_ui_widget_set_style_classes_v1(widget, name.data(), name.size()) ==
      PLAINROOT_UI_RESULT_OK;
}

plainroot_ui_widget *make_label(plainroot_ui_context *context,
                                std::string_view text) {
  auto *widget = plainroot_ui_label_create_v1(
      context, text.data(), static_cast<uint32_t>(text.size()),
      PLAINROOT_UI_COLOR_ON_SURFACE_V3, 0);
  return plainroot_ui_label_set_typography_v1(
             widget, PLAINROOT_UI_LABEL_LABEL_MEDIUM) == PLAINROOT_UI_RESULT_OK
         ? widget : nullptr;
}

}  // namespace

StatusBarFonts resolve_status_bar_fonts(const char *language) {
  plainroot_toolkit_font_resolver_options_v1 font_options{};
  font_options.struct_size = sizeof(font_options);
  font_options.language = language;
  return {plainroot_toolkit_font_set_create_v1(&font_options),
          plainroot_toolkit_font_set_destroy};
}

plainroot_ui_context *create_status_bar_context(const char *language,
                                               const plainroot_toolkit_font_set *prepared_fonts) {
  const auto fonts = prepared_fonts == nullptr ? resolve_status_bar_fonts(language)
      : StatusBarFonts{nullptr, plainroot_toolkit_font_set_destroy};
  if (prepared_fonts == nullptr) prepared_fonts = fonts.get();

  plainroot_ui_theme_v3 theme{};
  theme.struct_size = sizeof(theme);
  if (prepared_fonts == nullptr || plainroot_ui_theme_default_v3(PLAINROOT_UI_THEME_DARK, &theme) !=
                    PLAINROOT_UI_RESULT_OK)
    return nullptr;

  plainroot_ui_context_options_v5 options{};
  options.struct_size = sizeof(options);
  options.base.struct_size = sizeof(options.base);
  options.base.base.struct_size = sizeof(options.base.base);
  options.base.base.base.struct_size = sizeof(options.base.base.base);
  auto &text_options = options.base.base.base.base;
  text_options.struct_size = sizeof(text_options);
  text_options.language = language;
  text_options.text_direction =
      plainroot_i18n_get_layout_direction_for_tag_v1(language) ==
              PLAINROOT_I18N_LAYOUT_DIRECTION_RTL
          ? PLAINROOT_UI_TEXT_RTL
          : PLAINROOT_UI_TEXT_LTR;
  options.base.theme = &theme;
  return plainroot_toolkit_ui_context_create_with_fonts_v1(prepared_fonts, &options);
}

bool StatusBarView::build(plainroot_ui_context *context,
                          std::string_view clock_text,
                          plainroot_ui_button_activated_fn exit_edit_mode, void *data,
                          plainroot_ui_button_activated_fn open_status) {
  float padding = 8;
  plainroot_ui_context_spacing_v2(context, PLAINROOT_UI_SPACE_2, &padding);
  auto *root = plainroot_ui_padding_create_v1(context, padding, 0, padding, 0, 0);
  auto *row = plainroot_ui_centered_row_create_v1(context, padding, 0);

  const auto region = [context](uint32_t align) {
    return plainroot_ui_alignment_create_v1(
        context, align, PLAINROOT_UI_ALIGN_CENTER, 0);
  };
  auto *start = region(PLAINROOT_UI_ALIGN_START);
  auto *center = region(PLAINROOT_UI_ALIGN_STRETCH);
  auto *end = region(PLAINROOT_UI_ALIGN_END);

  const auto group = [context, padding] {
    return plainroot_ui_box_create_v1(
        context, PLAINROOT_UI_AXIS_HORIZONTAL, padding, 0);
  };
  auto *start_controls = group();
  workspaces = group();
  edit_actions = group();
  const std::string_view exit_label = _("Exit Edit");
  exit_button_ = plainroot_ui_button_create_v1(
      context, exit_label.data(), exit_label.size(), 1, exit_edit_mode, data);
  tray = group();
  notifications = group();
  volume = group();
  network = group();
  profile = group();
  session_menu = group();
  auto *end_indicators = group();
  title = make_label(context, {});
  auto *battery_display = power_indicator_.build(context);
  power = battery_display;
  keyboard_layout = make_label(context, {});
  clock = make_label(context, clock_text);
  if (open_status != nullptr) {
    power = plainroot_ui_overlay_create_v1(context, 0);
    battery_button = plainroot_ui_button_create_v1(context, "", 0, 0, open_status, data);
    clock = plainroot_ui_button_create_v1(context, clock_text.data(), clock_text.size(), 0, open_status, data);
    keyboard_layout = plainroot_ui_button_create_v1(context, "", 0, 0, open_status, data);
    for (auto *button : {battery_button, keyboard_layout, clock}) {
      if (!style_class(button, "panel-status") ||
          plainroot_ui_button_set_style_v1(button, PLAINROOT_UI_BUTTON_STYLE_FLAT) != PLAINROOT_UI_RESULT_OK ||
          plainroot_ui_widget_set_minimum_size_v1(button, 32, 32) != PLAINROOT_UI_RESULT_OK)
        return false;
    }
    const std::string_view battery_name = _("Battery");
    if (!add(power, battery_display) || !add(power, battery_button) ||
        plainroot_ui_widget_set_visible_v1(power, false) != PLAINROOT_UI_RESULT_OK ||
        plainroot_ui_widget_set_accessible_name_v1(battery_button, battery_name.data(),
            battery_name.size()) != PLAINROOT_UI_RESULT_OK)
      return false;
  }

  const std::string_view time_name = _("Local time");
  constexpr std::string_view stylesheet = R"(
    label.panel-network-rate { font-role: var(--plainroot-type-label-large); }
    .panel-network-graph { padding: 0px; border-radius: 0px; }
    .panel-volume { padding: 0px; border-radius: 18px; }
    .panel-action-icon { padding: 0px; border-radius: 18px; }
    .panel-status { padding: 0px 4px; border-radius: 16px; }
    .panel-exit-edit { padding: 0px 12px; border-radius: 16px; }
    @media (max-width: 599px) {
      .panel-bar { gap: var(--plainroot-space-1); }
      .panel-indicators { gap: var(--plainroot-space-1); }
    }
    @media (max-width: 419px) {
      label.panel-network-rate { font-role: var(--plainroot-type-label-small); }
      .panel-edge { padding: 0px 2px; }
      .panel-exit-edit { padding: 0px 3px; }
      .panel-bar { gap: 1px; }
      .panel-indicators { gap: 0px; }
    }
  )";
  return plainroot_ui_context_set_stylesheet_v1(
             context, stylesheet.data(), stylesheet.size()) == PLAINROOT_UI_RESULT_OK &&
         style_class(root, "panel-edge") && style_class(row, "panel-bar") &&
         style_class(end_indicators, "panel-indicators") &&
         plainroot_ui_widget_set_flex_v1(workspaces, 1) == PLAINROOT_UI_RESULT_OK &&
         plainroot_ui_widget_set_flex_v1(edit_actions, 1) == PLAINROOT_UI_RESULT_OK &&
         plainroot_ui_widget_set_flex_v1(network, 1) == PLAINROOT_UI_RESULT_OK &&
         style_class(tray, "panel-indicators") &&
         style_class(exit_button_, "panel-exit-edit") &&
         plainroot_ui_button_set_style_v1(exit_button_, PLAINROOT_UI_BUTTON_STYLE_FILLED_TONAL) ==
             PLAINROOT_UI_RESULT_OK &&
         plainroot_ui_widget_set_minimum_size_v1(exit_button_, 0, 32) == PLAINROOT_UI_RESULT_OK &&
         add(edit_actions, exit_button_) && add(start_controls, workspaces) &&
         add(start_controls, edit_actions) && add(start, start_controls) &&
         set_widget_editing(false, 0) && add(center, title) &&
         plainroot_ui_widget_set_accessible_name_v1(
             exit_button_, exit_label.data(), exit_label.size()) == PLAINROOT_UI_RESULT_OK &&
         add(end_indicators, tray) && add(end_indicators, notifications) &&
         add(end_indicators, volume) &&
         add(end_indicators, network) && add(end_indicators, profile) && add(end_indicators, power) &&
         add(end_indicators, keyboard_layout) && add(end_indicators, clock) &&
         add(end_indicators, session_menu) &&
         add(end, end_indicators) && add(row, start) && add(row, center) &&
         add(row, end) && add(root, row) &&
         plainroot_ui_widget_set_visible_v1(profile, false) == PLAINROOT_UI_RESULT_OK &&
         plainroot_ui_widget_set_visible_v1(tray, false) == PLAINROOT_UI_RESULT_OK &&
         plainroot_ui_widget_set_visible_v1(notifications, false) == PLAINROOT_UI_RESULT_OK &&
         plainroot_ui_widget_set_visible_v1(keyboard_layout, false) == PLAINROOT_UI_RESULT_OK &&
         plainroot_ui_widget_set_text_direction_v1(clock, PLAINROOT_UI_TEXT_LTR) ==
             PLAINROOT_UI_RESULT_OK &&
         plainroot_ui_widget_set_accessible_name_v1(
             clock, time_name.data(), static_cast<uint32_t>(time_name.size())) ==
             PLAINROOT_UI_RESULT_OK &&
         plainroot_ui_context_set_root_v1(context, root) == PLAINROOT_UI_RESULT_OK;
}

bool StatusBarView::set_widget_editing(bool editing, uint32_t width) {
  if (editing) {
    const std::string_view label = width < 600 ? _("Exit") : _("Exit Edit");
    if (plainroot_ui_widget_set_text_v1(exit_button_, label.data(), label.size()) !=
        PLAINROOT_UI_RESULT_OK)
      return false;
  }
  return plainroot_ui_widget_set_visible_v1(workspaces, !editing) == PLAINROOT_UI_RESULT_OK &&
         plainroot_ui_widget_set_visible_v1(edit_actions, editing) == PLAINROOT_UI_RESULT_OK;
}

bool StatusBarView::set_power(PowerState state) {
  has_battery_ = state.has_battery();
  return power_indicator_.update(state) &&
      plainroot_ui_widget_set_visible_v1(power, has_battery_) == PLAINROOT_UI_RESULT_OK &&
      plainroot_ui_widget_set_visible_v1(profile, has_battery_ && !compact_) == PLAINROOT_UI_RESULT_OK;
}

void StatusBarView::set_compact(bool compact) {
  compact_ = compact;
  (void)plainroot_ui_widget_set_visible_v1(keyboard_layout, has_layout_ && !compact_);
  (void)plainroot_ui_widget_set_visible_v1(profile, has_battery_ && !compact_);
  for (auto *button : {battery_button, keyboard_layout, clock})
    if (button) (void)plainroot_ui_widget_set_minimum_size_v1(button, 32, compact_ ? 48 : 32);
}

bool StatusBarView::set_title(std::string_view window_title) {
  return plainroot_ui_widget_set_text_v1(title, window_title.data(),
      static_cast<uint32_t>(window_title.size())) == PLAINROOT_UI_RESULT_OK;
}

bool StatusBarView::set_keyboard_label(std::string_view keyboard_short,
                                       std::string_view keyboard_full) {
  const std::string_view layout_name = _("Keyboard layout");
  has_layout_ = !keyboard_short.empty();
  return plainroot_ui_widget_set_text_v1(keyboard_layout, keyboard_short.data(),
             static_cast<uint32_t>(keyboard_short.size())) == PLAINROOT_UI_RESULT_OK &&
         plainroot_ui_widget_set_visible_v1(
             keyboard_layout, has_layout_ && !compact_) == PLAINROOT_UI_RESULT_OK &&
         plainroot_ui_widget_set_accessible_name_v1(
             keyboard_layout, layout_name.data(),
             static_cast<uint32_t>(layout_name.size())) == PLAINROOT_UI_RESULT_OK &&
         plainroot_ui_widget_set_accessible_description_v1(
             keyboard_layout, keyboard_full.data(),
             static_cast<uint32_t>(keyboard_full.size())) == PLAINROOT_UI_RESULT_OK;
}

}  // namespace plainroot::panel
