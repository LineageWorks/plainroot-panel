#include <systemd/sd-bus.h>

#include <poll.h>
#include <unistd.h>

#include <cstdio>
#include <iostream>
#include <limits>
#include <string>

namespace {

constexpr auto kRoot = "/org/freedesktop/UPower";
constexpr auto kFirst = "/org/freedesktop/UPower/devices/DisplayDevice";
constexpr auto kSecond = "/org/freedesktop/UPower/devices/AlternateDevice";
constexpr auto kService = "org.freedesktop.UPower";
constexpr auto kDevice = "org.freedesktop.UPower.Device";

struct Fixture {
  sd_bus *bus = nullptr;
  const char *path = kFirst;
  int on_battery = 1;
  int present = 1;
  double percentage = 72;
  uint32_t state = 2;
};

int get_display(sd_bus_message *message, void *data, sd_bus_error *) {
  return sd_bus_reply_method_return(message, "o", static_cast<Fixture *>(data)->path);
}

int get_root(sd_bus *, const char *, const char *, const char *property,
             sd_bus_message *reply, void *data, sd_bus_error *) {
  const auto &fixture = *static_cast<Fixture *>(data);
  if (std::string_view(property) == "OnBattery")
    return sd_bus_message_append(reply, "b", fixture.on_battery);
  return sd_bus_message_append(reply, "s", "1.0");
}

int get_device(sd_bus *, const char *, const char *, const char *property,
               sd_bus_message *reply, void *data, sd_bus_error *) {
  const auto &fixture = *static_cast<Fixture *>(data);
  const std::string_view key(property);
  if (key == "IsPresent") return sd_bus_message_append(reply, "b", fixture.present);
  if (key == "Percentage") return sd_bus_message_append(reply, "d", fixture.percentage);
  if (key == "State") return sd_bus_message_append(reply, "u", fixture.state);
  return sd_bus_message_append(reply, "s", "system battery");
}

const sd_bus_vtable root_vtable[] = {
    SD_BUS_VTABLE_START(0),
    SD_BUS_METHOD("GetDisplayDevice", "", "o", get_display, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_PROPERTY("OnBattery", "b", get_root, 0, SD_BUS_VTABLE_PROPERTY_EMITS_CHANGE),
    SD_BUS_PROPERTY("DaemonVersion", "s", get_root, 0, SD_BUS_VTABLE_PROPERTY_CONST),
    SD_BUS_SIGNAL("DeviceAdded", "o", 0),
    SD_BUS_SIGNAL("DeviceRemoved", "o", 0),
    SD_BUS_VTABLE_END,
};

const sd_bus_vtable device_vtable[] = {
    SD_BUS_VTABLE_START(0),
    SD_BUS_PROPERTY("IsPresent", "b", get_device, 0, SD_BUS_VTABLE_PROPERTY_EMITS_CHANGE),
    SD_BUS_PROPERTY("Percentage", "d", get_device, 0, SD_BUS_VTABLE_PROPERTY_EMITS_CHANGE),
    SD_BUS_PROPERTY("State", "u", get_device, 0, SD_BUS_VTABLE_PROPERTY_EMITS_CHANGE),
    SD_BUS_PROPERTY("Model", "s", get_device, 0, SD_BUS_VTABLE_PROPERTY_CONST),
    SD_BUS_VTABLE_END,
};

bool command(Fixture &fixture, std::string_view value) {
  if (value == "charge") {
    fixture.on_battery = 0;
    fixture.percentage = 81;
    fixture.state = 1;
  } else if (value == "unknown") {
    fixture.percentage = std::numeric_limits<double>::quiet_NaN();
    fixture.state = 0;
  } else if (value == "paused") {
    fixture.percentage = 80;
    fixture.state = 5;
  } else if (value == "empty") {
    fixture.on_battery = 1;
    fixture.percentage = 0;
    fixture.state = 3;
  } else if (value == "remove") {
    fixture.present = 0;
    fixture.on_battery = 0;
    const auto previous = fixture.path;
    fixture.path = kSecond;
    sd_bus_emit_signal(fixture.bus, kRoot, kService, "DeviceRemoved", "o", previous);
    sd_bus_emit_signal(fixture.bus, kRoot, kService, "DeviceAdded", "o", fixture.path);
    return true;
  } else {
    return false;
  }
  sd_bus_emit_properties_changed(fixture.bus, kRoot, kService, "OnBattery", nullptr);
  sd_bus_emit_properties_changed(fixture.bus, fixture.path, kDevice,
                                 "IsPresent", "State", "Percentage", nullptr);
  return true;
}

}  // namespace

int main() {
  Fixture fixture;
  if (sd_bus_open_user(&fixture.bus) < 0 ||
      sd_bus_add_object_vtable(fixture.bus, nullptr, kRoot, kService, root_vtable,
                               &fixture) < 0 ||
      sd_bus_add_object_vtable(fixture.bus, nullptr, kFirst, kDevice, device_vtable,
                               &fixture) < 0 ||
      sd_bus_add_object_vtable(fixture.bus, nullptr, kSecond, kDevice, device_vtable,
                               &fixture) < 0 ||
      sd_bus_request_name(fixture.bus, kService, 0) < 0)
    return 1;
  std::cout << "ready\n" << std::flush;
  while (true) {
    int status = 0;
    while ((status = sd_bus_process(fixture.bus, nullptr)) > 0) {}
    if (status < 0) break;
    pollfd ready[2] = {
        {sd_bus_get_fd(fixture.bus), static_cast<short>(sd_bus_get_events(fixture.bus)), 0},
        {STDIN_FILENO, POLLIN, 0},
    };
    poll(ready, 2, 250);
    if (ready[1].revents != 0) {
      std::string line;
      if (!std::getline(std::cin, line) || !command(fixture, line)) break;
    }
  }
  sd_bus_flush_close_unref(fixture.bus);
}
