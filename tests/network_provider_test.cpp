#include "network_provider.hpp"

#include <cstdio>
#include <cstring>

namespace {
constexpr char service[] = "org.freedesktop.NetworkManager";
constexpr char path[] = "/org/freedesktop/NetworkManager";
constexpr char xml[] = R"(<node><interface name="org.freedesktop.NetworkManager">
  <method name="Enable"><arg type="b" direction="in"/></method>
  <property name="NetworkingEnabled" type="b" access="read"/>
  <property name="WirelessEnabled" type="b" access="readwrite"/>
  <property name="WirelessHardwareEnabled" type="b" access="read"/>
  <property name="RadioFlags" type="u" access="read"/>
</interface></node>)";

struct Fixture {
  bool networking = true;
  bool wifi = true;
  bool hardware = true;
  unsigned radios = 1;
  bool deny = false;
  unsigned calls = 0;
};

void changed(GDBusConnection *bus, const char *name, GVariant *value) {
  GVariantBuilder values;
  g_variant_builder_init(&values, G_VARIANT_TYPE("a{sv}"));
  g_variant_builder_add(&values, "{sv}", name, value);
  g_dbus_connection_emit_signal(bus, nullptr, path, "org.freedesktop.DBus.Properties", "PropertiesChanged",
      g_variant_new("(sa{sv}as)", service, &values, nullptr), nullptr);
}

const GDBusInterfaceVTable methods{
    [](GDBusConnection *bus, const char *, const char *, const char *, const char *, GVariant *parameters,
       GDBusMethodInvocation *call, gpointer data) {
      auto &fixture = *static_cast<Fixture *>(data);
      ++fixture.calls;
      if (fixture.deny) {
        g_dbus_method_invocation_return_dbus_error(call, "org.freedesktop.DBus.Error.AccessDenied", "denied");
        return;
      }
      gboolean enabled = false;
      g_variant_get(parameters, "(b)", &enabled);
      fixture.networking = enabled;
      changed(bus, "NetworkingEnabled", g_variant_new_boolean(enabled));
      g_dbus_method_invocation_return_value(call, nullptr);
    },
    [](GDBusConnection *, const char *, const char *, const char *, const char *name, GError **,
       gpointer data) -> GVariant * {
      auto &fixture = *static_cast<Fixture *>(data);
      if (!std::strcmp(name, "RadioFlags")) return g_variant_new_uint32(fixture.radios);
      if (!std::strcmp(name, "NetworkingEnabled")) return g_variant_new_boolean(fixture.networking);
      if (!std::strcmp(name, "WirelessEnabled")) return g_variant_new_boolean(fixture.wifi);
      return g_variant_new_boolean(fixture.hardware);
    },
    [](GDBusConnection *bus, const char *, const char *, const char *, const char *name, GVariant *value,
       GError **, gpointer data) -> gboolean {
      auto &fixture = *static_cast<Fixture *>(data);
      ++fixture.calls;
      fixture.wifi = g_variant_get_boolean(value);
      changed(bus, name, value);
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

int main() {
  const char *address = g_getenv("DBUS_SESSION_BUS_ADDRESS");
  if (!address || !g_setenv("DBUS_SYSTEM_BUS_ADDRESS", address, true)) return 1;
  auto *bus = g_bus_get_sync(G_BUS_TYPE_SESSION, nullptr, nullptr);
  if (!bus) return 1;
  Fixture fixture;
  auto *node = g_dbus_node_info_new_for_xml(xml, nullptr);
  auto id = g_dbus_connection_register_object(bus, path, node->interfaces[0], &methods, &fixture, nullptr, nullptr);
  if (!id) return 1;
  const auto own = [&] {
    return g_bus_own_name_on_connection(bus, service, G_BUS_NAME_OWNER_FLAGS_NONE, nullptr, nullptr, nullptr, nullptr);
  };
  plainroot::panel::NetworkProvider provider([](void *) {}, nullptr);
  provider.start();
  const auto &state = provider.state();
  if (state.networking.has_value()) return 1;
  auto name = own();
  if (!wait_for([&] { return state.networking == true && state.wifi == true; }, "service discovery")) return 1;
  provider.set_enabled(true, false);
  provider.set_enabled(false, false);
  if (!wait_for([&] { return !state.busy && state.wifi == false; }, "Wi-Fi toggle") || fixture.calls != 1) return 1;
  fixture.deny = true;
  provider.set_enabled(false, false);
  if (!wait_for([&] { return !state.busy && state.failed && state.networking == true; }, "permission denial")) return 1;
  fixture.deny = false;
  provider.set_enabled(false, false);
  if (!wait_for([&] { return !state.busy && !state.failed && state.networking == false; }, "networking toggle")) return 1;
  provider.set_enabled(true, true);
  if (state.busy) return 1;
  provider.set_enabled(false, true);
  if (!wait_for([&] { return !state.busy && state.networking == true; }, "networking recovery")) return 1;
  fixture.hardware = false;
  changed(bus, "WirelessHardwareEnabled", g_variant_new_boolean(false));
  if (!wait_for([&] { return !state.wifi_unblocked; }, "hardware radio block")) return 1;
  provider.set_enabled(true, true);
  if (state.busy) return 1;
  fixture.radios = 0;
  changed(bus, "RadioFlags", g_variant_new_uint32(0));
  if (!wait_for([&] { return !state.wifi.has_value(); }, "wireless device removal")) return 1;
  g_bus_unown_name(name);
  if (!wait_for([&] { return !state.networking.has_value(); }, "service loss")) return 1;
  name = own();
  if (!wait_for([&] { return state.networking == true; }, "service recovery")) return 1;
  g_bus_unown_name(name);
  g_dbus_connection_unregister_object(bus, id);
  g_dbus_node_info_unref(node);
  g_object_unref(bus);
}
