#include "compositor_state.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <string_view>

namespace {

bool require(bool condition, const char *message) {
  if (!condition) std::fprintf(stderr, "%s\n", message);
  return condition;
}

constexpr std::string_view monitors = R"([
  {"id": 2, "name": "DP-2",  "activeWorkspace": {"id": -1337, "name": "Coding"}, "focused": false},
  {"id": 1, "name": "eDP-1", "activeWorkspace": {"id": 2, "name": "2"}, "focused": true},
  {"id": 3, "name": "mirrored", "disabled": true}
])";
constexpr std::string_view workspaces = R"([
  {"id": 10, "monitor": "eDP-1", "name": "10"},
  {"id": 1, "monitor": "eDP-1", "name": "1"},
  {"id": -98, "monitor": "eDP-1", "name": "special:music"},
  {"id": 4, "monitor": "DP-2", "name": "4"},
  {"id": 5, "monitor": "mirrored", "name": "5"}
])";
constexpr std::string_view active = R"({"monitor":1,"title":"Report\nملف.md"})";
constexpr std::string_view devices = R"json({"keyboards": [
  {"active_keymap":"English (US)", "layout":"us", "main":false},
  {"active_keymap":"Arabic", "layout":"us, ara", "active_layout_index":1, "main":true}
]})json";

}  // namespace

int main() {
  using plainroot::panel::parse_hyprland_state;
  using plainroot::panel::parse_hyprland_workspace_names;
  using plainroot::panel::Workspace;
  const auto state = parse_hyprland_state(monitors, workspaces, active, devices);
  if (!require(state && state->outputs.size() == 2,
               "load both usable outputs"))
    return 1;
  const auto &internal = state->outputs.at("eDP-1");
  const auto &external = state->outputs.at("DP-2");
  const std::array expected_internal{Workspace{1, "1"}, Workspace{2, "2"}, Workspace{10, "10"}};
  const std::array expected_external{Workspace{4, "4"}, Workspace{-1337, "Coding"}};
  if (!require(state->focused_output == "eDP-1" &&
                   internal.active_title == "Report ملف.md" &&
                   external.active_title.empty(),
               "identify the focused output for the title and keyboard entry") ||
      !require(std::ranges::equal(internal.workspaces, expected_internal),
               "insert the current workspace and sort normal workspaces") ||
      !require(std::ranges::equal(external.workspaces, expected_external),
               "identify named workspaces on their own output") ||
      !require(state->keyboard_layout.short_name == "ARA" &&
                   state->keyboard_layout.full_name == "Arabic",
               "format the main keyboard's active layout"))
    return 1;

  const auto names = parse_hyprland_workspace_names(R"([
    {"workspaceString":"1","defaultName":"Web"},
    {"workspaceString":" 2 ","defaultName":"أعمال"},
    {"workspaceString":"4","defaultName":"   "},
    {"workspaceString":"7","defaultName":"Hidden"},
    {"workspaceString":"10","defaultName":"Files"},
    {"workspaceString":"name:Coding","defaultName":"Other"}
  ])");
  const auto named = parse_hyprland_state(monitors, workspaces, active, devices, names);
  const auto renamed = parse_hyprland_state(monitors,
      R"([{"id":10,"monitor":"eDP-1","name":"My files"}])", active, devices, names);
  const std::array expected_named{Workspace{1, "Web"}, Workspace{2, "أعمال"}, Workspace{10, "Files"}};
  if (!require(named && named->outputs.at("eDP-1").active_workspace == Workspace{2, "أعمال"} &&
                   std::ranges::equal(named->outputs.at("eDP-1").workspaces, expected_named) &&
                   named->outputs.at("DP-2").workspaces == external.workspaces,
               "apply default names to numbered workspaces without altering the workspace list") ||
      !require(renamed && renamed->outputs.at("eDP-1").workspaces.back().name == "My files",
               "preserve an explicit workspace name from the compositor") ||
      !require(parse_hyprland_workspace_names("unknown request").empty(),
               "ignore workspace rules when the compositor does not provide them"))
    return 1;

  const auto debug = parse_hyprland_state(
      R"([{"name":"DP","specialWorkspace":{"address":"special:plainroot-debug-editor-2"}}])",
      R"([{"monitor":"DP","name":"special:plainroot-debug-editor-1","id":-97},
          {"monitor":"DP","address":"special:plainroot-debug-editor-2"},
          {"monitor":"DP","name":"special:unrelated"}])", "{}", "{}");
  if (!require(debug && debug->outputs.at("DP").workspaces.size() == 2 &&
               debug->outputs.at("DP").active_workspace == debug->outputs.at("DP").workspaces.back() &&
               !debug->outputs.at("DP").workspaces.front().same_workspace(*debug->outputs.at("DP").active_workspace),
               "identify simultaneous debug sessions by address across Hyprland versions"))
    return 1;

  const auto editing = parse_hyprland_state(
      R"([{"name":"eDP-1","specialWorkspace":{"name":"special:plainroot-widget-edit-5"}}])",
      "[]", "{}", "{}");
  const auto ordinary_special = parse_hyprland_state(
      R"([{"name":"eDP-1","specialWorkspace":{"name":"special:music"}}])", "[]", "{}", "{}");
  if (!require(editing && editing->widget_editing && ordinary_special &&
                   !ordinary_special->widget_editing && !state->widget_editing,
               "recognize the reserved widget edit workspace"))
    return 1;

  const auto no_input = parse_hyprland_state(monitors, "[]", "{}", "{}");
  const auto empty_workspace = parse_hyprland_state(monitors, "[]", "null", devices);
  const auto switched = parse_hyprland_state(monitors, "[]",
      R"({"monitor":1,"workspace":{"id":1},"title":"Previous window"})", "{}");
  const auto pinned = parse_hyprland_state(monitors, "[]",
      R"({"monitor":1,"workspace":{"id":1},"pinned":true,"title":"Pinned window"})", "{}");
  if (!require(no_input && no_input->outputs.at("eDP-1").active_title.empty() &&
                   no_input->keyboard_layout.short_name.empty(),
               "clear absent window and keyboard information") ||
      !require(empty_workspace &&
                   empty_workspace->outputs.at("eDP-1").active_workspace == Workspace{2, "2"} &&
                   empty_workspace->outputs.at("eDP-1").active_title.empty(),
               "retain the active workspace when the active window reply is null") ||
      !require(switched && switched->outputs.at("eDP-1").active_title.empty() &&
                   pinned && pinned->outputs.at("eDP-1").active_title == "Pinned window",
               "hide titles retained from another workspace and honor pinned windows") ||
      !require(!parse_hyprland_state("undefined", "[]", "{}", "{}"),
               "reject an invalid IPC response"))
    return 1;
  return 0;
}
