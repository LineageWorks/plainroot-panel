#include "power_profiles.hpp"

#include <cstdio>
#include <string>

namespace {
constexpr char service[] = "org.freedesktop.UPower.PowerProfiles";
constexpr char path[] = "/org/freedesktop/UPower/PowerProfiles";
constexpr char xml[] = R"(<node><interface name="org.freedesktop.UPower.PowerProfiles">
  <property name="ActiveProfile" type="s" access="readwrite"/>
  <property name="PerformanceDegraded" type="s" access="read"/>
  <property name="Profiles" type="aa{sv}" access="read"/>
</interface></node>)";

struct Fixture {
  std::string active = "balanced";
  bool performance = false;
  bool deny = false;
  bool degraded = false;
  unsigned writes = 0;
};

GVariant *property(GDBusConnection *, const char *, const char *, const char *, const char *name,
                   GError **, gpointer data) {
  auto &fixture = *static_cast<Fixture *>(data);
  if (g_str_equal(name, "ActiveProfile")) return g_variant_new_string(fixture.active.c_str());
  if (g_str_equal(name, "PerformanceDegraded")) return g_variant_new_string(fixture.degraded ? "lap-detected" : "");
  GVariantBuilder profiles;
  g_variant_builder_init(&profiles, G_VARIANT_TYPE("aa{sv}"));
  for (auto id : {"power-saver", "balanced", "performance"}) {
    if (!fixture.performance && g_str_equal(id, "performance")) continue;
    g_variant_builder_open(&profiles, G_VARIANT_TYPE_VARDICT);
    g_variant_builder_add(&profiles, "{sv}", "Profile", g_variant_new_string(id));
    g_variant_builder_close(&profiles);
  }
  return g_variant_builder_end(&profiles);
}

void signal(GDBusConnection *bus, Fixture &fixture, const char *name) {
  GVariantBuilder changes;
  g_variant_builder_init(&changes, G_VARIANT_TYPE_VARDICT);
  g_variant_builder_add(&changes, "{sv}", name, property(bus, nullptr, path, service, name, nullptr, &fixture));
  g_dbus_connection_emit_signal(bus, nullptr, path, "org.freedesktop.DBus.Properties", "PropertiesChanged",
      g_variant_new("(sa{sv}as)", service, &changes, nullptr), nullptr);
}

const GDBusInterfaceVTable methods{nullptr, property,
    [](GDBusConnection *bus, const char *, const char *, const char *, const char *, GVariant *value,
       GError **error, gpointer data) -> gboolean {
      auto &fixture = *static_cast<Fixture *>(data);
      ++fixture.writes;
      if (fixture.deny) {
        g_set_error_literal(error, G_DBUS_ERROR, G_DBUS_ERROR_ACCESS_DENIED, "denied");
        return false;
      }
      fixture.active = g_variant_get_string(value, nullptr);
      signal(bus, fixture, "ActiveProfile");
      return true;
    }, {}};

bool wait_for(auto predicate, const char *message) {
  const auto deadline = g_get_monotonic_time() + 3 * G_TIME_SPAN_SECOND;
  while (!predicate() && g_get_monotonic_time() < deadline) {
    g_main_context_iteration(nullptr, false);
    g_usleep(1000);
  }
  if (predicate()) return true;
  std::fprintf(stderr, "%s\n", message);
  return false;
}
} // namespace

int main(int argc, char **argv) {
  using namespace plainroot::panel;
  const char *address = g_getenv("DBUS_SESSION_BUS_ADDRESS");
  if (!address || !g_setenv("DBUS_SYSTEM_BUS_ADDRESS", address, true)) return 1;
  g_autoptr(GDBusConnection) bus = g_bus_get_sync(G_BUS_TYPE_SESSION, nullptr, nullptr);
  g_autoptr(GDBusNodeInfo) node = g_dbus_node_info_new_for_xml(xml, nullptr);
  Fixture fixture;
  if (!bus || !g_dbus_connection_register_object(bus, path, node->interfaces[0], &methods, &fixture, nullptr, nullptr)) return 1;
  const auto own = [&] {
    return g_bus_own_name_on_connection(bus, service, G_BUS_NAME_OWNER_FLAGS_NONE, nullptr, nullptr, nullptr, nullptr);
  };
  if (argc == 2 && g_str_equal(argv[1], "--serve")) {
    fixture.performance = true;
    own();
    for (;;) g_main_context_iteration(nullptr, true);
  }
  bool ready = false;
  PowerProfiles provider([](void *data) { *static_cast<bool *>(data) = true; }, &ready);
  provider.start();
  const auto &state = provider.state();
  if (!wait_for([&] { return ready; }, "initial service discovery") || state.active) return 1;
  guint name = own();
  if (!wait_for([&] { return state.active == PowerMode::balanced; }, "discover current profile")) return 1;
  provider.select(PowerMode::performance);
  if (state.busy || state.supported[2]) return 1;
  provider.select(PowerMode::saver);
  provider.select(PowerMode::balanced);
  if (!wait_for([&] { return !state.busy && state.active == PowerMode::saver; }, "apply a supported mode") ||
      fixture.writes != 1) return 1;
  fixture.deny = true;
  provider.select(PowerMode::balanced);
  if (!wait_for([&] { return !state.busy && state.failed; }, "report denied write") ||
      state.active != PowerMode::saver) return 1;
  fixture.performance = fixture.degraded = true;
  fixture.active = "performance";
  for (const char *key : {"Profiles", "ActiveProfile", "PerformanceDegraded"}) signal(bus, fixture, key);
  if (!wait_for([&] { return state.active == PowerMode::performance && state.degraded; }, "external profile change")) return 1;
  g_bus_unown_name(name);
  if (!wait_for([&] { return !state.active && !state.supported[0]; }, "clear absent service")) return 1;
  name = own();
  if (!wait_for([&] { return state.active == PowerMode::performance && !state.failed; }, "service restart")) return 1;
  g_bus_unown_name(name);
}
