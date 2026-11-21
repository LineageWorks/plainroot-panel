#ifndef PLAINROOT_PANEL_TRAY_MENU_HPP
#define PLAINROOT_PANEL_TRAY_MENU_HPP

#include <systemd/sd-bus.h>

#include <functional>
#include <string>
#include <vector>

namespace plainroot::panel {

struct TrayMenuEndpoint {
  std::string owner;
  std::string path;
  bool operator==(const TrayMenuEndpoint &) const = default;
};

struct TrayMenuItem {
  enum class Toggle { none, check, radio };
  int32_t id = 0;
  std::string label;
  Toggle toggle = Toggle::none;
  bool checked = false;
  bool separator = false;
  bool enabled = true;
  bool submenu = false;
};

class TrayMenu final {
 public:
  using Updated = std::function<void(bool, std::vector<TrayMenuItem>)>;

  ~TrayMenu();
  bool open(sd_bus *bus, TrayMenuEndpoint endpoint, Updated updated);
  void show(int32_t parent);
  void close();
  const TrayMenuEndpoint &endpoint() const { return endpoint_; }

  static void activate(sd_bus *bus, const TrayMenuEndpoint &endpoint,
                       int32_t item);

 private:
  void request(bool about_to_show);
  void received(sd_bus_message *message);
  void changed();

  sd_bus *bus_ = nullptr;
  TrayMenuEndpoint endpoint_;
  sd_bus_slot *reply_ = nullptr;
  sd_bus_slot *signals_ = nullptr;
  Updated updated_;
  int32_t parent_ = 0;
  bool about_to_show_ = false;
  bool dirty_ = false;
};

}  // namespace plainroot::panel

#endif
