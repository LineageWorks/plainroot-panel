#include "hyprland_provider.hpp"

#include <glib-unix.h>
#include <poll.h>
#include <sys/eventfd.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <utility>

namespace plainroot::panel {
namespace {

using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

class Socket final {
 public:
  explicit Socket(int fd = -1) : fd_(fd) {}
  Socket(Socket &&other) noexcept : fd_(std::exchange(other.fd_, -1)) {}
  ~Socket() { if (fd_ >= 0) close(fd_); }
  int get() const { return fd_; }
  explicit operator bool() const { return fd_ >= 0; }

 private:
  int fd_;
};

void signal(int fd) {
  const uint64_t ready = 1;
  while (write(fd, &ready, sizeof(ready)) < 0 && errno == EINTR) {}
}

void drain_signal(int fd) {
  uint64_t count = 0;
  while (read(fd, &count, sizeof(count)) < 0 && errno == EINTR) {}
}

bool wait_for(int fd, short events, Clock::time_point deadline) {
  while (Clock::now() < deadline) {
    const auto remaining =
        std::chrono::ceil<std::chrono::milliseconds>(deadline - Clock::now());
    pollfd ready{fd, events, 0};
    const int result = poll(&ready, 1, static_cast<int>(remaining.count()));
    if (result > 0) return (ready.revents & (events | POLLHUP)) != 0;
    if (result == 0 || errno != EINTR) break;
  }
  return false;
}

Socket connect_socket(const std::filesystem::path &path,
                       Clock::time_point deadline) {
  sockaddr_un address{};
  address.sun_family = AF_UNIX;
  if (path.native().size() >= sizeof(address.sun_path)) return Socket{};
  std::memcpy(address.sun_path, path.c_str(), path.native().size() + 1);
  Socket socket_fd(socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0));
  if (!socket_fd) return socket_fd;
  if (connect(socket_fd.get(), reinterpret_cast<sockaddr *>(&address),
              sizeof(address)) == 0)
    return socket_fd;
  if (errno != EINPROGRESS || !wait_for(socket_fd.get(), POLLOUT, deadline))
    return Socket{};
  int error = 0;
  socklen_t size = sizeof(error);
  if (getsockopt(socket_fd.get(), SOL_SOCKET, SO_ERROR, &error, &size) != 0 ||
      error != 0)
    return Socket{};
  return socket_fd;
}

std::string request(const std::filesystem::path &path, std::string_view command) {
  constexpr size_t maximum_reply = 2 * 1024 * 1024;
  const auto deadline = Clock::now() + 350ms;
  auto fd = connect_socket(path, deadline);
  if (!fd) return {};
  while (!command.empty() && wait_for(fd.get(), POLLOUT, deadline)) {
    const auto sent = send(fd.get(), command.data(), command.size(), MSG_NOSIGNAL);
    if (sent > 0)
      command.remove_prefix(static_cast<size_t>(sent));
    else if (sent == 0 || (errno != EINTR && errno != EAGAIN))
      return {};
  }
  if (!command.empty()) return {};
  shutdown(fd.get(), SHUT_WR);

  std::string reply;
  std::array<char, 8192> buffer{};
  while (wait_for(fd.get(), POLLIN, deadline)) {
    const auto count = recv(fd.get(), buffer.data(), buffer.size(), 0);
    if (count == 0) return reply;
    if (count < 0) {
      if (errno == EINTR || errno == EAGAIN) continue;
      return {};
    }
    if (reply.size() + static_cast<size_t>(count) > maximum_reply) return {};
    reply.append(buffer.data(), static_cast<size_t>(count));
  }
  return {};
}

enum SnapshotPart : unsigned {
  monitors_part = 1U << 0,
  workspaces_part = 1U << 1,
  active_window_part = 1U << 2,
  devices_part = 1U << 3,
  workspace_rules_part = 1U << 4,
  workspace_switch = 1U << 5,
  desktop_parts = monitors_part | workspaces_part | active_window_part,
  all_parts = desktop_parts | devices_part | workspace_rules_part,
};

constexpr auto snapshot_requests = std::to_array<std::string_view>({
    "j/monitors", "j/workspaces", "j/activewindow", "j/devices",
});

unsigned changed_snapshot_parts(std::string_view event) {
  const auto name = event.substr(0, event.find(">>"));
  if (name == "windowtitle" || name == "windowtitlev2")
    return active_window_part;
  if (name == "activelayout") return devices_part;
  if (name == "configreloaded") return all_parts;
  if (name == "activewindow" || name == "activewindowv2")
    return monitors_part | active_window_part;
  if (name == "workspace" || name == "workspacev2" ||
      name == "focusedmon" || name == "focusedmonv2")
    return desktop_parts | workspace_switch;
  constexpr auto desktop_events = std::to_array<std::string_view>({
      "closewindow", "createworkspace", "createworkspacev2",
      "destroyworkspace", "destroyworkspacev2", "moveworkspace",
      "moveworkspacev2", "renameworkspace", "activespecial", "activespecialv2",
  });
  if (std::ranges::find(desktop_events, name) != desktop_events.end())
    return desktop_parts;
  constexpr auto monitor_events = std::to_array<std::string_view>({
      "monitoradded", "monitoraddedv2", "monitorremoved", "monitorremovedv2",
  });
  return std::ranges::find(monitor_events, name) != monitor_events.end()
      ? desktop_parts | devices_part : 0U;
}

bool consume_events(int fd, std::string &unread, unsigned &changed_parts) {
  std::array<char, 4096> buffer{};
  for (unsigned read_count = 0; read_count < 16; ++read_count) {
    const auto size = recv(fd, buffer.data(), buffer.size(), 0);
    if (size == 0) return false;
    if (size < 0) {
      if (errno == EINTR) continue;
      return errno == EAGAIN;
    }
    unread.append(buffer.data(), static_cast<size_t>(size));
    size_t offset = 0;
    for (auto end = unread.find('\n'); end != std::string::npos;
         end = unread.find('\n', offset)) {
      changed_parts |= changed_snapshot_parts(std::string_view(unread).substr(offset, end - offset));
      offset = end + 1;
    }
    unread.erase(0, offset);
    if (unread.size() > 64 * 1024) return false;
  }
  return true;
}

std::string quote_lua(std::string_view text) {
  std::string quoted = "\"";
  for (const unsigned char byte : text) {
    // A fixed-width Lua byte escape prevents a name becoming Lua syntax.
    quoted.push_back('\\');
    quoted.push_back('0' + byte / 100);
    quoted.push_back('0' + (byte / 10) % 10);
    quoted.push_back('0' + byte % 10);
  }
  quoted.push_back('"');
  return quoted;
}

void dispatch_workspace(const std::filesystem::path &control,
                         const Workspace &workspace, bool &legacy) {
  if (workspace.debug) {
    const auto name = workspace.name.substr(std::string_view("special:").size());
    if (!legacy && !request(control, "/dispatch hl.dsp.workspace.toggle_special(" +
        quote_lua(name) + ")").starts_with("Invalid dispatcher")) return;
    legacy = true;
    request(control, "/dispatch togglespecialworkspace " + name);
    return;
  }
  const std::string selector = workspace.id > 0
      ? std::to_string(workspace.id) : "name:" + workspace.name;
  if (!legacy) {
    const auto reply = request(control,
        "/dispatch hl.dsp.focus({workspace=" + quote_lua(selector) + "})");
    if (!reply.starts_with("Invalid dispatcher")) return;
    legacy = true;
  }
  request(control, "/dispatch workspace " + selector);
}

}  // namespace

