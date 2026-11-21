#include <systemd/sd-bus.h>

#include <cstdio>
#include <memory>

namespace {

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

}  // namespace

int main() {
  sd_bus *raw = nullptr;
  if (sd_bus_open_user(&raw) < 0) return 1;
  std::unique_ptr<sd_bus, decltype(&sd_bus_flush_close_unref)> bus(raw, sd_bus_flush_close_unref);
  if (sd_bus_add_object_vtable(bus.get(), nullptr, "/org/freedesktop/login1",
                               "org.freedesktop.login1.Manager", methods, nullptr) < 0 ||
      sd_bus_request_name(bus.get(), "org.freedesktop.login1", 0) < 0)
    return 1;
  std::puts("ready");
  std::fflush(stdout);
  while (true) {
    const auto result = sd_bus_process(bus.get(), nullptr);
    if (result < 0 || (result == 0 && sd_bus_wait(bus.get(), UINT64_MAX) < 0)) return 1;
  }
}
