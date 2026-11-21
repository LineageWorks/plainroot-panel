#ifndef PLAINROOT_PANEL_UPOWER_PROVIDER_HPP
#define PLAINROOT_PANEL_UPOWER_PROVIDER_HPP

#include "dbus_connection.hpp"
#include "power_state.hpp"

#include <array>
#include <cstdint>
#include <string>

namespace plainroot::panel {

class UPowerProvider final {
 public:
  using Updated = void (*)(void *user_data, PowerState state);

  UPowerProvider(Updated callback, void *user_data);
  ~UPowerProvider();
  void start();

 private:
  struct Sample {
    std::optional<bool> on_battery;
    std::optional<bool> present;
    std::optional<double> percentage;
    uint32_t state = 0;
  };

  bool connect();
  void disconnect();
  void retry_connection();
  void schedule_refresh();
  void begin_refresh();
  void clear_request();
  void finish_refresh(bool success);
  void publish(PowerState state);

  static int owner_changed(sd_bus_message *message, void *data, sd_bus_error *);
  static int properties_changed(sd_bus_message *message, void *data, sd_bus_error *);
  static int device_changed(sd_bus_message *, void *data, sd_bus_error *);
  static int display_reply(sd_bus_message *message, void *data, sd_bus_error *);
  static int properties_reply(sd_bus_message *message, void *data, sd_bus_error *);

  Updated callback_;
  void *user_data_;
  DbusConnection bus_;
  std::array<sd_bus_slot *, 4> matches_{};
  sd_bus_slot *request_ = nullptr;
  guint refresh_source_ = 0;
  guint retry_source_ = 0;
  std::string device_path_;
  bool dirty_ = false;
  bool reading_root_ = false;
  PowerState published_;
  Sample sample_;
};

}  // namespace plainroot::panel

#endif
