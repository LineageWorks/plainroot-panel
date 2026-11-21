#include <systemd/sd-bus.h>

#include <cstdio>
#include <iostream>
#include <string>
#include <string_view>

namespace {

constexpr auto kKde = "org.kde.StatusNotifierWatcher";
constexpr auto kFreedesktop = "org.freedesktop.StatusNotifierWatcher";
constexpr auto kWatcherPath = "/StatusNotifierWatcher";
constexpr auto kItem = "org.plainroot.Panel.MockItem";
constexpr auto kHost = "org.kde.StatusNotifierHost-Probe";

bool register_client(sd_bus *bus, const char *watcher, const char *method,
                     const char *argument) {
  sd_bus_error error = SD_BUS_ERROR_NULL;
  const auto result = sd_bus_call_method(bus, watcher, kWatcherPath, watcher,
                                        method, &error, nullptr, "s", argument);
  if (result < 0)
    std::fprintf(stderr, "%s: %s\n", method,
                 error.message == nullptr ? "unknown error" : error.message);
  sd_bus_error_free(&error);
  return result >= 0;
}

}  // namespace

int main(int argc, char **argv) {
  if (argc != 2) return 2;
  const std::string_view mode(argv[1]);
  sd_bus *bus = nullptr;
  if (sd_bus_open_user(&bus) < 0) return 1;
  if (mode == "external") {
    if (sd_bus_request_name(bus, kKde, 0) < 0) return 1;
  } else if (mode == "item") {
    if (sd_bus_request_name(bus, kItem, 0) < 0 ||
        !register_client(bus, kKde, "RegisterStatusNotifierItem", "/CustomItem") ||
        !register_client(bus, kKde, "RegisterStatusNotifierItem", "/CustomItem") ||
        !register_client(bus, kFreedesktop, "RegisterStatusNotifierItem", kItem))
      return 1;
  } else if (mode == "host") {
    if (sd_bus_request_name(bus, kHost, 0) < 0 ||
        !register_client(bus, kKde, "RegisterStatusNotifierHost", kHost))
      return 1;
  } else {
    return 2;
  }

  const char *owner = nullptr;
  if (sd_bus_get_unique_name(bus, &owner) < 0) return 1;
  std::cout << owner << '\n' << std::flush;
  std::string command;
  while (std::getline(std::cin, command)) {
    if (mode != "item" || command != "release" ||
        sd_bus_release_name(bus, kItem) < 0)
      return 1;
  }
  sd_bus_flush_close_unref(bus);
}
