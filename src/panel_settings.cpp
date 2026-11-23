#include "panel_settings.hpp"

#include <plainroot/i18n/i18n.h>

#include <cstring>
#include <initializer_list>

namespace plainroot::panel {
namespace {

const char *_(const char *message) {
  return plainroot_i18n_gettext_v1("plainroot-panel", message);
}

bool add(plainroot_ui_widget *parent, plainroot_ui_widget *child) {
  return plainroot_ui_widget_add_child_v1(parent, child) == PLAINROOT_UI_RESULT_OK;
}

}  // namespace

plainroot_ui_widget *PanelSettings::build(plainroot_ui_context *context,
                                         const PanelPreferences &preferences,
                                         Change change, void *data) {
  preferences_ = &preferences;
  change_ = change;
  data_ = data;
  auto *inset = plainroot_ui_padding_create_v1(context, 12, 8, 12, 4, 0);
  auto *page = plainroot_ui_box_create_v1(context, PLAINROOT_UI_AXIS_VERTICAL, 8, 0);
  if (!add(inset, page)) return nullptr;
  const auto changed = [](void *data, plainroot_ui_widget *widget) {
    auto &view = *static_cast<PanelSettings *>(data);
    try {
      view.changed(widget);
    } catch (...) {
      view.refresh(*view.preferences_);
      (void)plainroot_ui_widget_set_visible_v1(view.error_, 1);
    }
  };
  const auto dropdown = [&](const char *label, std::initializer_list<const char *> options) {
    auto *field = plainroot_ui_form_field_create_v1(context, label, std::strlen(label), nullptr, 0, 4, 0);
    auto *control = plainroot_ui_dropdown_create_v1(context, label, std::strlen(label), 0, changed, this);
    if (!add(page, field) || !add(field, control)) return static_cast<plainroot_ui_widget *>(nullptr);
    int32_t value = 0;
    for (const auto *option : options) {
      if (!add(control, plainroot_ui_list_box_option_create_v1(
              context, option, std::strlen(option), value++, 0)))
        return static_cast<plainroot_ui_widget *>(nullptr);
    }
    return control;
  };

  format_ = dropdown(_("Clock format"), {_("24-hour"), _("12-hour")});
  const auto *seconds = _("Show seconds");
  seconds_ = plainroot_ui_switch_create_v1(
      context, seconds, std::strlen(seconds), preferences.show_seconds, 0, changed, this);
  if (format_ == nullptr || !add(page, seconds_)) return nullptr;
  theme_ = dropdown(_("Panel theme"), {_("System theme"), _("Light"), _("Dark")});
  workspaces_ = dropdown(_("Workspace labels"), {_("Name, or ID"), _("ID only"), _("ID and name")});
  const auto *error = _("Could not apply panel settings.");
  error_ = plainroot_ui_label_create_v1(
      context, error, std::strlen(error), PLAINROOT_UI_COLOR_ERROR_V3, 0);
  if (theme_ == nullptr || workspaces_ == nullptr || !add(page, error_) ||
      plainroot_ui_widget_set_visible_v1(error_, 0) != PLAINROOT_UI_RESULT_OK)
    return nullptr;

  refresh(preferences);
  return inset;
}

void PanelSettings::refresh(const PanelPreferences &preferences) {
  if (error_ == nullptr) return;
  refreshing_ = true;
  (void)plainroot_ui_dropdown_set_value_v1(format_, preferences.twelve_hour_clock);
  (void)plainroot_ui_switch_set_checked_v1(seconds_, preferences.show_seconds);
  (void)plainroot_ui_dropdown_set_value_v1(theme_, static_cast<int32_t>(preferences.theme));
  (void)plainroot_ui_dropdown_set_value_v1(workspaces_, static_cast<int32_t>(preferences.workspaces));
  refreshing_ = false;
}

void PanelSettings::changed(plainroot_ui_widget *control) {
  if (refreshing_) return;
  auto next = *preferences_;
  if (control == seconds_) {
    uint32_t enabled = 0;
    if (plainroot_ui_switch_get_checked_v1(control, &enabled) != PLAINROOT_UI_RESULT_OK) return;
    next.show_seconds = enabled != 0;
  } else {
    int32_t value = 0;
    uint32_t selected = 0;
    if (plainroot_ui_dropdown_get_value_v1(control, &value, &selected) != PLAINROOT_UI_RESULT_OK ||
        !selected)
      return;
    if (control == format_) next.twelve_hour_clock = value != 0;
    else if (control == theme_) next.theme = static_cast<PanelTheme>(value);
    else if (control == workspaces_) next.workspaces = static_cast<WorkspaceDisplay>(value);
  }
  const bool applied = change_(data_, next);
  if (!applied) refresh(*preferences_);
  (void)plainroot_ui_widget_set_visible_v1(error_, !applied);
}

}  // namespace plainroot::panel
