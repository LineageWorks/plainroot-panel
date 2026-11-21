#include "panel_config.hpp"
#include "panel_monitor_selection.hpp"

#include <plainroot/config/config.hpp>

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <iterator>
#include <set>
#include <string_view>
#include <utility>

namespace plainroot::panel {
namespace {

const plainroot_config_schema_node_v1 &configuration_schema() {
  static const plainroot_config_schema_node_v1 id_schema{
      sizeof(plainroot_config_schema_node_v1),
      "id",
      PLAINROOT_CONFIG_VALUE_STRING,
      PLAINROOT_CONFIG_SCHEMA_REQUIRED | PLAINROOT_CONFIG_SCHEMA_HAS_MIN_COUNT |
          PLAINROOT_CONFIG_SCHEMA_HAS_MAX_COUNT,
      0.0,
      0.0,
      1,
      63,
      nullptr,
      0,
      nullptr,
  };
  static const plainroot_config_schema_node_v1 background_schema{
      sizeof(plainroot_config_schema_node_v1),
      "background",
      PLAINROOT_CONFIG_VALUE_STRING,
      PLAINROOT_CONFIG_SCHEMA_HAS_MIN_COUNT |
          PLAINROOT_CONFIG_SCHEMA_HAS_MAX_COUNT,
      0.0,
      0.0,
      7,
      7,
      nullptr,
      0,
      nullptr,
  };
  static const plainroot_config_schema_node_v1 anchor_schema{
      sizeof(plainroot_config_schema_node_v1),
      "anchor",
      PLAINROOT_CONFIG_VALUE_STRING,
      PLAINROOT_CONFIG_SCHEMA_HAS_MIN_COUNT |
          PLAINROOT_CONFIG_SCHEMA_HAS_MAX_COUNT,
      0.0,
      0.0,
      3,
      6,
      nullptr,
      0,
      nullptr,
  };
  static const plainroot_config_schema_node_v1 direction_schema{
      sizeof(plainroot_config_schema_node_v1),
      "direction",
      PLAINROOT_CONFIG_VALUE_STRING,
      PLAINROOT_CONFIG_SCHEMA_HAS_MIN_COUNT |
          PLAINROOT_CONFIG_SCHEMA_HAS_MAX_COUNT,
      0.0,
      0.0,
      3,
      3,
      nullptr,
      0,
      nullptr,
  };
  static const plainroot_config_schema_node_v1 panel_members[]{
      id_schema,
      background_schema,
      anchor_schema,
      direction_schema,
  };
  static const plainroot_config_schema_node_v1 panel_schema{
      sizeof(plainroot_config_schema_node_v1),
      nullptr,
      PLAINROOT_CONFIG_VALUE_OBJECT,
      PLAINROOT_CONFIG_SCHEMA_ALLOW_UNKNOWN_KEYS,
      0.0,
      0.0,
      0,
      0,
      panel_members,
      std::size(panel_members),
      nullptr,
  };
  static const plainroot_config_schema_node_v1 panels_schema{
      sizeof(plainroot_config_schema_node_v1),
      "panels",
      PLAINROOT_CONFIG_VALUE_ARRAY,
      PLAINROOT_CONFIG_SCHEMA_REQUIRED | PLAINROOT_CONFIG_SCHEMA_HAS_MIN_COUNT |
          PLAINROOT_CONFIG_SCHEMA_HAS_MAX_COUNT,
      0.0,
      0.0,
      1,
      32,
      nullptr,
      0,
      &panel_schema,
  };
  static const plainroot_config_schema_node_v1 root_members[]{panels_schema};
  static const plainroot_config_schema_node_v1 root_schema{
      sizeof(plainroot_config_schema_node_v1),
      nullptr,
      PLAINROOT_CONFIG_VALUE_OBJECT,
      0,
      0.0,
      0.0,
      0,
      0,
      root_members,
      std::size(root_members),
      nullptr,
  };
  return root_schema;
}

int hex_digit(char value) {
  if (value >= '0' && value <= '9') return value - '0';
  if (value >= 'a' && value <= 'f') return value - 'a' + 10;
  if (value >= 'A' && value <= 'F') return value - 'A' + 10;
  return -1;
}

bool valid_color(std::string_view value) {
  return value.size() == 7 && value.front() == '#' &&
         std::all_of(value.begin() + 1, value.end(),
                     [](char digit) { return hex_digit(digit) >= 0; });
}

bool valid_id(std::string_view value) {
  if (value.empty() || value.size() > 63) return false;
  for (const char character : value) {
    const bool valid =
        (character >= 'a' && character <= 'z') ||
        (character >= 'A' && character <= 'Z') ||
        (character >= '0' && character <= '9') || character == '-' ||
        character == '_';
    if (!valid) return false;
  }
  return true;
}

void format_diagnostics(const plainroot::config::Diagnostics &diagnostics,
                       std::string *error) {
  if (error == nullptr) return;
  for (size_t index = 0; index < diagnostics.size(); ++index) {
    const auto [path, message] = diagnostics.at(index);
    if (!error->empty()) *error += "\n";
    *error += std::string(path) + ": " + std::string(message);
  }
}

}  // namespace

std::string default_config_path() {
  std::filesystem::path config_home;
  if (const char *xdg = std::getenv("XDG_CONFIG_HOME");
      xdg != nullptr && xdg[0] == '/') {
    config_home = xdg;
  } else if (const char *home = std::getenv("HOME");
             home != nullptr && home[0] != '\0') {
    config_home = std::filesystem::path(home) / ".config";
  } else {
    return {};
  }
  return (config_home / "plainroot" / "panel" / "config.lua").string();
}

bool PanelConfiguration::matches(std::string_view name) const {
  return filters.empty() || std::any_of(
      filters.begin(), filters.end(), [name](const auto &filter) {
        return filter.monitors.matches(name) &&
               !filter.deny_monitors.matches(name);
      });
}

bool load_configuration(const std::string &path,
                        PanelConfiguration *configuration,
                        std::string *error) {
  if (configuration == nullptr || error == nullptr) return false;
  error->clear();

  plainroot::config::Document document;
  if (!plainroot::config::Document::load_lua(path, &document, error))
    return false;

  const auto root = document.root();
  const auto parse_filter = [error](auto value, const std::string &prefix,
                                    OutputFilter *filter) {
    return parse_monitor_selection(value.get("monitors"), prefix + "monitors",
                                   true, &filter->monitors, error) &&
           parse_monitor_selection(value.get("deny_monitors"),
                                   prefix + "deny_monitors", false,
                                   &filter->deny_monitors, error);
  };

  PanelConfiguration parsed;
  const auto panels = root.get("panels");
  if (!panels.valid()) {
    for (size_t index = 0; index < root.size(); ++index) {
      const auto key = root.key_at(index);
      if (key != "monitors" && key != "deny_monitors") {
        *error = std::string(key) + " is not a recognized key";
        return false;
      }
    }
    OutputFilter filter;
    if (!parse_filter(root, "", &filter)) return false;
    parsed.filters.push_back(std::move(filter));
  } else {
    plainroot::config::Diagnostics diagnostics;
    if (!document.validate(configuration_schema(), &diagnostics)) {
      format_diagnostics(diagnostics, error);
      return false;
    }

    parsed.migrated_layout = true;
    parsed.filters.reserve(panels.size());
    std::set<std::string> ids;
    for (size_t index = 0; index < panels.size(); ++index) {
      const auto panel = panels.at(index);
      const std::string prefix = "panels[" + std::to_string(index + 1) + "].";
      for (size_t key_index = 0; key_index < panel.size(); ++key_index) {
        const auto key = panel.key_at(key_index);
        if (key != "id" && key != "monitors" && key != "deny_monitors" &&
            key != "background" && key != "anchor" && key != "direction") {
          *error = prefix + std::string(key) + " is not a recognized key";
          return false;
        }
      }
      const std::string id(panel.get("id").string());
      if (!valid_id(id)) {
        *error = prefix + "id must use only letters, digits, '-' or '_'";
        return false;
      }
      if (!ids.insert(id).second) {
        *error = "panel id is duplicated: " + id;
        return false;
      }
      const auto anchor = panel.get("anchor");
      if (anchor.valid() && anchor.string() != "top" &&
          anchor.string() != "bottom" && anchor.string() != "start" &&
          anchor.string() != "end") {
        *error = prefix + "anchor must be 'top', 'bottom', 'start', or 'end'";
        return false;
      }
      const auto direction = panel.get("direction");
      if (direction.valid() && direction.string() != "ltr" &&
          direction.string() != "rtl") {
        *error = prefix + "direction must be 'ltr' or 'rtl'";
        return false;
      }
      const auto background = panel.get("background");
      if (background.valid() && !valid_color(background.string())) {
        *error = prefix + "background must be a #RRGGBB color";
        return false;
      }
      OutputFilter filter;
      if (!parse_filter(panel, prefix, &filter)) return false;
      parsed.filters.push_back(std::move(filter));
    }
  }
  *configuration = std::move(parsed);
  return true;
}

}  // namespace plainroot::panel
