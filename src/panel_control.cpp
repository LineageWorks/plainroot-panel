#include "panel_control.hpp"

#include <cerrno>
#include <memory>

namespace plainroot::panel {
namespace {

constexpr auto kService = "org.plainroot.Panel1";
constexpr auto kPath = "/org/plainroot/Panel1";
constexpr auto kFocus = "Focus";

}  // namespace

PanelControl::~PanelControl() { stop(); }

bool PanelControl::start(Focus focus, void *data) {
  static const sd_bus_vtable vtable[]{
      SD_BUS_VTABLE_START(0),
      SD_BUS_METHOD(kFocus, "s", "", handle_focus, SD_BUS_VTABLE_UNPRIVILEGED),
      SD_BUS_VTABLE_END,
  };
  focus_ = focus;
  data_ = data;
  if (connection_.open(DbusConnection::Bus::session, [](void *data) {
        static_cast<PanelControl *>(data)->stop();
      }, this) &&
      sd_bus_add_object_vtable(connection_.get(), &slot_, kPath, kService,
                               vtable, this) >= 0 &&
      sd_bus_request_name(connection_.get(), kService, 0) > 0)
    return true;
  stop();
  return false;
}

void PanelControl::stop() {
  slot_ = sd_bus_slot_unref(slot_);
  connection_.close();
}

int PanelControl::handle_focus(sd_bus_message *message, void *data,
                               sd_bus_error *error) {
  auto &control = *static_cast<PanelControl *>(data);
  const char *output = nullptr;
  const int read = sd_bus_message_read(message, "s", &output);
  if (read < 0) return read;
  if (read == 0) return sd_bus_error_set_errno(error, EINVAL);
  try {
    const int result = control.focus_(control.data_, output);
    if (result < 0) return sd_bus_error_set_errno(error, -result);
    return sd_bus_reply_method_return(message, "");
  } catch (...) {
    return sd_bus_error_set_errno(error, EIO);
  }
}

int request_panel_focus(const char *output) {
  sd_bus *raw = nullptr;
  int result = sd_bus_open_user(&raw);
  const std::unique_ptr<sd_bus, decltype(&sd_bus_close_unref)> bus(raw, sd_bus_close_unref);
  if (result < 0) return result;
  if ((result = sd_bus_set_method_call_timeout(bus.get(), 2'000'000)) < 0)
    return result;
  return sd_bus_call_method(bus.get(), kService, kPath, kService, kFocus,
                            nullptr, nullptr, "s", output);
}

}  // namespace plainroot::panel
