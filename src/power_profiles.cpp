#include "power_profiles.hpp"

#include <memory>
#include <string>

namespace plainroot::panel {
namespace {
constexpr char service[] = "org.freedesktop.UPower.PowerProfiles";
constexpr char path[] = "/org/freedesktop/UPower/PowerProfiles";
constexpr std::array ids{"power-saver", "balanced", "performance"};

std::optional<PowerMode> mode_for(const char *id) {
  for (size_t i = 0; i < ids.size(); ++i)
    if (g_strcmp0(ids[i], id) == 0) return static_cast<PowerMode>(i);
  return {};
}

struct Pending {
  PowerProfiles *provider;
  GCancellable *lifetime;
  std::string owner;
  ~Pending() { g_object_unref(lifetime); }
  bool alive() const { return !g_cancellable_is_cancelled(lifetime); }
};
} // namespace

PowerProfiles::~PowerProfiles() {
  g_cancellable_cancel(lifetime_);
  if (proxy_) g_signal_handlers_disconnect_by_data(proxy_, this);
  g_clear_object(&proxy_);
  g_clear_object(&lifetime_);
}

void PowerProfiles::start() {
  g_dbus_proxy_new_for_bus(G_BUS_TYPE_SYSTEM, G_DBUS_PROXY_FLAGS_GET_INVALIDATED_PROPERTIES,
      nullptr, service, path, service, lifetime_, [](GObject *, GAsyncResult *result, gpointer data) {
        std::unique_ptr<Pending> call(static_cast<Pending *>(data));
        auto *proxy = g_dbus_proxy_new_for_bus_finish(result, nullptr);
        if (!call->alive() || !proxy) {
          g_clear_object(&proxy);
          return;
        }
        auto &self = *call->provider;
        self.proxy_ = proxy;
        g_signal_connect(proxy, "g-properties-changed", G_CALLBACK(+[](GDBusProxy *, GVariant *,
            const gchar *const *, gpointer data) { static_cast<PowerProfiles *>(data)->refresh(); }), &self);
        g_signal_connect(proxy, "notify::g-name-owner", G_CALLBACK(+[](GObject *, GParamSpec *, gpointer data) {
          auto &self = *static_cast<PowerProfiles *>(data);
          self.state_ = {};
          self.refresh();
        }), &self);
        self.refresh();
      }, new Pending{this, G_CANCELLABLE(g_object_ref(lifetime_)), {}});
}

void PowerProfiles::refresh() {
  g_autoptr(GVariant) profiles = g_dbus_proxy_get_cached_property(proxy_, "Profiles");
  g_autoptr(GVariant) active = g_dbus_proxy_get_cached_property(proxy_, "ActiveProfile");
  g_autoptr(GVariant) degraded = g_dbus_proxy_get_cached_property(proxy_, "PerformanceDegraded");
  state_.supported.fill(false);
  if (profiles && g_variant_is_of_type(profiles, G_VARIANT_TYPE("aa{sv}"))) {
    GVariantIter iter;
    g_variant_iter_init(&iter, profiles);
    while (GVariant *entry = g_variant_iter_next_value(&iter)) {
      const char *id = nullptr;
      g_variant_lookup(entry, "Profile", "&s", &id);
      if (auto mode = mode_for(id)) state_.supported[static_cast<size_t>(*mode)] = true;
      g_variant_unref(entry);
    }
  }
  const auto previous = state_.active;
  state_.active = active && g_variant_is_of_type(active, G_VARIANT_TYPE_STRING)
      ? mode_for(g_variant_get_string(active, nullptr)) : std::nullopt;
  if (state_.active && !state_.supported[static_cast<size_t>(*state_.active)]) state_.active.reset();
  if (state_.active != previous) state_.failed = false;
  state_.degraded = degraded && g_variant_is_of_type(degraded, G_VARIANT_TYPE_STRING) &&
                    *g_variant_get_string(degraded, nullptr);
  changed_(data_);
}

void PowerProfiles::select(PowerMode mode) {
  const auto i = static_cast<size_t>(mode);
  if (!proxy_ || !state_.active || state_.busy || i >= ids.size() ||
      !state_.supported[i] || state_.active == mode) return;
  g_autofree char *owner = g_dbus_proxy_get_name_owner(proxy_);
  if (!owner) return;
  state_.busy = true;
  state_.failed = false;
  changed_(data_);
  g_dbus_connection_call(g_dbus_proxy_get_connection(proxy_), owner, path,
      "org.freedesktop.DBus.Properties", "Set",
      g_variant_new("(ssv)", service, "ActiveProfile", g_variant_new_string(ids[i])),
      G_VARIANT_TYPE_UNIT, G_DBUS_CALL_FLAGS_ALLOW_INTERACTIVE_AUTHORIZATION, 30000, lifetime_,
      [](GObject *source, GAsyncResult *result, gpointer data) {
        std::unique_ptr<Pending> call(static_cast<Pending *>(data));
        g_autoptr(GVariant) reply = g_dbus_connection_call_finish(G_DBUS_CONNECTION(source), result, nullptr);
        if (!call->alive()) return;
        auto &self = *call->provider;
        g_autofree char *owner = g_dbus_proxy_get_name_owner(self.proxy_);
        if (!owner || call->owner != owner) return;
        self.state_.busy = false;
        self.state_.failed = !reply;
        self.refresh();
      }, new Pending{this, G_CANCELLABLE(g_object_ref(lifetime_)), owner});
}

} // namespace plainroot::panel
