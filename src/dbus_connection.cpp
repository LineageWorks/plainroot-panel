#include "dbus_connection.hpp"

#include <poll.h>

#include <algorithm>
#include <cerrno>
#include <cstdint>

namespace plainroot::panel {
namespace {

struct BusSource {
  GSource source;
  sd_bus *bus;
  gpointer fd_tag;
  uint64_t deadline;
  unsigned registered_events;
};

gboolean prepare(GSource *source, gint *timeout) {
  auto &watch = *reinterpret_cast<BusSource *>(source);
  *timeout = -1;
  const int events = sd_bus_get_events(watch.bus);
  if (events < 0 || sd_bus_get_timeout(watch.bus, &watch.deadline) < 0)
    return TRUE;
  unsigned flags = G_IO_ERR | G_IO_HUP | G_IO_NVAL;
  if ((events & POLLIN) != 0) flags |= G_IO_IN;
  if ((events & POLLOUT) != 0) flags |= G_IO_OUT;
  if ((events & POLLPRI) != 0) flags |= G_IO_PRI;
  if (flags != watch.registered_events) {
    // GLib signals its wake descriptor whenever the poll registration changes.
    g_source_modify_unix_fd(source, watch.fd_tag, static_cast<GIOCondition>(flags));
    watch.registered_events = flags;
  }
  if (watch.deadline == UINT64_MAX) return FALSE;

  const auto now = static_cast<uint64_t>(g_get_monotonic_time());
  if (watch.deadline <= now) return TRUE;
  const auto remaining = watch.deadline - now;
  *timeout = static_cast<gint>(
      std::min<uint64_t>(remaining / 1000 + (remaining % 1000 != 0), G_MAXINT));
  return FALSE;
}

gboolean check(GSource *source) {
  const auto &watch = *reinterpret_cast<BusSource *>(source);
  return g_source_query_unix_fd(source, watch.fd_tag) != 0 ||
         watch.deadline <= static_cast<uint64_t>(g_get_monotonic_time());
}

gboolean dispatch(GSource *, GSourceFunc callback, gpointer data) {
  return callback(data);
}

GSourceFuncs bus_functions = {prepare, check, dispatch, nullptr, nullptr, nullptr};

}  // namespace

DbusConnection::~DbusConnection() {
  close();
}

bool DbusConnection::open(Bus bus, Disconnected disconnected, void *data) {
  close();
  const int result = bus == Bus::system ? sd_bus_open_system(&bus_)
                                        : sd_bus_open_user(&bus_);
  if (result < 0) return false;
  const int fd = sd_bus_get_fd(bus_);
  if (fd < 0) {
    close();
    return false;
  }

  disconnected_ = disconnected;
  data_ = data;
  source_ = g_source_new(&bus_functions, sizeof(BusSource));
  auto &watch = *reinterpret_cast<BusSource *>(source_);
  watch.bus = bus_;
  watch.deadline = UINT64_MAX;
  watch.registered_events = G_IO_IN;
  watch.fd_tag = g_source_add_unix_fd(source_, fd, G_IO_IN);
  g_source_set_callback(source_, [](gpointer data) -> gboolean {
    auto &connection = *static_cast<DbusConnection *>(data);
    int result = 0;
    for (unsigned count = 0; count < 32; ++count) {
      result = sd_bus_process(connection.bus_, nullptr);
      if (result <= 0 && result != -EINTR) break;
    }
    if (result >= 0 || result == -EINTR) return G_SOURCE_CONTINUE;

    const auto notify = connection.disconnected_;
    auto *user_data = connection.data_;
    connection.close();
    if (notify != nullptr) notify(user_data);
    return G_SOURCE_REMOVE;
  }, this, nullptr);
  if (g_source_attach(source_, nullptr) != 0) return true;
  close();
  return false;
}

void DbusConnection::close() {
  if (source_ != nullptr) {
    g_source_destroy(source_);
    g_source_unref(source_);
    source_ = nullptr;
  }
  bus_ = sd_bus_close_unref(bus_);
}

}  // namespace plainroot::panel
