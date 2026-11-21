#include "session_actions.hpp"

#include "hyprland_provider.hpp"
#include "session_menu.hpp"

#include <systemd/sd-login.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <memory>

namespace plainroot::panel {
namespace {

constexpr char manager[] = "org.freedesktop.login1.Manager";
constexpr char service[] = "org.freedesktop.login1";
constexpr char manager_path[] = "/org/freedesktop/login1";

void spawn(char **arguments, char **environment = nullptr) {
  GError *error = nullptr;
  if (!g_spawn_async(nullptr, arguments, environment, G_SPAWN_SEARCH_PATH,
                     nullptr, nullptr, nullptr, &error)) {
    std::fprintf(stderr, "plainroot-panel: %s: %s\n", arguments[0], error->message);
    g_error_free(error);
  }
}

const char *application_program(SessionAction action) {
  switch (action) {
    case SessionAction::appearance: return "plainroot-appearance";
    case SessionAction::system_monitor: return "plainroot-system-monitor";
    case SessionAction::about: return "plainroot-about";
    default: return nullptr;
  }
}

void launch_application(const char *name) {
  std::unique_ptr<char, decltype(&g_free)> installed(
      g_find_program_in_path(name), g_free);
  // The workspace also runs the panel directly from build/plainroot-panel/.
  std::error_code error;
  const auto executable = std::filesystem::read_symlink("/proc/self/exe", error);
  const auto panel_directory = executable.parent_path();
  const auto sibling = panel_directory.parent_path() / name / name;
  const bool use_workspace = !installed && !error && access(sibling.c_str(), X_OK) == 0;
  auto program = installed ? std::string(installed.get())
      : use_workspace ? sibling.string() : name;
  const auto *locale_directory = g_getenv("PLAINROOT_I18N_LOCALE_DIR");
  using Environment = std::unique_ptr<char *, decltype(&g_strfreev)>;
  Environment environment(nullptr, g_strfreev);
  if (use_workspace) {
    const auto catalogs = sibling.parent_path() / "po";
    environment.reset(g_environ_setenv(g_get_environ(), "PLAINROOT_I18N_LOCALE_DIR",
                                       catalogs.c_str(), TRUE));
  } else if (!error && locale_directory && (panel_directory / "po") == locale_directory) {
    environment.reset(g_environ_unsetenv(g_get_environ(), "PLAINROOT_I18N_LOCALE_DIR"));
  }
  char *arguments[]{program.data(), nullptr};
  spawn(arguments, environment.get());
}

int logind_reply(sd_bus_message *message, void *, sd_bus_error *) {
  if (const auto *error = sd_bus_message_get_error(message))
    std::fprintf(stderr, "plainroot-panel: logind: %s\n", error->message);
  return 0;
}

}  // namespace

void SessionActions::run(SessionAction action, pid_t compositor_pid) {
  if (const auto *program = application_program(action)) {
    launch_application(program);
    return;
  }
  if (action == SessionAction::lock) {
    char locker[] = "hyprlock";
    char *arguments[]{locker, nullptr};
    spawn(arguments);
    return;
  }

  char *session_id = nullptr;
  if (action == SessionAction::logout) {
    const auto instance = hyprland_instance_path();
    if (hyprland_matches_compositor(instance, compositor_pid)) {
      auto signature = instance.filename().string();
      char ctl[] = "hyprctl";
      char match[] = "--instance";
      char eval[] = "eval";
      char quit[] = "hl.dispatch(hl.dsp.exit())";
      char *arguments[]{ctl, match, signature.data(), eval, quit, nullptr};
      spawn(arguments);
      return;
    }
    if (compositor_pid <= 0 || sd_pid_get_session(compositor_pid, &session_id) < 0) {
      std::fprintf(stderr, "plainroot-panel: no login session for the current compositor\n");
      return;
    }
  }
  std::unique_ptr<char, decltype(&std::free)> session(session_id, std::free);
  if (bus_.get() == nullptr && !bus_.open(DbusConnection::Bus::system, nullptr, nullptr)) {
    std::fprintf(stderr, "plainroot-panel: unable to connect to logind\n");
    return;
  }
  const int result = action == SessionAction::logout
      ? sd_bus_call_method_async(bus_.get(), nullptr, service, manager_path, manager,
                                 "TerminateSession", logind_reply, nullptr, "s", session.get())
      : sd_bus_call_method_async(bus_.get(), nullptr, service, manager_path, manager,
                                 action == SessionAction::restart ? "Reboot" : "PowerOff",
                                 logind_reply, nullptr, "b", 1);
  if (result < 0)
    std::fprintf(stderr, "plainroot-panel: unable to request session action: %s\n",
                 g_strerror(-result));
}

}  // namespace plainroot::panel
