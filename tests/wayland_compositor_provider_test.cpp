#include "wayland_compositor_provider.hpp"

#include "ext-workspace-server-protocol.h"
#include "foreign-toplevel-server-protocol.h"

#include <glib.h>
#include <sys/socket.h>
#include <unistd.h>
#include <wayland-server.h>

#include <initializer_list>
#include <string>
#include <utility>

namespace {

using namespace plainroot::panel;

struct Output {
  const char *name;
  wl_global *global = nullptr;
  wl_resource *resource = nullptr;
};

struct Fixture {
  Fixture() {
    int sockets[2]{};
    g_assert_cmpint(socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sockets), ==, 0);
    client = wl_client_create(display, sockets[0]);
    g_assert_nonnull(client);
    g_setenv("WAYLAND_SOCKET", std::to_string(sockets[1]).c_str(), true);
    add_output(first);
    add_output(second);
    workspace_global = wl_global_create(display, &ext_workspace_manager_v1_interface, 1,
        this, [](wl_client *client, void *data, uint32_t version, uint32_t id) {
          auto &fixture = *static_cast<Fixture *>(data);
          fixture.workspace_manager =
              wl_resource_create(client, &ext_workspace_manager_v1_interface, version, id);
          static const struct ext_workspace_manager_v1_interface requests{
            [](wl_client *, wl_resource *manager) {
              ++owner(manager).commits;
            },
            [](wl_client *, wl_resource *manager) {
              ext_workspace_manager_v1_send_finished(manager);
              owner(manager).workspace_manager = nullptr;
              wl_resource_destroy(manager);
            },
          };
          wl_resource_set_implementation(fixture.workspace_manager, &requests, data, nullptr);
        });
    add_toplevel_manager();
  }

  ~Fixture() {
    wl_display_destroy_clients(display);
    wl_display_destroy(display);
  }

  void add_output(Output &output) {
    output.global = wl_global_create(display, &wl_output_interface, 4, &output,
        [](wl_client *client, void *data, uint32_t version, uint32_t id) {
          auto &output = *static_cast<Output *>(data);
          output.resource = wl_resource_create(client, &wl_output_interface, version, id);
          static const struct wl_output_interface requests{release};
          wl_resource_set_implementation(output.resource, &requests, data, nullptr);
          wl_output_send_name(output.resource, output.name);
          wl_output_send_done(output.resource);
        });
  }

  void add_toplevel_manager() {
    toplevel_global = wl_global_create(display, &zwlr_foreign_toplevel_manager_v1_interface, 1,
        this, [](wl_client *client, void *data, uint32_t version, uint32_t id) {
          auto &fixture = *static_cast<Fixture *>(data);
          fixture.toplevel_manager =
              wl_resource_create(client, &zwlr_foreign_toplevel_manager_v1_interface, version, id);
          static const struct zwlr_foreign_toplevel_manager_v1_interface requests{
            [](wl_client *, wl_resource *manager) {
              zwlr_foreign_toplevel_manager_v1_send_finished(manager);
              owner(manager).toplevel_manager = nullptr;
              wl_resource_destroy(manager);
            },
          };
          wl_resource_set_implementation(fixture.toplevel_manager, &requests, data, nullptr);
        });
  }

  wl_resource *group(const Output &output) {
    auto *group = wl_resource_create(client, &ext_workspace_group_handle_v1_interface, 1, 0);
    static const struct ext_workspace_group_handle_v1_interface requests{nullptr, release};
    wl_resource_set_implementation(group, &requests, nullptr, nullptr);
    ext_workspace_manager_v1_send_workspace_group(workspace_manager, group);
    ext_workspace_group_handle_v1_send_capabilities(group, 0);
    ext_workspace_group_handle_v1_send_output_enter(group, output.resource);
    return group;
  }

  wl_resource *workspace(wl_resource *group, const char *name, uint32_t state, uint32_t caps) {
    auto *workspace = wl_resource_create(client, &ext_workspace_handle_v1_interface, 1, 0);
    static const struct ext_workspace_handle_v1_interface requests{
      release,
      [](wl_client *, wl_resource *workspace) { owner(workspace).activated = workspace; },
      nullptr, nullptr, nullptr,
    };
    wl_resource_set_implementation(workspace, &requests, this, nullptr);
    ext_workspace_manager_v1_send_workspace(workspace_manager, workspace);
    ext_workspace_handle_v1_send_name(workspace, name);
    ext_workspace_handle_v1_send_state(workspace, state);
    ext_workspace_handle_v1_send_capabilities(workspace, caps);
    ext_workspace_group_handle_v1_send_workspace_enter(group, workspace);
    return workspace;
  }

