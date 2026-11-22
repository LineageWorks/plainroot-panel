#include <systemd/sd-bus.h>

#include <cstdio>
#include <memory>

namespace {

struct Widgets {
  int visible = 1;
  int editing = 0;
};

int power_request(sd_bus_message *message, void *, sd_bus_error *) {
  int interactive = 0;
  if (sd_bus_message_read(message, "b", &interactive) < 0 || !interactive)
    return sd_bus_reply_method_errorf(message, SD_BUS_ERROR_INVALID_ARGS,
                                      "Expected interactive authorization");
  std::puts(sd_bus_message_get_member(message));
  std::fflush(stdout);
  return sd_bus_reply_method_return(message, "");
}

const sd_bus_vtable methods[] = {
    SD_BUS_VTABLE_START(0),
    SD_BUS_METHOD("Reboot", "b", "", power_request, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_METHOD("PowerOff", "b", "", power_request, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_VTABLE_END,
};

template <int Widgets::*field>
int get_widget_state(sd_bus_message *message, void *data, sd_bus_error *) {
  return sd_bus_reply_method_return(message, "b", static_cast<Widgets *>(data)->*field);
}

template <int Widgets::*field>
int set_widget_state(sd_bus_message *message, void *data, sd_bus_error *error) {
  int enabled = 0;
  const int result = sd_bus_message_read(message, "b", &enabled);
  if (result < 0) return result;
  auto &widgets = *static_cast<Widgets *>(data);
  if constexpr (field == &Widgets::editing) {
    if (enabled && !widgets.visible)
      return sd_bus_error_setf(error, SD_BUS_ERROR_FAILED, "Widgets are hidden");
  } else if (!enabled) {
    widgets.editing = 0;
  }
  widgets.*field = enabled;
  std::printf("widgets %s %d\n", sd_bus_message_get_member(message), enabled);
  std::fflush(stdout);
  return sd_bus_reply_method_return(message, "");
}

int get_widget_types(sd_bus_message *message, void *, sd_bus_error *) {
  return sd_bus_reply_method_return(message, "u", 7u);
}

int add_widget(sd_bus_message *message, void *data, sd_bus_error *) {
  uint32_t widget = 0;
  const char *output = nullptr;
  const auto result = sd_bus_message_read(message, "us", &widget, &output);
  if (result < 0) return result;
  auto &widgets = *static_cast<Widgets *>(data);
  widgets.visible = widgets.editing = 1;
  std::printf("widgets AddWidget %u %s\n", widget, output);
  std::fflush(stdout);
  return sd_bus_reply_method_return(message, "");
}

const sd_bus_vtable widget_methods[] = {
    SD_BUS_VTABLE_START(0),
    SD_BUS_METHOD("GetWidgetsEnabled", "", "b", get_widget_state<&Widgets::visible>, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_METHOD("SetWidgetsEnabled", "b", "", set_widget_state<&Widgets::visible>, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_METHOD("GetEditMode", "", "b", get_widget_state<&Widgets::editing>, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_METHOD("SetEditMode", "b", "", set_widget_state<&Widgets::editing>, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_METHOD("GetWidgetTypes", "", "u", get_widget_types, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_METHOD("AddWidget", "us", "", add_widget, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_VTABLE_END,
};

}  // namespace

int main() {
  sd_bus *raw = nullptr;
  if (sd_bus_open_user(&raw) < 0) return 1;
  std::unique_ptr<sd_bus, decltype(&sd_bus_flush_close_unref)> bus(raw, sd_bus_flush_close_unref);
  Widgets widgets;
  if (sd_bus_add_object_vtable(bus.get(), nullptr, "/org/freedesktop/login1",
                               "org.freedesktop.login1.Manager", methods, nullptr) < 0 ||
      sd_bus_request_name(bus.get(), "org.freedesktop.login1", 0) < 0 ||
      sd_bus_add_object_vtable(bus.get(), nullptr, "/org/plainroot/Plugins",
                               "org.plainroot.Plugins1", widget_methods, &widgets) < 0 ||
      sd_bus_request_name(bus.get(), "org.plainroot.Plugins", 0) < 0)
    return 1;
  std::puts("ready");
  std::fflush(stdout);
  while (true) {
    const auto result = sd_bus_process(bus.get(), nullptr);
    if (result < 0 || (result == 0 && sd_bus_wait(bus.get(), UINT64_MAX) < 0)) return 1;
  }
}
