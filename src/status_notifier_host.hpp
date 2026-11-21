#ifndef PLAINROOT_PANEL_STATUS_NOTIFIER_HOST_HPP
#define PLAINROOT_PANEL_STATUS_NOTIFIER_HOST_HPP

#include "dbus_connection.hpp"
#include "tray_menu.hpp"

#include <array>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace plainroot::panel {

struct TrayIcon {
  uint32_t width = 0;
  uint32_t height = 0;
  std::vector<uint8_t> rgba;
  bool operator==(const TrayIcon &) const = default;
};

struct TrayItem {
  std::string address;
  std::string title;
  std::string icon_name;
  std::string icon_theme_path;
  std::string menu_path;
  std::shared_ptr<const TrayIcon> icon;
  bool menu_only = false;
  bool resolved_icon_name = false;
  bool operator==(const TrayItem &) const = default;
};

class StatusNotifierHost final {
 public:
  using Updated = void (*)(void *, const std::vector<TrayItem> &);

  StatusNotifierHost(Updated callback, void *data);
  ~StatusNotifierHost();
  void start();
  void stop();
  void activate(const std::string &address, int32_t x, int32_t y,
                bool context_menu = false);
  bool open_menu(const std::string &address, TrayMenu &menu, TrayMenu::Updated updated);
  void activate_menu_item(const std::string &address, const TrayMenuEndpoint &endpoint,
                          int32_t id);

 private:
  struct Item;
  struct Watcher {
    StatusNotifierHost *host;
    const char *name;
    const char *item_interface;
    std::string host_name;
    std::string owner;
    sd_bus_slot *query = nullptr;
    bool known = false;
  };

  bool connect();
  void clear();
  void retry_connection();
  void select_watcher();
  void request_items();
  void reconcile_items(std::vector<std::string> addresses);
  void publish();
  std::optional<TrayMenuEndpoint> menu_endpoint(const std::string &address) const;

  static int host_name_acquired(sd_bus_message *, void *, sd_bus_error *);
  static int owner_reply(sd_bus_message *, void *, sd_bus_error *);
  static int owner_changed(sd_bus_message *, void *, sd_bus_error *);
  static int watcher_changed(sd_bus_message *, void *, sd_bus_error *);
  static int items_reply(sd_bus_message *, void *, sd_bus_error *);

  DbusConnection bus_;
  std::array<Watcher, 2> watchers_;
  std::map<std::string, std::unique_ptr<Item>> items_;
  std::vector<std::string> order_;
  std::vector<TrayItem> published_;
  Updated callback_;
  void *data_;
  Watcher *active_ = nullptr;
  std::string active_owner_;
  sd_bus_slot *owner_match_ = nullptr;
  sd_bus_slot *watcher_match_ = nullptr;
  sd_bus_slot *list_request_ = nullptr;
  sd_bus_slot *host_name_request_ = nullptr;
  bool list_dirty_ = false;
  unsigned retry_source_ = 0;
};

}  // namespace plainroot::panel

#endif