std::filesystem::path hyprland_instance_path() {
  const std::string_view runtime = g_get_user_runtime_dir();
  const auto *environment = std::getenv("HYPRLAND_INSTANCE_SIGNATURE");
  const std::string_view signature = environment == nullptr ? "" : environment;
  if (runtime.empty() || runtime.front() != '/' || signature.empty() ||
      signature.find_first_not_of(
          "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") !=
          std::string_view::npos)
    return {};
  return std::filesystem::path(runtime) / "hypr" / signature;
}

bool hyprland_matches_compositor(const std::filesystem::path &instance, pid_t compositor_pid) {
  if (instance.empty() || compositor_pid <= 0) return false;
  // A nested compositor can inherit the host's Hyprland signature. Compare
  // socket peers without waiting for IPC or sending a compositor request.
  const auto fd = connect_socket(instance / ".socket2.sock", Clock::now());
  if (!fd) return false;
  ucred credentials{};
  socklen_t size = sizeof(credentials);
  return getsockopt(fd.get(), SOL_SOCKET, SO_PEERCRED, &credentials, &size) == 0 &&
      credentials.pid == compositor_pid;
}

HyprlandProvider::HyprlandProvider(Updated callback, void *user_data)
    : callback_(callback), user_data_(user_data) {}

HyprlandProvider::~HyprlandProvider() {
  if (update_source_ != 0) g_source_remove(update_source_);
  if (worker_.joinable()) {
    worker_.request_stop();
    signal(command_fd_);
    worker_.join();
  }
  if (command_fd_ >= 0) close(command_fd_);
  if (update_fd_ >= 0) close(update_fd_);
}

bool HyprlandProvider::start(const std::filesystem::path &instance) {
  if (instance.empty() || update_source_ != 0 || callback_ == nullptr) return false;
  command_fd_ = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
  update_fd_ = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
  if (command_fd_ < 0 || update_fd_ < 0) return false;

  update_source_ = g_unix_fd_add(update_fd_, G_IO_IN,
      [](int, GIOCondition, gpointer data) -> gboolean {
        try {
          static_cast<HyprlandProvider *>(data)->deliver();
        } catch (...) {
        }
        return G_SOURCE_CONTINUE;
      }, this);
  if (update_source_ == 0) return false;
  try {
    worker_ = std::jthread([this, instance](std::stop_token stop) {
      try {
        run(instance, stop);
      } catch (...) {
        publish({});
      }
    });
  } catch (...) {
    return false;
  }
  return true;
}

