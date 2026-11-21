#ifndef PLAINROOT_PANEL_CONTROL_HPP
#define PLAINROOT_PANEL_CONTROL_HPP

#include "dbus_connection.hpp"

#include <string_view>

namespace plainroot::panel {

class PanelControl final {
 public:
  using Focus = int (*)(void *data, std::string_view output);

  ~PanelControl();
  bool start(Focus focus, void *data);

 private:
  static int handle_focus(sd_bus_message *, void *, sd_bus_error *);
  void stop();

  DbusConnection connection_;
  sd_bus_slot *slot_ = nullptr;
  Focus focus_ = nullptr;
  void *data_ = nullptr;
};

int request_panel_focus(const char *output);

}  // namespace plainroot::panel

#endif
