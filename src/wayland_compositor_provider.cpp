#include "wayland_compositor_provider.hpp"

#include "ext-workspace-client-protocol.h"
#include "foreign-toplevel-client-protocol.h"

#include <glib.h>
#include <sys/socket.h>
#include <wayland-client.h>

#include <algorithm>
#include <cerrno>
#include <utility>

namespace plainroot::panel {
namespace {

struct Output {
  uint32_t global;
  std::string name;
};

struct WorkspaceGroup {
  std::vector<wl_output *> outputs;
  std::vector<ext_workspace_handle_v1 *> workspaces;
};

struct WorkspaceInfo {
  Workspace workspace;
  uint32_t state = 0;
};

struct ToplevelProperties {
  std::string title;
  std::vector<wl_output *> outputs;
  bool activated = false;
  bool minimized = false;

  bool visible_and_active() const { return activated && !minimized; }
};

struct Toplevel {
  ToplevelProperties pending;
  ToplevelProperties committed;
  uint64_t activation_order = 0;
};

struct ManagerGlobal {
  uint32_t advertised = 0;
  uint32_t bound = 0;

  bool available() const { return bound != 0 && advertised == bound; }

  void finish() {
    if (advertised == bound) advertised = 0;
    bound = 0;
  }
};

template <typename T>
void append_unique(std::vector<T> &values, T value) {
  if (std::ranges::find(values, value) == values.end()) values.push_back(value);
}

template <typename T>
void destroy_proxy(T *proxy) {
  if (proxy != nullptr) wl_proxy_destroy(reinterpret_cast<wl_proxy *>(proxy));
}

}  // namespace

struct WaylandCompositorProvider::Connection {
  Connection(Updated updated, void *data) : callback(updated), user_data(data) {}
  ~Connection() {
    if (source != nullptr) {
      g_source_destroy(&source->base);
      g_source_unref(&source->base);
    }
    disconnect();
  }

  bool start();
  void disconnect();
  void add_global(uint32_t name, std::string_view interface, uint32_t version);
  void remove_global(uint32_t name);
  void bind_managers();
  void finish_workspaces(ext_workspace_manager_v1 *manager);
  void finish_toplevels(zwlr_foreign_toplevel_manager_v1 *manager);
  void commit_workspaces();
  bool activate(const Workspace &workspace);
  void publish();
  bool flush();

  struct DisplaySource {
    GSource base;
    Connection *connection;
    void *poll_tag;
    GIOCondition registered_events;
  };

  static const wl_registry_listener registry_events;
  static const wl_callback_listener registry_sync_events;
  static const wl_output_listener output_events;
  static const ext_workspace_manager_v1_listener workspace_manager_events;
  static const ext_workspace_group_handle_v1_listener group_events;
  static const ext_workspace_handle_v1_listener workspace_events;
  static const zwlr_foreign_toplevel_manager_v1_listener toplevel_manager_events;
  static const zwlr_foreign_toplevel_handle_v1_listener toplevel_events;

  Updated callback;
  void *user_data;
  wl_display *display = nullptr;
  wl_registry *registry = nullptr;
  wl_callback *registry_sync = nullptr;
  DisplaySource *source = nullptr;
  bool connection_failed = false;

  ManagerGlobal workspace_global;
  ext_workspace_manager_v1 *workspace_manager = nullptr;
  int64_t next_workspace_id = 0;
  std::map<ext_workspace_group_handle_v1 *, WorkspaceGroup> groups;
  std::map<ext_workspace_handle_v1 *, WorkspaceInfo> workspaces;
  std::map<wl_output *, CompositorOutput> committed_workspaces;

  ManagerGlobal toplevel_global;
  zwlr_foreign_toplevel_manager_v1 *toplevel_manager = nullptr;
  uint64_t activation_order = 0;
  std::map<zwlr_foreign_toplevel_handle_v1 *, Toplevel> toplevels;

