#include "compositor_state.hpp"

#include <jansson.h>
#include <plainroot/plugins/client.h>

#include <algorithm>
#include <charconv>
#include <memory>

namespace plainroot::panel {
namespace {

using Json = std::unique_ptr<json_t, decltype(&json_decref)>;

Json decode(std::string_view text) {
  return {json_loadb(text.data(), text.size(), JSON_REJECT_DUPLICATES, nullptr),
          json_decref};
}

std::string text_field(json_t *object, const char *key, size_t max_bytes) {
  const auto *value = json_object_get(object, key);
  const auto *text = json_string_value(value);
  const auto length = json_string_length(value);
  if (text == nullptr || length > max_bytes) return {};
  std::string result(text, length);
  for (auto &byte : result)
    if (static_cast<unsigned char>(byte) < 0x20 || byte == 0x7f) byte = ' ';
  return result;
}

std::optional<Workspace> read_workspace(json_t *value,
                                        const WorkspaceNames &default_names) {
  const auto id = json_integer_value(json_object_get(value, "id"));
  auto name = text_field(value, "name", 256);
  // Current Hyprland identifies special workspaces by address. Older versions
  // expose the same selector in name and may also assign a negative ID.
  auto address = text_field(value, "address", 256);
  if (address.empty()) address = name;
  if (address.starts_with(debug_workspace_prefix) && address.size() > debug_workspace_prefix.size())
    return Workspace{id, std::move(address), true, false, true};
  if (id == 0 || id == -1 || name.empty() || name.starts_with("special:"))
    return std::nullopt;
  if (const auto configured = default_names.find(id);
      configured != default_names.end() && name == std::to_string(id))
    name = configured->second;
  return Workspace{id, std::move(name)};
}

std::string short_layout(std::string_view layout, size_t index) {
  while (index != 0) {
    const auto comma = layout.find(',');
    if (comma == std::string_view::npos) return {};
    layout.remove_prefix(comma + 1);
    --index;
  }
  layout = layout.substr(0, layout.find(','));
  const auto first = layout.find_first_not_of(' ');
  if (first == std::string_view::npos) return {};
  layout = layout.substr(first, layout.find_last_not_of(' ') + 1 - first);
  if (layout.size() > 12) return {};

  std::string abbreviation(layout);
  for (auto &letter : abbreviation)
    if (letter >= 'a' && letter <= 'z') letter -= 'a' - 'A';
  return abbreviation;
}

KeyboardLayout read_keyboard_layout(json_t *devices) {
  size_t index = 0;
  json_t *keyboard = nullptr;
  json_array_foreach(json_object_get(devices, "keyboards"), index, keyboard) {
    if (!json_is_true(json_object_get(keyboard, "main"))) continue;
    auto full_name = text_field(keyboard, "active_keymap", 256);
    if (full_name.empty() || full_name == "none") return {};

    const auto *layout_index = json_object_get(keyboard, "active_layout_index");
    auto layout = text_field(keyboard, "layout", 256);
    std::string short_name;
    if (json_is_integer(layout_index) && json_integer_value(layout_index) >= 0)
      short_name = short_layout(layout, static_cast<size_t>(json_integer_value(layout_index)));
    else if (layout.find(',') == std::string::npos)
      short_name = short_layout(layout, 0);
    if (short_name.empty()) short_name = full_name;
    return {std::move(short_name), std::move(full_name)};
  }
  return {};
}

bool shows_active_window(json_t *monitor, json_t *window) {
  const auto *id = json_object_get(window, "monitor");
  if (!json_is_integer(id) || !json_equal(id, json_object_get(monitor, "id")) ||
      json_is_false(json_object_get(monitor, "focused")) ||
      json_is_false(json_object_get(window, "visible")))
    return false;

  const auto *window_workspace =
      json_object_get(json_object_get(window, "workspace"), "id");
  if (!json_is_integer(window_workspace) ||
      json_is_true(json_object_get(window, "pinned")))
    return true;
  const auto *normal = json_object_get(
      json_object_get(monitor, "activeWorkspace"), "id");
  const auto *special = json_object_get(
      json_object_get(monitor, "specialWorkspace"), "id");
  return json_equal(window_workspace, normal) ||
         json_equal(window_workspace, special);
}

}  // namespace

WorkspaceNames parse_hyprland_workspace_names(std::string_view rules) {
  const auto list = decode(rules);
  WorkspaceNames names;
  size_t index = 0;
  json_t *rule = nullptr;
  json_array_foreach(list.get(), index, rule) {
    if (!json_is_string(json_object_get(rule, "defaultName"))) continue;
    const auto selector = text_field(rule, "workspaceString", 256);
    const auto first = selector.find_first_not_of(' ');
    if (first == std::string::npos) continue;
    const auto *end = selector.data() + selector.find_last_not_of(' ') + 1;
    int64_t id = 0;
    const auto parsed = std::from_chars(selector.data() + first, end, id);
    if (parsed.ec != std::errc{} || parsed.ptr != end || id <= 0) continue;
    auto name = text_field(rule, "defaultName", 256);
    if (name.find_first_not_of(' ') != std::string::npos)
      names.insert_or_assign(id, std::move(name));
  }
  return names;
}

std::optional<CompositorState> parse_hyprland_state(
    std::string_view monitors, std::string_view workspaces,
    std::string_view active_window, std::string_view devices,
    const WorkspaceNames &default_names) {
  const auto monitor_list = decode(monitors);
  const auto workspace_list = decode(workspaces);
  const auto active = decode(active_window);
  const auto input = decode(devices);
  if (!json_is_array(monitor_list.get()) || !json_is_array(workspace_list.get()))
    return std::nullopt;

  CompositorState result;
  size_t index = 0;
  json_t *value = nullptr;
  auto title = text_field(active.get(), "title", 32 * 1024);
  json_array_foreach(monitor_list.get(), index, value) {
    auto name = text_field(value, "name", 127);
    if (name.empty() || json_is_true(json_object_get(value, "disabled"))) continue;
    if (json_is_true(json_object_get(value, "focused"))) result.focused_output = name;
    const auto special = text_field(json_object_get(value, "specialWorkspace"), "name", 256);
    result.widget_editing |= special.starts_with("special:" PLAINROOT_PLUGINS_EDIT_WORKSPACE_PREFIX);
    auto &output = result.outputs[std::move(name)];
    output.active_workspace = read_workspace(
        json_object_get(value, "activeWorkspace"), default_names);
    if (const auto overlay = read_workspace(json_object_get(value, "specialWorkspace"), default_names);
        overlay && overlay->debug)
      output.active_workspace = overlay;
    if (shows_active_window(value, active.get()))
      output.active_title = title;
  }

  json_array_foreach(workspace_list.get(), index, value) {
    const auto name = text_field(value, "monitor", 127);
    const auto output = result.outputs.find(name);
    if (output == result.outputs.end()) continue;
    const auto workspace = read_workspace(value, default_names);
    if (workspace) output->second.workspaces.push_back(*workspace);
  }

  for (auto &[name, output] : result.outputs) {
    auto &list = output.workspaces;
    if (output.active_workspace &&
        std::ranges::none_of(list, [&](const Workspace &workspace) {
          return workspace.same_workspace(*output.active_workspace);
        }))
      list.push_back(*output.active_workspace);
    std::ranges::sort(list, [](const Workspace &left, const Workspace &right) {
      if (left.debug != right.debug) return !left.debug;
      if ((left.id > 0) != (right.id > 0)) return left.id > 0;
      if (left.id > 0) return left.id < right.id;
      return left.name < right.name;
    });
  }
  result.keyboard_layout = read_keyboard_layout(input.get());
  return result;
}

}  // namespace plainroot::panel
