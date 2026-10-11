#include "panel_monitor_selection.hpp"

#include <algorithm>

namespace plainroot::panel {
namespace {

constexpr size_t kMaximumMonitorNames = 32;
constexpr size_t kMaximumMonitorNameLength = 127;

bool append_name(std::string_view name, std::string_view path,
                 MonitorSelection *selection, std::string *error) {
  if (name.empty() || name.size() > kMaximumMonitorNameLength ||
      name == "all") {
    *error = std::string(path) +
             " must contain monitor names of 1 to 127 bytes (not 'all')";
    return false;
  }
  if (std::find(selection->names.begin(), selection->names.end(), name) !=
      selection->names.end()) {
    *error = std::string(path) + " contains duplicate monitor name '" +
             std::string(name) + "'";
    return false;
  }
  selection->names.emplace_back(name);
  return true;
}

}  // namespace

bool MonitorSelection::matches(std::string_view name) const {
  return all ||
         std::find(names.begin(), names.end(), name) != names.end();
}

bool parse_monitor_selection(plainroot::config::ValueView value,
                             std::string_view path, bool required,
                             MonitorSelection *selection, std::string *error) {
  if (selection == nullptr || error == nullptr) return false;
  *selection = {};
  if (!value.valid()) {
    if (!required) return true;
    *error = std::string(path) + " is required";
    return false;
  }

  if (value.type() == PLAINROOT_CONFIG_VALUE_STRING) {
    const std::string_view name = value.string();
    if (name == "all") {
      selection->all = true;
      return true;
    }
    return append_name(name, path, selection, error);
  }

  if (value.type() != PLAINROOT_CONFIG_VALUE_ARRAY || value.size() == 0 ||
      value.size() > kMaximumMonitorNames) {
    *error = std::string(path) +
             " must be 'all', a monitor name, or a nonempty list of up to 32 "
             "monitor names";
    return false;
  }
  for (size_t index = 0; index < value.size(); ++index) {
    const auto item = value.at(index);
    const std::string item_path = std::string(path) + "[" +
                                  std::to_string(index + 1) + "]";
    if (item.type() != PLAINROOT_CONFIG_VALUE_STRING) {
      *error = item_path + " must be a monitor name string";
      return false;
    }
    if (!append_name(item.string(), item_path, selection, error)) return false;
  }
  return true;
}

}  // namespace plainroot::panel
