#include <systemd/sd-bus.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <iostream>
#include <poll.h>
#include <string>
#include <string_view>
#include <unistd.h>

namespace {

constexpr auto kService = "org.plainroot.Panel.TrayFixture";
constexpr auto kPath = "/FixtureItem";

struct Item {
  const char *interface;
  std::string status = "Active";
  std::string icon_name;
  std::array<unsigned char, 4> argb{255, 241, 36, 67};
  bool menu_only = false;
};

int get_property(sd_bus *, const char *, const char *, const char *property,
                 sd_bus_message *reply, void *data, sd_bus_error *) {
  const auto &item = *static_cast<Item *>(data);
  const std::string_view name(property);
  if (name == "Title") return sd_bus_message_append(reply, "s", "Fixture");
  if (name == "Status") return sd_bus_message_append(reply, "s", item.status.c_str());
  if (name == "ItemIsMenu") return sd_bus_message_append(reply, "b", item.menu_only);
  if (name == "IconName") return sd_bus_message_append(reply, "s", item.icon_name.c_str());
  if (name != "IconPixmap") return -EINVAL;

  int result = sd_bus_message_open_container(reply, 'a', "(iiay)");
  if (result < 0) return result;
  if (item.icon_name.empty()) {
    // Advertise an invalid candidate before the rectangular valid image.
    if ((result = sd_bus_message_open_container(reply, 'r', "iiay")) < 0 ||
        (result = sd_bus_message_append(reply, "ii", 32, 32)) < 0 ||
        (result = sd_bus_message_append_array(reply, 'y', item.argb.data(), 4)) < 0 ||
        (result = sd_bus_message_close_container(reply)) < 0)
      return result;
    std::array<unsigned char, 32 * 16 * 4> pixels;
    for (size_t offset = 0; offset < pixels.size(); offset += 4)
      std::copy(item.argb.begin(), item.argb.end(), pixels.begin() + offset);
    if ((result = sd_bus_message_open_container(reply, 'r', "iiay")) < 0 ||
        (result = sd_bus_message_append(reply, "ii", 32, 16)) < 0 ||
        (result = sd_bus_message_append_array(reply, 'y', pixels.data(), pixels.size())) < 0 ||
        (result = sd_bus_message_close_container(reply)) < 0)
      return result;
  }
  return sd_bus_message_close_container(reply);
}

int activate(sd_bus_message *message, void *, sd_bus_error *) {
  int32_t x, y;
  if (sd_bus_message_read(message, "ii", &x, &y) <= 0) return -EINVAL;
  std::cout << sd_bus_message_get_member(message) << ' ' << x << ' ' << y << std::endl;
  return sd_bus_reply_method_return(message, "");
}

const sd_bus_vtable kItem[] = {
    SD_BUS_VTABLE_START(0),
    SD_BUS_PROPERTY("Title", "s", get_property, 0, SD_BUS_VTABLE_PROPERTY_CONST),
    SD_BUS_PROPERTY("Status", "s", get_property, 0, SD_BUS_VTABLE_PROPERTY_EMITS_CHANGE),
    SD_BUS_PROPERTY("IconName", "s", get_property, 0, SD_BUS_VTABLE_PROPERTY_EMITS_CHANGE),
    SD_BUS_PROPERTY("IconPixmap", "a(iiay)", get_property, 0, SD_BUS_VTABLE_PROPERTY_EMITS_CHANGE),
    SD_BUS_PROPERTY("ItemIsMenu", "b", get_property, 0, SD_BUS_VTABLE_PROPERTY_EMITS_CHANGE),
    SD_BUS_SIGNAL("NewIcon", "", 0),
    SD_BUS_SIGNAL("NewStatus", "s", 0),
    SD_BUS_METHOD("Activate", "ii", "", activate, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_METHOD("ContextMenu", "ii", "", activate, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_VTABLE_END,
};

}  // namespace

int main(int argc, char **argv) {
  if (argc < 2 || argc > 3) return 2;
  const std::string_view mode(argv[1]);
  auto *interface = mode == "freedesktop" ? "org.freedesktop.StatusNotifierItem"
                                        : "org.kde.StatusNotifierItem";
  Item item{interface, "Active", argc == 3 ? argv[2] : ""};
  const auto service = std::string(kService) + std::to_string(getpid());
  sd_bus *bus = nullptr;
  if (sd_bus_open_user(&bus) < 0 ||
      sd_bus_add_object_vtable(bus, nullptr, kPath, item.interface, kItem, &item) < 0 ||
      sd_bus_request_name(bus, service.c_str(), 0) < 0)
    return 1;

  constexpr auto watcher = "org.kde.StatusNotifierWatcher";
  const auto register_item = [&] {
    return sd_bus_call_method(bus, watcher, "/StatusNotifierWatcher", watcher,
        "RegisterStatusNotifierItem", nullptr, nullptr, "s", kPath) >= 0;
  };
  if (!register_item()) return 1;
  std::cout << "ready" << std::endl;
  while (true) {
    int pending;
    while ((pending = sd_bus_process(bus, nullptr)) > 0) {}
    if (pending < 0) return 1;
    pollfd descriptors[2] = {
        {sd_bus_get_fd(bus), static_cast<short>(sd_bus_get_events(bus)), 0},
        {0, POLLIN, 0},
    };
    if (poll(descriptors, 2, 500) < 0) return 1;
    if (descriptors[1].revents == 0) continue;

    std::string command;
    if (!std::getline(std::cin, command)) break;
    if (command == "blue") {
      item.argb = {192, 27, 81, 227};
      sd_bus_emit_signal(bus, kPath, item.interface, "NewIcon", "");
    } else if (command == "passive" || command == "active") {
      item.status = command == "passive" ? "Passive" : "Active";
      sd_bus_emit_signal(bus, kPath, item.interface, "NewStatus", "s",
                         item.status.c_str());
    } else if (command == "menu") {
      item.menu_only = true;
      sd_bus_emit_properties_changed(bus, kPath, item.interface,
                                     "ItemIsMenu", nullptr);
    } else if (command == "register") {
      if (!register_item()) return 1;
    } else {
      return 2;
    }
    std::cout << "updated" << std::endl;
  }
  sd_bus_flush_close_unref(bus);
}
