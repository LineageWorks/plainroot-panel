#ifndef PLAINROOT_PANEL_DBUS_CONNECTION_HPP
#define PLAINROOT_PANEL_DBUS_CONNECTION_HPP

#include <glib.h>
#include <systemd/sd-bus.h>

namespace plainroot::panel {

// An sd-bus connection driven by the same GLib main context as Toolkit.
class DbusConnection final {
 public:
  enum class Bus { system, session };
  using Disconnected = void (*)(void *data);

  DbusConnection() = default;
  DbusConnection(const DbusConnection &) = delete;
  DbusConnection &operator=(const DbusConnection &) = delete;
  ~DbusConnection();

  bool open(Bus bus, Disconnected disconnected, void *data);
  void close();
  sd_bus *get() const { return bus_; }

 private:
  sd_bus *bus_ = nullptr;
  GSource *source_ = nullptr;
  Disconnected disconnected_ = nullptr;
  void *data_ = nullptr;
};

}  // namespace plainroot::panel

#endif
