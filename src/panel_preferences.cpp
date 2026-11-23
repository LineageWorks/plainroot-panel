#include "panel_preferences.hpp"

#include <plainroot/i18n/i18n.h>

#include <glib.h>

#include <array>
#include <cstdio>
#include <memory>

namespace plainroot::panel {
namespace {

constexpr auto group = "Panel";

const char *_F(const char *message) {
  return plainroot_i18n_gettext_v1("plainroot-panel", message);
}

std::string clock_field(unsigned value, unsigned digits) {
  std::array<char, 24> text{};
  size_t length = 0;
  if (plainroot_i18n_format_number_for_tag_v1(nullptr, value, digits, 0, 0, 0,
          text.data(), text.size(), &length) == PLAINROOT_I18N_RESULT_OK)
    return {text.data(), length};
  std::snprintf(text.data(), text.size(), "%0*u", static_cast<int>(digits), value);
  return text.data();
}

}  // namespace

std::filesystem::path panel_preferences_path() {
  return std::filesystem::path(g_get_user_config_dir()) / "plainroot" / "panel.ini";
}

PanelPreferences load_panel_preferences(const std::filesystem::path &path) {
  const std::unique_ptr<GKeyFile, decltype(&g_key_file_unref)>
      file(g_key_file_new(), g_key_file_unref);
  PanelPreferences preferences;
  if (!g_key_file_load_from_file(file.get(), path.c_str(), G_KEY_FILE_NONE, nullptr))
    return preferences;
  preferences.twelve_hour_clock = g_key_file_get_boolean(file.get(), group, "TwelveHourClock", nullptr);
  preferences.show_seconds = g_key_file_get_boolean(file.get(), group, "ShowSeconds", nullptr);
  const auto theme = g_key_file_get_integer(file.get(), group, "Theme", nullptr);
  if (theme >= 0 && theme <= static_cast<int>(PanelTheme::dark))
    preferences.theme = static_cast<PanelTheme>(theme);
  const std::unique_ptr<char, decltype(&g_free)> id(
      g_key_file_get_string(file.get(), group, "ThemeId", nullptr), g_free);
  if (id) preferences.theme_id = id.get();
  const auto workspaces = g_key_file_get_integer(file.get(), group, "WorkspaceDisplay", nullptr);
  if (workspaces >= 0 && workspaces <= static_cast<int>(WorkspaceDisplay::id_and_name))
    preferences.workspaces = static_cast<WorkspaceDisplay>(workspaces);
  return preferences;
}

bool save_panel_preferences(const std::filesystem::path &path, const PanelPreferences &preferences) {
  if (g_mkdir_with_parents(path.parent_path().c_str(), 0700) != 0)
    return false;
  const std::unique_ptr<GKeyFile, decltype(&g_key_file_unref)>
      file(g_key_file_new(), g_key_file_unref);
  g_key_file_set_boolean(file.get(), group, "TwelveHourClock", preferences.twelve_hour_clock);
  g_key_file_set_boolean(file.get(), group, "ShowSeconds", preferences.show_seconds);
  g_key_file_set_integer(file.get(), group, "Theme", static_cast<int>(preferences.theme));
  g_key_file_set_string(file.get(), group, "ThemeId", preferences.theme_id.c_str());
  g_key_file_set_integer(file.get(), group, "WorkspaceDisplay", static_cast<int>(preferences.workspaces));
  size_t length = 0;
  const std::unique_ptr<char, decltype(&g_free)> data(
      g_key_file_to_data(file.get(), &length, nullptr), g_free);
  return g_file_set_contents_full(path.c_str(), data.get(), length,
                                 G_FILE_SET_CONTENTS_CONSISTENT, 0600, nullptr);
}

std::string panel_clock_text(unsigned hour, unsigned minute, unsigned second,
                             const PanelPreferences &preferences) {
  const auto display_hour = preferences.twelve_hour_clock ? (hour + 11) % 12 + 1 : hour;
  auto text = clock_field(display_hour, preferences.twelve_hour_clock ? 1 : 2) +
              ":" + clock_field(minute, 2);
  if (preferences.show_seconds)
    text += ":" + clock_field(second, 2);
  if (!preferences.twelve_hour_clock) return text;
  std::array<char, 128> period{};
  std::snprintf(period.data(), period.size(), hour < 12 ? _F("%s AM") : _F("%s PM"), text.c_str());
  return period.data();
}

}  // namespace plainroot::panel