  wl_resource *toplevel(const Output &output, const char *title) {
    auto *window = wl_resource_create(client, &zwlr_foreign_toplevel_handle_v1_interface, 1, 0);
    static const struct zwlr_foreign_toplevel_handle_v1_interface requests{
      nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, release, nullptr, nullptr,
    };
    wl_resource_set_implementation(window, &requests, nullptr, nullptr);
    zwlr_foreign_toplevel_manager_v1_send_toplevel(toplevel_manager, window);
    zwlr_foreign_toplevel_handle_v1_send_title(window, title);
    zwlr_foreign_toplevel_handle_v1_send_output_enter(window, output.resource);
    return window;
  }

  void dispatch() {
    // The client and server share this thread. Drain wire traffic in both
    // directions without depending on sleep durations or a host display.
    for (int round = 0; round < 12; ++round) {
      g_assert_cmpint(wl_event_loop_dispatch(wl_display_get_event_loop(display), 0), ==, 0);
      wl_display_flush_clients(display);
      while (g_main_context_iteration(nullptr, false)) {}
    }
  }

  static void state(wl_resource *window, std::initializer_list<uint32_t> states) {
    wl_array wire{states.size() * sizeof(uint32_t), 0, const_cast<uint32_t *>(states.begin())};
    zwlr_foreign_toplevel_handle_v1_send_state(window, &wire);
  }

  static Fixture &owner(wl_resource *resource) {
    return *static_cast<Fixture *>(wl_resource_get_user_data(resource));
  }

  static void release(wl_client *, wl_resource *resource) { wl_resource_destroy(resource); }

  wl_display *display = wl_display_create();
  wl_client *client = nullptr;
  Output first{"DP-1"}, second{"DP-2"};
  wl_global *workspace_global = nullptr;
  wl_global *toplevel_global = nullptr;
  wl_resource *workspace_manager = nullptr;
  wl_resource *toplevel_manager = nullptr;
  wl_resource *activated = nullptr;
  unsigned commits = 0;
};

int poll_result = -1;

int observe_poll(GPollFD *descriptors, guint count, gint timeout) {
  poll_result = g_poll(descriptors, count, timeout);
  return poll_result;
}

void check_idle_poll() {
  auto *context = g_main_context_default();
  const auto previous_poll = g_main_context_get_poll_func(context);
  g_main_context_set_poll_func(context, observe_poll);
  g_main_context_iteration(context, false);
  poll_result = -1;
  g_main_context_iteration(context, false);
  g_main_context_set_poll_func(context, previous_poll);
  g_assert_cmpint(poll_result, ==, 0);
}

