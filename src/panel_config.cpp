#include "panel_config.hpp"
#include "panel_monitor_selection.hpp"

#include <plainroot/config/config.hpp>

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

bool parse_color(std::string_view value, std::array<float, 4> *color) {
  if (color == nullptr || value.size() != 7 || value.front() != '#')
    return false;
  std::array<float, 3> channels{};
  for (size_t index = 0; index < channels.size(); ++index) {
    const int high = hex_digit(value[1 + index * 2]);
    const int low = hex_digit(value[2 + index * 2]);
    if (high < 0 || low < 0) return false;
    channels[index] = static_cast<float>(high * 16 + low) / 255.0F;
  }
  *color = {channels[0], channels[1], channels[2], 1.0F};
  return true;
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

bool load_configuration(const std::string &path,
                        PanelConfiguration *configuration,
                        std::string *error,
                        LayoutDirection default_direction) {
  if (configuration == nullptr || error == nullptr) return false;
  error->clear();

  plainroot::config::Document document;
  if (!plainroot::config::Document::load_lua(path, &document, error))
    return false;

  plainroot::config::Diagnostics diagnostics;
  if (!document.validate(configuration_schema(), &diagnostics)) {
    format_diagnostics(diagnostics, error);
    return false;
  }

  PanelConfiguration parsed;
  std::set<std::string> ids;
  const auto panels = document.root().get("panels");
  parsed.panels.reserve(panels.size());
  for (size_t index = 0; index < panels.size(); ++index) {
    const auto panel_value = panels.at(index);
    PanelDefinition panel;
    panel.direction = default_direction;
    panel.id = panel_value.get("id").string();
    const std::string panel_path = "panels[" + std::to_string(index + 1) + "]";
    for (size_t key_index = 0; key_index < panel_value.size(); ++key_index) {
      const auto key = panel_value.key_at(key_index);
      if (key != "id" && key != "monitors" && key != "deny_monitors" &&
          key != "background" && key != "anchor" && key != "direction") {
        *error = panel_path + "." + std::string(key) +
                 " is not a recognized key";
        return false;
      }
    }
    if (!parse_monitor_selection(panel_value.get("monitors"),
                                 panel_path + ".monitors", true,
                                 &panel.monitors, error) ||
        !parse_monitor_selection(panel_value.get("deny_monitors"),
                                 panel_path + ".deny_monitors", false,
                                 &panel.deny_monitors, error))
      return false;
    const auto anchor = panel_value.get("anchor");
    if (anchor.valid()) {
      const auto value = anchor.string();
      if (value == "top")
        panel.anchor = PanelAnchor::kTop;
      else if (value == "bottom")
        panel.anchor = PanelAnchor::kBottom;
      else if (value == "start")
        panel.anchor = PanelAnchor::kStart;
      else if (value == "end")
        panel.anchor = PanelAnchor::kEnd;
      else {
        *error = panel_path +
                 ".anchor must be 'top', 'bottom', 'start', or 'end'";
        return false;
      }
    }
    const auto direction = panel_value.get("direction");
    if (direction.valid()) {
      const auto value = direction.string();
      if (value == "ltr")
        panel.direction = LayoutDirection::kLtr;
      else if (value == "rtl")
        panel.direction = LayoutDirection::kRtl;
      else {
        *error = panel_path + ".direction must be 'ltr' or 'rtl'";
        return false;
      }
    }
    const auto background = panel_value.get("background");
    panel.background = background.valid() ? std::string(background.string())
                                         : "#000000";

    if (!valid_id(panel.id)) {
      *error = "panels[" + std::to_string(index + 1) +
               "].id must use only letters, digits, '-' or '_'";
      return false;
    }
    if (!ids.insert(panel.id).second) {
      *error = "panel id is duplicated: " + panel.id;
      return false;
    }
    if (!parse_color(panel.background, &panel.clear_color)) {
      *error = "panels[" + std::to_string(index + 1) +
               "].background must be a #RRGGBB color";
      return false;
    }
    parsed.panels.push_back(std::move(panel));
  }
  *configuration = std::move(parsed);
  return true;
}

}  // namespace plainroot::panel
