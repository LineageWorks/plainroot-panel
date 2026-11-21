#ifndef PLAINROOT_PANEL_STATUS_NOTIFIER_WATCHER_HPP
#define PLAINROOT_PANEL_STATUS_NOTIFIER_WATCHER_HPP

#include "dbus_connection.hpp"

#include <array>
#include <list>
#include <memory>
#include <string>

namespace plainroot::panel {

class StatusNotifierWatcher final {
 public:
  StatusNotifierWatcher();
  ~StatusNotifierWatcher();
  void start();

 private:
  struct Alias {
    StatusNotifierWatcher *watcher;
    const char *name;
    std::string owner;
    bool known = false;
    sd_bus_slot *probe = nullptr;
    sd_bus_slot *object = nullptr;
  };
  struct Registration {
    std::string service;
    std::string owner;
    std::string path;
    std::string address;
  };
  struct Pending;

  bool connect();
  void disconnect();
  void clear_bus_state();
  void retry_connection();
  void reconcile_names();
  bool active() const;
  void remove_registrations(const char *name, const char *previous_owner);
  void announce(bool item, bool added, const char *address = nullptr);

  int register_client(sd_bus_message *message, sd_bus_error *error, bool item);
  int add_client(sd_bus_message *message, Registration registration, bool item);
  static int owner_changed(sd_bus_message *message, void *data, sd_bus_error *);
  static int owner_reply(sd_bus_message *message, void *data, sd_bus_error *);
  static int registration_reply(sd_bus_message *message, void *data, sd_bus_error *);

  DbusConnection bus_;
  std::array<Alias, 2> aliases_;
  sd_bus_slot *owner_match_ = nullptr;
  guint retry_source_ = 0;
  std::string unique_name_;
  std::list<Registration> items_;
  std::list<Registration> hosts_;
  std::list<std::unique_ptr<Pending>> pending_;
  bool claim_attempted_ = false;
  bool suspended_ = false;
};

}  // namespace plainroot::panel

#endif