void check_provider() {
  Fixture fixture;
  CompositorState state;
  WaylandCompositorProvider provider([](void *data, CompositorState next) {
    *static_cast<CompositorState *>(data) = std::move(next);
  }, &state);
  g_assert_true(provider.start());
  g_unsetenv("WAYLAND_SOCKET");
  fixture.dispatch();
  g_assert_nonnull(fixture.workspace_manager);
  g_assert_nonnull(fixture.toplevel_manager);
  g_assert_true(state.outputs.empty());
  check_idle_poll();

  auto *first_group = fixture.group(fixture.first);
  auto *second_group = fixture.group(fixture.second);
  constexpr auto active = EXT_WORKSPACE_HANDLE_V1_STATE_ACTIVE;
  constexpr auto hidden = EXT_WORKSPACE_HANDLE_V1_STATE_HIDDEN;
  constexpr auto can_activate = EXT_WORKSPACE_HANDLE_V1_WORKSPACE_CAPABILITIES_ACTIVATE;
  auto *one = fixture.workspace(first_group, "Desk", active, can_activate);
  auto *two = fixture.workspace(first_group, "Desk", 0, 0);
  fixture.workspace(first_group, "Hidden", hidden, can_activate);
  fixture.workspace(second_group, "Other", active, can_activate);
  fixture.dispatch();
  g_assert_true(state.outputs.empty());

  ext_workspace_manager_v1_send_done(fixture.workspace_manager);
  fixture.dispatch();
  const auto &initial = state.outputs.at(fixture.first.name);
  g_assert_cmpuint(initial.workspaces.size(), ==, 2);
  g_assert_true(initial.active_workspace == initial.workspaces[0]);
  const auto second_workspace = initial.workspaces[1];
  g_assert_cmpint(initial.workspaces[0].id, !=, second_workspace.id);
  g_assert_false(second_workspace.activatable);
  g_assert_false(provider.activate_workspace(second_workspace));
  g_assert_cmpuint(state.outputs.at(fixture.second.name).workspaces.size(), ==, 1);

  ext_workspace_handle_v1_send_capabilities(two, can_activate);
  ext_workspace_manager_v1_send_done(fixture.workspace_manager);
  fixture.dispatch();
  g_assert_true(provider.activate_workspace(state.outputs.at(fixture.first.name).workspaces[1]));
  fixture.dispatch();
  g_assert_true(fixture.activated == two);
  g_assert_cmpuint(fixture.commits, ==, 1);

  ext_workspace_handle_v1_send_state(one, 0);
  ext_workspace_handle_v1_send_state(two, active);
  ext_workspace_manager_v1_send_done(fixture.workspace_manager);
  ext_workspace_handle_v1_send_name(two, "Pending rename");
  fixture.dispatch();
  g_assert_true(state.outputs.at(fixture.first.name).active_workspace->name == "Desk");
  ext_workspace_manager_v1_send_done(fixture.workspace_manager);
  fixture.dispatch();
  g_assert_true(state.outputs.at(fixture.first.name).active_workspace->name == "Pending rename");

  auto *window = fixture.toplevel(fixture.first, "Initial title");
  constexpr auto activated = ZWLR_FOREIGN_TOPLEVEL_HANDLE_V1_STATE_ACTIVATED;
  constexpr auto minimized = ZWLR_FOREIGN_TOPLEVEL_HANDLE_V1_STATE_MINIMIZED;
  Fixture::state(window, {activated});
  fixture.dispatch();
  g_assert_true(state.focused_output.empty());
  zwlr_foreign_toplevel_handle_v1_send_done(window);
  fixture.dispatch();
  g_assert_true(state.outputs.at(fixture.first.name).active_title == "Initial title");

  auto *other = fixture.toplevel(fixture.second, "Other output");
  Fixture::state(other, {activated});
  zwlr_foreign_toplevel_handle_v1_send_done(other);
  fixture.dispatch();
  g_assert_true(state.focused_output == fixture.second.name);
  g_assert_true(state.outputs.at(fixture.first.name).active_title.empty());
  g_assert_true(state.outputs.at(fixture.second.name).active_title == "Other output");

  Fixture::state(window, {});
  Fixture::state(other, {activated, minimized});
  zwlr_foreign_toplevel_handle_v1_send_done(window);
  zwlr_foreign_toplevel_handle_v1_send_done(other);
  fixture.dispatch();
  g_assert_true(state.focused_output.empty());

  Fixture::state(window, {activated});
  zwlr_foreign_toplevel_handle_v1_send_title(window, "New title");
  zwlr_foreign_toplevel_handle_v1_send_done(window);
  zwlr_foreign_toplevel_handle_v1_send_closed(other);
  fixture.dispatch();
  g_assert_true(state.outputs.at(fixture.first.name).active_title == "New title");

  wl_global_remove(fixture.first.global);
  fixture.dispatch();
  g_assert_false(state.outputs.contains(fixture.first.name));
  g_assert_true(state.focused_output.empty());

  wl_global_remove(fixture.toplevel_global);
  fixture.dispatch();
  g_assert_null(fixture.toplevel_manager);
  wl_global_destroy(fixture.toplevel_global);
  fixture.add_toplevel_manager();
  fixture.dispatch();
  g_assert_nonnull(fixture.toplevel_manager);
  other = fixture.toplevel(fixture.second, "Rebound title");
  Fixture::state(other, {activated});
  zwlr_foreign_toplevel_handle_v1_send_done(other);
  fixture.dispatch();
  g_assert_true(state.outputs.at(fixture.second.name).active_title == "Rebound title");

  wl_global_remove(fixture.workspace_global);
  fixture.dispatch();
  g_assert_null(fixture.workspace_manager);
  g_assert_true(state.outputs.at(fixture.second.name).workspaces.empty());
  g_assert_true(state.outputs.at(fixture.second.name).active_title == "Rebound title");
  wl_client_destroy(fixture.client);
  while (g_main_context_iteration(nullptr, false)) {}
  g_assert_true(state.outputs.empty());
}

}  // namespace

int main() {
  check_provider();
}