bool HyprlandProvider::activate_workspace(const Workspace &workspace) {
  if (!worker_.joinable() || (!workspace.debug && (workspace.id == 0 || workspace.id == -1)) ||
      workspace.name.empty() || workspace.name.size() > 256 ||
      workspace.name.find_first_of("\r\n") != std::string::npos)
    return false;
  {
    std::lock_guard lock(mutex_);
    activation_ = workspace;
  }
  signal(command_fd_);
  return true;
}

void HyprlandProvider::publish(CompositorState state) {
  {
    std::lock_guard lock(mutex_);
    latest_ = std::move(state);
  }
  signal(update_fd_);
}

void HyprlandProvider::deliver() {
  drain_signal(update_fd_);
  std::optional<CompositorState> state;
  {
    std::lock_guard lock(mutex_);
    state.swap(latest_);
  }
  if (state) callback_(user_data_, std::move(*state));
}

void HyprlandProvider::run(const std::filesystem::path &instance,
                           std::stop_token stop) {
  const auto control = instance / ".socket.sock";
  const auto events = instance / ".socket2.sock";
  CompositorState last;
  const auto emit = [&](CompositorState next) {
    if (next == last) return;
    last = next;
    publish(std::move(next));
  };
  while (!stop.stop_requested()) {
    const auto event_socket = connect_socket(events, Clock::now() + 350ms);
    if (event_socket) {
      bool legacy_dispatch = false;
      unsigned refresh = all_parts;
      auto refresh_at = Clock::now();
      // Recheck seat capabilities if the compositor omits device-removal events.
      auto check_devices_at = refresh_at + 15s;
      std::array<std::string, snapshot_requests.size()> snapshots;
      WorkspaceNames default_names;
      const auto publish_snapshot = [&] {
        auto next = parse_hyprland_state(snapshots[0], snapshots[1], snapshots[2],
                                         snapshots[3], default_names);
        if (!next) return false;
        emit(std::move(*next));
        return true;
      };
      std::string unread;
      while (!stop.stop_requested()) {
        const auto now = Clock::now();
        if (now >= check_devices_at) {
          if (refresh == 0) refresh_at = now;
          refresh |= devices_part;
          check_devices_at = now + 15s;
        }
        if (refresh != 0 && now >= refresh_at) {
          const unsigned requested = std::exchange(refresh, 0);
          for (size_t index = 0; index < snapshots.size() && !stop.stop_requested(); ++index) {
            const unsigned part = 1U << index;
            if ((requested & part) == 0) continue;
            auto reply = request(control, snapshot_requests[index]);
            if (reply.empty()) {
              refresh |= part;
              continue;
            }
            snapshots[index] = std::move(reply);
            // The monitor reply already identifies its active workspace. Publish
            // that change before waiting for independent list and title replies.
            if (part == monitors_part && (requested & workspace_switch) != 0)
              (void)publish_snapshot();
          }
          if (stop.stop_requested()) break;
          if ((requested & workspace_rules_part) != 0)
            default_names = parse_hyprland_workspace_names(request(control, "j/workspacerules"));
          if ((requested & devices_part) != 0) check_devices_at = Clock::now() + 15s;
          if (!publish_snapshot()) refresh |= requested;
          if (refresh != 0) {
            refresh |= requested & workspace_switch;
            refresh_at = Clock::now() + 100ms;
          }
        }
        std::array<pollfd, 2> ready{{
            {command_fd_, POLLIN, 0},
            {event_socket.get(), POLLIN, 0},
        }};
        const auto deadline = refresh != 0 ? std::min(refresh_at, check_devices_at) : check_devices_at;
        const auto refresh_wait = std::chrono::ceil<std::chrono::milliseconds>(deadline - Clock::now());
        const int result = poll(ready.data(), ready.size(),
                                static_cast<int>(std::max(refresh_wait, 0ms).count()));
        if (result == 0) continue;
        if (result < 0) {
          if (errno == EINTR) continue;
          break;
        }
        std::optional<Workspace> selected;
        if (ready[0].revents != 0) {
          drain_signal(command_fd_);
          if (stop.stop_requested()) break;
          std::lock_guard lock(mutex_);
          selected.swap(activation_);
        }
        unsigned changed_parts = 0;
        if (selected) {
          dispatch_workspace(control, *selected, legacy_dispatch);
          changed_parts = desktop_parts | workspace_switch;
        }
        // Dispatch can itself queue workspace events. Fold them into the same refresh.
        if ((ready[1].revents != 0 && (ready[1].revents & POLLIN) == 0) ||
            ((selected || (ready[1].revents & POLLIN) != 0) &&
             !consume_events(event_socket.get(), unread, changed_parts)))
          break;
        if ((changed_parts & workspace_switch) != 0)
          refresh_at = Clock::now();
        else if (changed_parts != 0 && refresh == 0)
          refresh_at = Clock::now() + 24ms;
        refresh |= changed_parts;
      }
    }
    if (stop.stop_requested()) break;
    emit({});
    {
      std::lock_guard lock(mutex_);
      activation_.reset();
    }
    pollfd ready{command_fd_, POLLIN, 0};
    poll(&ready, 1, 500);
    if (ready.revents & POLLIN) drain_signal(command_fd_);
  }
}

}  // namespace plainroot::panel
