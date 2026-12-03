#include "hyprland_provider.hpp"

#include <glib.h>

#include <iostream>
#include <string_view>

namespace {

struct Probe {
  GMainLoop *loop;
  plainroot::panel::HyprlandProvider *provider = nullptr;
  std::string_view output;
  std::string_view activation;
  bool sent_activation = false;
};

void changed(void *data, plainroot::panel::CompositorState state) {
  auto &probe = *static_cast<Probe *>(data);
  const auto output = state.outputs.find(probe.output);
  if (output == state.outputs.end()) {
    std::cout << "unavailable\n" << std::flush;
    return;
  }
  const auto &values = output->second;
  const auto active = values.active_workspace ? values.active_workspace->id : 0;
  std::cout << active << '\t' << values.active_title << '\t'
            << state.keyboard_layout.short_name << '\t'
            << (values.active_workspace ? values.active_workspace->name : "")
            << '\n' << std::flush;
  if (probe.sent_activation) return;
  for (const auto &workspace : values.workspaces) {
    if (std::to_string(workspace.id) != probe.activation && workspace.name != probe.activation) continue;
    probe.sent_activation = probe.provider->activate_workspace(workspace);
    break;
  }
}

}  // namespace

int main(int argc, char **argv) {
  if (argc != 4) return 2;
  const std::string_view selector(argv[3]);
  auto *loop = g_main_loop_new(nullptr, false);
  Probe probe{loop, nullptr, argv[2], selector, false};
  {
    plainroot::panel::HyprlandProvider provider(changed, &probe);
    probe.provider = &provider;
    if (!provider.start(argv[1])) {
      g_main_loop_unref(loop);
      return 1;
    }
    g_timeout_add_seconds(10, [](gpointer data) -> gboolean {
      g_main_loop_quit(static_cast<GMainLoop *>(data));
      return G_SOURCE_REMOVE;
    }, loop);
    g_main_loop_run(loop);
  }
  g_main_loop_unref(loop);
}