  std::map<wl_output *, Output> outputs;
  CompositorState last_state;
};

bool WaylandCompositorProvider::Connection::start() {
  display = wl_display_connect(nullptr);
  if (display == nullptr) return false;
  registry = wl_display_get_registry(display);
  if (registry == nullptr ||
      wl_registry_add_listener(registry, &registry_events, this) != 0)
    return false;

  // Bind the initial wl_outputs before the managers can reference them.
  registry_sync = wl_display_sync(display);
  if (registry_sync == nullptr ||
      wl_callback_add_listener(registry_sync, &registry_sync_events, this) != 0)
    return false;

  static GSourceFuncs source_functions{
    [](GSource *base, gint *timeout) -> gboolean {
      *timeout = -1;
      auto &connection = *reinterpret_cast<DisplaySource *>(base)->connection;
      connection.connection_failed = !connection.flush();
      return connection.connection_failed;
    },
    nullptr,
    [](GSource *base, GSourceFunc, gpointer) -> gboolean {
      auto &source = *reinterpret_cast<DisplaySource *>(base);
      auto &connection = *source.connection;
      const auto events = g_source_query_unix_fd(base, source.poll_tag);
      if (connection.connection_failed || (events & (G_IO_ERR | G_IO_HUP)) != 0 ||
          ((events & G_IO_IN) != 0 && wl_display_dispatch(connection.display) < 0) ||
          !connection.flush()) {
        connection.disconnect();
        connection.publish();
        return G_SOURCE_REMOVE;
      }
      connection.publish();
      return G_SOURCE_CONTINUE;
    },
    nullptr, nullptr, nullptr,
  };

  source = reinterpret_cast<DisplaySource *>(
      g_source_new(&source_functions, sizeof(DisplaySource)));
  source->connection = this;
  source->registered_events = G_IO_IN;
  source->poll_tag = g_source_add_unix_fd(
      &source->base, wl_display_get_fd(display), source->registered_events);
  g_source_set_name(&source->base, "plainroot-panel Wayland compositor state");
  return g_source_attach(&source->base, nullptr) != 0;
}

bool WaylandCompositorProvider::Connection::flush() {
  const bool sent = wl_display_flush(display) >= 0;
  if (!sent && errno != EAGAIN) return false;
  const auto events = static_cast<GIOCondition>(G_IO_IN | (sent ? 0 : G_IO_OUT));
  if (events != source->registered_events) {
    // Modifying the registration wakes the GLib main context.
    g_source_modify_unix_fd(&source->base, source->poll_tag, events);
    source->registered_events = events;
  }
  return true;
}

void WaylandCompositorProvider::Connection::disconnect() {
  for (const auto &[handle, group] : groups) destroy_proxy(handle);
  for (const auto &[handle, workspace] : workspaces) destroy_proxy(handle);
  for (const auto &[handle, toplevel] : toplevels) destroy_proxy(handle);
  for (const auto &[handle, output] : outputs) destroy_proxy(handle);
  groups.clear();
  workspaces.clear();
  toplevels.clear();
  outputs.clear();
  committed_workspaces.clear();
  destroy_proxy(std::exchange(workspace_manager, nullptr));
  destroy_proxy(std::exchange(toplevel_manager, nullptr));
  destroy_proxy(std::exchange(registry_sync, nullptr));
  destroy_proxy(std::exchange(registry, nullptr));
  if (display != nullptr) wl_display_disconnect(std::exchange(display, nullptr));
}

void WaylandCompositorProvider::Connection::add_global(
    uint32_t name, std::string_view interface, uint32_t version) {
  if (interface == wl_output_interface.name && version >= WL_OUTPUT_NAME_SINCE_VERSION) {
    auto *output = static_cast<wl_output *>(wl_registry_bind(
        registry, name, &wl_output_interface, WL_OUTPUT_NAME_SINCE_VERSION));
    if (output == nullptr) return;
    outputs.emplace(output, Output{name, {}});
    wl_output_add_listener(output, &output_events, this);
  } else if (interface == ext_workspace_manager_v1_interface.name) {
    workspace_global.advertised = name;
  } else if (interface == zwlr_foreign_toplevel_manager_v1_interface.name) {
    toplevel_global.advertised = name;
  }
  if (registry_sync == nullptr) bind_managers();
}

void WaylandCompositorProvider::Connection::remove_global(uint32_t name) {
  if (name == workspace_global.advertised) workspace_global.advertised = 0;
  if (name == toplevel_global.advertised) toplevel_global.advertised = 0;
  if (name == workspace_global.bound && workspace_manager != nullptr)
    ext_workspace_manager_v1_stop(workspace_manager);
  if (name == toplevel_global.bound && toplevel_manager != nullptr)
    zwlr_foreign_toplevel_manager_v1_stop(toplevel_manager);

  const auto found = std::ranges::find_if(outputs, [name](const auto &entry) {
    return entry.second.global == name;
  });
  if (found == outputs.end()) return;
  auto *output = found->first;
  committed_workspaces.erase(output);
  for (auto &[handle, group] : groups) std::erase(group.outputs, output);
  for (auto &[handle, toplevel] : toplevels) {
    std::erase(toplevel.pending.outputs, output);
    std::erase(toplevel.committed.outputs, output);
  }
  outputs.erase(found);
  wl_output_release(output);
}

void WaylandCompositorProvider::Connection::bind_managers() {
  if (workspace_global.advertised != 0 && workspace_manager == nullptr) {
    workspace_manager = static_cast<ext_workspace_manager_v1 *>(wl_registry_bind(
        registry, workspace_global.advertised, &ext_workspace_manager_v1_interface, 1));
    if (workspace_manager != nullptr) {
      workspace_global.bound = workspace_global.advertised;
      ext_workspace_manager_v1_add_listener(workspace_manager, &workspace_manager_events, this);
    }
  }
  if (toplevel_global.advertised != 0 && toplevel_manager == nullptr) {
    toplevel_manager = static_cast<zwlr_foreign_toplevel_manager_v1 *>(wl_registry_bind(
        registry, toplevel_global.advertised, &zwlr_foreign_toplevel_manager_v1_interface, 1));
    if (toplevel_manager != nullptr) {
      toplevel_global.bound = toplevel_global.advertised;
      zwlr_foreign_toplevel_manager_v1_add_listener(toplevel_manager, &toplevel_manager_events, this);
    }
  }
}

void WaylandCompositorProvider::Connection::finish_workspaces(ext_workspace_manager_v1 *manager) {
  for (const auto &[handle, group] : groups) ext_workspace_group_handle_v1_destroy(handle);
  for (const auto &[handle, workspace] : workspaces) ext_workspace_handle_v1_destroy(handle);
  groups.clear();
  workspaces.clear();
  committed_workspaces.clear();
  ext_workspace_manager_v1_destroy(manager);
  workspace_manager = nullptr;
  workspace_global.finish();
  bind_managers();
}

void WaylandCompositorProvider::Connection::finish_toplevels(
    zwlr_foreign_toplevel_manager_v1 *manager) {
  for (const auto &[handle, toplevel] : toplevels)
    zwlr_foreign_toplevel_handle_v1_destroy(handle);
  toplevels.clear();
  zwlr_foreign_toplevel_manager_v1_destroy(manager);
  toplevel_manager = nullptr;
  toplevel_global.finish();
  bind_managers();
}

void WaylandCompositorProvider::Connection::commit_workspaces() {
  committed_workspaces.clear();
  for (const auto &[handle, group] : groups) {
    CompositorOutput snapshot;
    for (auto *workspace : group.workspaces) {
      const auto &info = workspaces.at(workspace);
      if ((info.state & EXT_WORKSPACE_HANDLE_V1_STATE_HIDDEN) != 0 ||
          info.workspace.name.empty()) continue;
      snapshot.workspaces.push_back(info.workspace);
      if ((info.state & EXT_WORKSPACE_HANDLE_V1_STATE_ACTIVE) != 0)
        snapshot.active_workspace = info.workspace;
    }
    if (snapshot.workspaces.empty()) continue;
    for (auto *output : group.outputs)
      committed_workspaces.insert_or_assign(output, snapshot);
  }
}

bool WaylandCompositorProvider::Connection::activate(const Workspace &workspace) {
  if (workspace_manager == nullptr ||
      !workspace_global.available() || !workspace.activatable) return false;

  const auto found = std::ranges::find_if(workspaces, [&](const auto &entry) {
    const auto &info = entry.second;
    return info.workspace.id == workspace.id && info.workspace.activatable &&
           (info.state & EXT_WORKSPACE_HANDLE_V1_STATE_HIDDEN) == 0;
  });
  if (found == workspaces.end()) return false;
  ext_workspace_handle_v1_activate(found->first);
  ext_workspace_manager_v1_commit(workspace_manager);
  return true;
}

void WaylandCompositorProvider::Connection::publish() {
  CompositorState state;
  if (workspace_global.available()) {
    for (const auto &[output, snapshot] : committed_workspaces) {
      const auto &name = outputs.at(output).name;
      if (!name.empty()) state.outputs.emplace(name, snapshot);
    }
  }

  const Toplevel *active = nullptr;
  if (toplevel_global.available()) {
    for (const auto &[handle, toplevel] : toplevels) {
      if (toplevel.committed.visible_and_active() &&
          (active == nullptr || toplevel.activation_order > active->activation_order))
        active = &toplevel;
    }
  }
  if (active != nullptr) {
    // The protocol lists intersected outputs without identifying a primary.
    for (auto *output : active->committed.outputs) {
      const auto &name = outputs.at(output).name;
      if (name.empty()) continue;
      state.focused_output = name;
      state.outputs[name].active_title = active->committed.title;
      break;
    }
  }

  if (state != last_state) {
    last_state = state;
    try {
      callback(user_data, std::move(state));
    } catch (...) {
      // Consumer exceptions must not escape the GLib source.
    }
  }
}

const wl_registry_listener WaylandCompositorProvider::Connection::registry_events{
  [](void *data, wl_registry *, uint32_t name, const char *interface, uint32_t version) {
    static_cast<Connection *>(data)->add_global(name, interface, version);
  },
  [](void *data, wl_registry *, uint32_t name) {
    static_cast<Connection *>(data)->remove_global(name);
  },
};

const wl_callback_listener WaylandCompositorProvider::Connection::registry_sync_events{
  [](void *data, wl_callback *callback, uint32_t) {
    auto &connection = *static_cast<Connection *>(data);
    wl_callback_destroy(callback);
    connection.registry_sync = nullptr;
    connection.bind_managers();
  },
};

const wl_output_listener WaylandCompositorProvider::Connection::output_events{
  [](void *, wl_output *, int32_t, int32_t, int32_t, int32_t, int32_t,
      const char *, const char *, int32_t) {},
  [](void *, wl_output *, uint32_t, int32_t, int32_t, int32_t) {},
  [](void *, wl_output *) {},
  [](void *, wl_output *, int32_t) {},
  [](void *data, wl_output *output, const char *name) {
    static_cast<Connection *>(data)->outputs.at(output).name = name;
  },
  [](void *, wl_output *, const char *) {},
};

const ext_workspace_manager_v1_listener WaylandCompositorProvider::Connection::workspace_manager_events{
  [](void *data, ext_workspace_manager_v1 *, ext_workspace_group_handle_v1 *group) {
    static_cast<Connection *>(data)->groups.try_emplace(group);
    ext_workspace_group_handle_v1_add_listener(group, &group_events, data);
  },
  [](void *data, ext_workspace_manager_v1 *, ext_workspace_handle_v1 *workspace) {
    auto &connection = *static_cast<Connection *>(data);
    connection.workspaces.emplace(workspace, WorkspaceInfo{
        {++connection.next_workspace_id, {}, false, false}, 0});
    ext_workspace_handle_v1_add_listener(workspace, &workspace_events, data);
  },
  [](void *data, ext_workspace_manager_v1 *) {
    static_cast<Connection *>(data)->commit_workspaces();
  },
  [](void *data, ext_workspace_manager_v1 *manager) {
    static_cast<Connection *>(data)->finish_workspaces(manager);
  },
};

const ext_workspace_group_handle_v1_listener WaylandCompositorProvider::Connection::group_events{
  [](void *, ext_workspace_group_handle_v1 *, uint32_t) {},
  [](void *data, ext_workspace_group_handle_v1 *group, wl_output *output) {
    auto &connection = *static_cast<Connection *>(data);
    if (connection.outputs.contains(output))
      append_unique(connection.groups.at(group).outputs, output);
  },
  [](void *data, ext_workspace_group_handle_v1 *group, wl_output *output) {
    std::erase(static_cast<Connection *>(data)->groups.at(group).outputs, output);
  },
  [](void *data, ext_workspace_group_handle_v1 *group, ext_workspace_handle_v1 *workspace) {
    append_unique(static_cast<Connection *>(data)->groups.at(group).workspaces, workspace);
  },
  [](void *data, ext_workspace_group_handle_v1 *group, ext_workspace_handle_v1 *workspace) {
    std::erase(static_cast<Connection *>(data)->groups.at(group).workspaces, workspace);
  },
  [](void *data, ext_workspace_group_handle_v1 *group) {
    static_cast<Connection *>(data)->groups.erase(group);
    ext_workspace_group_handle_v1_destroy(group);
  },
};

const ext_workspace_handle_v1_listener WaylandCompositorProvider::Connection::workspace_events{
  [](void *, ext_workspace_handle_v1 *, const char *) {},
  [](void *data, ext_workspace_handle_v1 *workspace, const char *name) {
    static_cast<Connection *>(data)->workspaces.at(workspace).workspace.name = name;
  },
  [](void *, ext_workspace_handle_v1 *, wl_array *) {},
  [](void *data, ext_workspace_handle_v1 *workspace, uint32_t state) {
    static_cast<Connection *>(data)->workspaces.at(workspace).state = state;
  },
  [](void *data, ext_workspace_handle_v1 *workspace, uint32_t capabilities) {
    static_cast<Connection *>(data)->workspaces.at(workspace).workspace.activatable =
        (capabilities & EXT_WORKSPACE_HANDLE_V1_WORKSPACE_CAPABILITIES_ACTIVATE) != 0;
  },
  [](void *data, ext_workspace_handle_v1 *workspace) {
    static_cast<Connection *>(data)->workspaces.erase(workspace);
    ext_workspace_handle_v1_destroy(workspace);
  },
};

const zwlr_foreign_toplevel_manager_v1_listener
    WaylandCompositorProvider::Connection::toplevel_manager_events{
  [](void *data, zwlr_foreign_toplevel_manager_v1 *, zwlr_foreign_toplevel_handle_v1 *toplevel) {
    static_cast<Connection *>(data)->toplevels.try_emplace(toplevel);
    zwlr_foreign_toplevel_handle_v1_add_listener(toplevel, &toplevel_events, data);
  },
  [](void *data, zwlr_foreign_toplevel_manager_v1 *manager) {
    static_cast<Connection *>(data)->finish_toplevels(manager);
  },
};

const zwlr_foreign_toplevel_handle_v1_listener WaylandCompositorProvider::Connection::toplevel_events{
  [](void *data, zwlr_foreign_toplevel_handle_v1 *toplevel, const char *title) {
    static_cast<Connection *>(data)->toplevels.at(toplevel).pending.title = title;
  },
  [](void *, zwlr_foreign_toplevel_handle_v1 *, const char *) {},
  [](void *data, zwlr_foreign_toplevel_handle_v1 *toplevel, wl_output *output) {
    auto &connection = *static_cast<Connection *>(data);
    if (connection.outputs.contains(output))
      append_unique(connection.toplevels.at(toplevel).pending.outputs, output);
  },
  [](void *data, zwlr_foreign_toplevel_handle_v1 *toplevel, wl_output *output) {
    std::erase(static_cast<Connection *>(data)->toplevels.at(toplevel).pending.outputs, output);
  },
  [](void *data, zwlr_foreign_toplevel_handle_v1 *toplevel, wl_array *states) {
    auto &pending = static_cast<Connection *>(data)->toplevels.at(toplevel).pending;
    pending.activated = false;
    pending.minimized = false;
    const auto *values = static_cast<const uint32_t *>(states->data);
    for (size_t index = 0; index < states->size / sizeof(*values); ++index) {
      pending.activated |= values[index] == ZWLR_FOREIGN_TOPLEVEL_HANDLE_V1_STATE_ACTIVATED;
      pending.minimized |= values[index] == ZWLR_FOREIGN_TOPLEVEL_HANDLE_V1_STATE_MINIMIZED;
    }
  },
  [](void *data, zwlr_foreign_toplevel_handle_v1 *toplevel) {
    auto &connection = *static_cast<Connection *>(data);
    auto &window = connection.toplevels.at(toplevel);
    if (window.pending.visible_and_active() && !window.committed.visible_and_active())
      window.activation_order = ++connection.activation_order;
    window.committed = window.pending;
  },
  [](void *data, zwlr_foreign_toplevel_handle_v1 *toplevel) {
    static_cast<Connection *>(data)->toplevels.erase(toplevel);
    zwlr_foreign_toplevel_handle_v1_destroy(toplevel);
  },
  nullptr,  // Parent is only sent starting at version 3.
};

WaylandCompositorProvider::WaylandCompositorProvider(Updated callback, void *user_data)
    : callback_(callback), user_data_(user_data) {}
WaylandCompositorProvider::~WaylandCompositorProvider() = default;

bool WaylandCompositorProvider::start() {
  if (connection_ != nullptr || callback_ == nullptr) return false;
  auto connection = std::make_unique<Connection>(callback_, user_data_);
  if (!connection->start()) return false;
  connection_ = std::move(connection);
  return true;
}

void WaylandCompositorProvider::stop() {
  connection_.reset();
}

pid_t WaylandCompositorProvider::compositor_pid() const {
  if (connection_ == nullptr || connection_->display == nullptr) return 0;
  ucred credentials{};
  socklen_t size = sizeof(credentials);
  return getsockopt(wl_display_get_fd(connection_->display), SOL_SOCKET, SO_PEERCRED,
                    &credentials, &size) == 0 ? credentials.pid : 0;
}

bool WaylandCompositorProvider::activate_workspace(const Workspace &workspace) {
  return connection_ != nullptr && connection_->activate(workspace);
}

}  // namespace plainroot::panel
