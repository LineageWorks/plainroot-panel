#include "panel_settings.hpp"

#include <plainroot/core/filesystem.hpp>
#include <plainroot/i18n/i18n.h>

#include <glib.h>
#include <jansson.h>

#include <algorithm>
#include <cstring>
#include <memory>
#include <tuple>
#include <utility>

namespace plainroot::panel {
namespace {

const char *_(const char *message) {
  return plainroot_i18n_gettext_v1("plainroot-panel", message);
}

bool add(plainroot_ui_widget *parent, plainroot_ui_widget *child) {
  return plainroot_ui_widget_add_child_v1(parent, child) == PLAINROOT_UI_RESULT_OK;
}

}  // namespace

std::vector<PanelSettings::Theme> PanelSettings::saved_themes() {
  const auto directory = std::filesystem::path(g_get_user_data_dir()) /
                         "plainroot" / "appearance" / "themes";
  std::vector<Theme> themes;
  std::error_code error;
  for (auto entry = std::filesystem::directory_iterator(directory, error);
       !error && entry != std::filesystem::directory_iterator(); entry.increment(error)) {
    const auto &path = entry->path();
    if (path.extension() != ".json") continue;
    std::error_code entry_error;
    if (!entry->is_regular_file(entry_error)) continue;
    plainroot::core::filesystem::Buffer buffer;
    if (plainroot::core::filesystem::read_bytes(path.native(), buffer, {1024 * 1024}) !=
        PLAINROOT_CORE_FS_OK || buffer.text().empty())
      continue;
    const std::unique_ptr<json_t, decltype(&json_decref)> bundle(
        json_loadb(buffer.text().data(), buffer.text().size(), JSON_REJECT_DUPLICATES, nullptr),
        json_decref);
    const auto *id = json_string_value(json_object_get(bundle.get(), "id"));
    const auto *title = json_string_value(json_object_get(bundle.get(), "label"));
    if (id == nullptr || title == nullptr || path.stem().native() != id || *title == '\0' ||
        !json_is_object(json_object_get(bundle.get(), "ui_theme")) ||
        !json_is_object(json_object_get(bundle.get(), "ui_theme_light")) ||
        !json_is_object(json_object_get(bundle.get(), "ui_theme_dark")))
      continue;
    std::string label(title);
    // Appearance ends its bundle label with the variant active when it saved the palette.
    if (const auto suffix = label.rfind(" · "); suffix != std::string::npos &&
        json_is_string(json_object_get(bundle.get(), "variant")))
      label.resize(suffix);
    for (auto &byte : label)
      if (static_cast<unsigned char>(byte) < 32) byte = ' ';
    themes.push_back({id, std::move(label)});
  }
  std::ranges::sort(themes, [](const Theme &left, const Theme &right) {
    return std::tie(left.label, left.id) < std::tie(right.label, right.id);
  });
  themes.insert(themes.begin(), Theme{"", _("System theme")});
  return themes;
}

bool PanelSettings::add_choice(plainroot_ui_widget *page, Field field, const char *label) {
  auto &choice = choices_[field];
  choice.owner = this;
  choice.field = field;
  auto *row = plainroot_ui_form_field_create_v1(context_, label, std::strlen(label), nullptr, 0, 4, 0);
  choice.button = plainroot_ui_button_create_v1(context_, "", 0, 0,
      [](void *data, plainroot_ui_widget *) {
        auto &choice = *static_cast<Choice *>(data);
        if (choice.field == palette) {
          try { choice.owner->reload_themes(); } catch (...) {}
        }
        (void)plainroot_ui_menu_set_open_v1(choice.menu, 1);
      }, &choice);
  return add(page, row) && add(row, choice.button) &&
      plainroot_ui_button_set_style_v1(choice.button, PLAINROOT_UI_BUTTON_STYLE_FILLED_TONAL) ==
          PLAINROOT_UI_RESULT_OK &&
      plainroot_ui_button_set_text_alignment_v1(choice.button, PLAINROOT_UI_ALIGN_START) ==
          PLAINROOT_UI_RESULT_OK;
}

bool PanelSettings::set_options(Choice &choice, std::vector<std::string> labels) {
  std::vector<Option> options;
  options.reserve(labels.size());
  auto *menu = plainroot_ui_menu_create_v1(context_, choice.button, 0);
  if (menu == nullptr) return false;
  for (auto &label : labels) {
    auto &option = options.emplace_back(&choice, options.size(), std::move(label));
    option.widget = plainroot_ui_menu_radio_item_create_v1(
        context_, option.label.data(), option.label.size(), 0, 0,
        [](void *data, plainroot_ui_widget *) {
          const auto &option = *static_cast<Option *>(data);
          option.choice->owner->select(option.choice->field, option.index);
        }, &option);
    if (!add(menu, option.widget)) {
      (void)plainroot_ui_widget_destroy_subtree_v1(menu);
      return false;
    }
  }
  if (choice.menu != nullptr) (void)plainroot_ui_widget_destroy_subtree_v1(choice.menu);
  choice.menu = menu;
  choice.options = std::move(options);
  return true;
}

plainroot_ui_widget *PanelSettings::build(plainroot_ui_context *context,
                                         const PanelPreferences &preferences,
                                         Change change, void *data) {
  context_ = context;
  preferences_ = &preferences;
  change_ = change;
  data_ = data;
  auto *inset = plainroot_ui_padding_create_v1(context, 12, 8, 12, 4, 0);
  auto *page = plainroot_ui_box_create_v1(context, PLAINROOT_UI_AXIS_VERTICAL, 8, 0);
  if (!add(inset, page) || !add_choice(page, clock_format, _("Clock format")) ||
      !set_options(choices_[clock_format], {_("24-hour"), _("12-hour")}))
    return nullptr;

  const auto *seconds = _("Show seconds");
  seconds_ = plainroot_ui_switch_create_v1(
      context, seconds, std::strlen(seconds), preferences.show_seconds, 0,
      [](void *data, plainroot_ui_widget *widget) {
        auto &view = *static_cast<PanelSettings *>(data);
        if (view.refreshing_) return;
        uint32_t enabled = 0;
        if (plainroot_ui_switch_get_checked_v1(widget, &enabled) == PLAINROOT_UI_RESULT_OK) {
          try {
            auto next = *view.preferences_;
            next.show_seconds = enabled != 0;
            view.apply(next);
          } catch (...) {
            view.refresh(*view.preferences_);
            (void)plainroot_ui_widget_set_visible_v1(view.error_, 1);
          }
        }
      }, this);
  if (!add(page, seconds_) || !add_choice(page, palette, _("Panel theme")) ||
      !add_choice(page, color_mode, _("Color mode")) ||
      !set_options(choices_[color_mode], {_("Follow system"), _("Light"), _("Dark")}) ||
      !add_choice(page, workspace_labels, _("Workspace labels")) ||
      !set_options(choices_[workspace_labels], {_("Name, or ID"), _("ID only"), _("ID and name")}))
    return nullptr;

  const auto *error = _("Could not apply panel settings.");
  error_ = plainroot_ui_label_create_v1(
      context, error, std::strlen(error), PLAINROOT_UI_COLOR_ERROR_V3, 0);
  if (!add(page, error_) || plainroot_ui_widget_set_visible_v1(error_, 0) != PLAINROOT_UI_RESULT_OK)
    return nullptr;
  reload_themes();
  return choices_[palette].menu == nullptr ? nullptr : inset;
}

void PanelSettings::reload_themes() {
  auto themes = saved_themes();
  if (themes != themes_) {
    std::vector<std::string> labels;
    labels.reserve(themes.size());
    for (const auto &theme : themes) labels.push_back(theme.label);
    if (set_options(choices_[palette], std::move(labels)))
      themes_ = std::move(themes);
  }
  refresh(*preferences_);
}

void PanelSettings::refresh(const PanelPreferences &preferences) {
  if (error_ == nullptr) return;
  refreshing_ = true;
  (void)plainroot_ui_switch_set_checked_v1(seconds_, preferences.show_seconds);
  refreshing_ = false;

  const auto found = std::ranges::find(themes_, preferences.theme_id, &Theme::id);
  const size_t theme_index = found == themes_.end() ? 0 : static_cast<size_t>(found - themes_.begin());
  const std::array<size_t, field_count> selected{
      preferences.twelve_hour_clock, theme_index, static_cast<size_t>(preferences.theme),
      static_cast<size_t>(preferences.workspaces)};
  for (auto &choice : choices_) {
    const auto index = selected[choice.field];
    if (index >= choice.options.size()) continue;
    for (auto &option : choice.options)
      (void)plainroot_ui_menu_radio_item_set_selected_v1(option.widget, index == option.index);
    const auto &label = choice.options[index].label;
    const auto caption = label + " ▾";
    (void)plainroot_ui_widget_set_text_v1(choice.button, caption.data(), caption.size());
    (void)plainroot_ui_widget_set_accessible_description_v1(choice.button, label.data(), label.size());
  }
}

void PanelSettings::close_choices() {
  for (auto &choice : choices_) {
    if (choice.menu != nullptr) (void)plainroot_ui_menu_set_open_v1(choice.menu, 0);
  }
}

void PanelSettings::select(Field field, size_t index) {
  try {
    auto next = *preferences_;
    switch (field) {
      case clock_format: next.twelve_hour_clock = index != 0; break;
      case palette: next.theme_id = themes_.at(index).id; break;
      case color_mode: next.theme = static_cast<PanelTheme>(index); break;
      case workspace_labels: next.workspaces = static_cast<WorkspaceDisplay>(index); break;
      case field_count: return;
    }
    apply(next);
  } catch (...) {
    refresh(*preferences_);
    (void)plainroot_ui_widget_set_visible_v1(error_, 1);
  }
}

void PanelSettings::apply(const PanelPreferences &next) {
  const bool applied = change_(data_, next);
  if (!applied) refresh(*preferences_);
  (void)plainroot_ui_widget_set_visible_v1(error_, !applied);
}

}  // namespace plainroot::panel
