#include "dbus_connection.hpp"

#include <cstdio>

namespace {

int poll_result = -1;

int observe_poll(GPollFD *descriptors, guint count, gint timeout) {
  poll_result = g_poll(descriptors, count, timeout);
  return poll_result;
}

int get_id_reply(sd_bus_message *message, void *data, sd_bus_error *) {
  auto &received = *static_cast<bool *>(data);
  const char *id = nullptr;
  received = sd_bus_message_read(message, "s", &id) > 0 && id != nullptr && *id != '\0';
  return 1;
}

}  // namespace

int main() {
  using plainroot::panel::DbusConnection;
  DbusConnection connection;
  if (!connection.open(DbusConnection::Bus::session, nullptr, nullptr)) return 1;

  auto *context = g_main_context_default();
  g_main_context_set_poll_func(context, observe_poll);

  bool received = false;
  if (sd_bus_call_method_async(connection.get(), nullptr, "org.freedesktop.DBus",
          "/org/freedesktop/DBus", "org.freedesktop.DBus", "GetId", get_id_reply,
          &received, "") < 0)
    return 1;
  while (!received) g_main_context_iteration(context, TRUE);

  for (unsigned attempt = 0; attempt < 16; ++attempt)
    g_main_context_iteration(context, FALSE);
  poll_result = -1;
  g_main_context_iteration(context, FALSE);
  if (poll_result != 0) {
    std::fprintf(stderr, "Idle D-Bus iteration reported %d ready poll descriptors\n", poll_result);
    return 1;
  }

  received = false;
  if (sd_bus_call_method_async(connection.get(), nullptr, "org.freedesktop.DBus",
          "/org/freedesktop/DBus", "org.freedesktop.DBus", "GetId", get_id_reply,
          &received, "") < 0)
    return 1;
  while (!received) g_main_context_iteration(context, TRUE);
  return 0;
}
