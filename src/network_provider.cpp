#include "network_provider.hpp"

#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <net/if_arp.h>
#include <net/route.h>
#include <netdb.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string_view>
#include <utility>
#include <memory>

namespace plainroot::panel {
namespace {
constexpr char service[] = "org.freedesktop.NetworkManager";
constexpr char path[] = "/org/freedesktop/NetworkManager";

// GIO may deliver completion after the panel has been destroyed.
struct Pending {
  NetworkProvider *provider;
  GCancellable *lifetime;
  std::string owner;
  ~Pending() { g_object_unref(lifetime); }
  bool alive() const { return !g_cancellable_is_cancelled(lifetime); }
};

using Variant = std::unique_ptr<GVariant, decltype(&g_variant_unref)>;
Variant property(GDBusProxy *proxy, const char *name) {
  return {g_dbus_proxy_get_cached_property(proxy, name), g_variant_unref};
}

std::optional<bool> flag(GDBusProxy *proxy, const char *name) {
  auto value = property(proxy, name);
  if (!value || !g_variant_is_of_type(value.get(), G_VARIANT_TYPE_BOOLEAN)) return {};
  return g_variant_get_boolean(value.get()) != 0;
}

std::string owner(GDBusProxy *proxy) {
  g_autofree char *name = g_dbus_proxy_get_name_owner(proxy);
  return name ? name : "";
}
std::string object_path(GDBusProxy *proxy, const char *name) {
  if (!proxy) return {};
  auto value = property(proxy, name);
  if (!value || !g_variant_is_of_type(value.get(), G_VARIANT_TYPE_OBJECT_PATH)) return {};
  const std::string_view path = g_variant_get_string(value.get(), nullptr);
  return path == "/" ? std::string{} : std::string(path);
}

std::string first_device(GDBusProxy *connection) {
  if (!connection) return {};
  auto value = property(connection, "Devices");
  if (!value || !g_variant_is_of_type(value.get(), G_VARIANT_TYPE_OBJECT_PATH_ARRAY) ||
      g_variant_n_children(value.get()) == 0) return {};
  const char *path = nullptr;
  g_variant_get_child(value.get(), 0, "&o", &path);
  return path;
}

std::string default_interface(bool ipv6) {
  std::ifstream routes(ipv6 ? "/proc/net/ipv6_route" : "/proc/net/route");
  std::string line, best;
  unsigned best_metric = 0;
  if (!ipv6) std::getline(routes, line);
  while (std::getline(routes, line)) {
    std::istringstream fields(line);
    std::string name, dest, gateway;
    unsigned flags = 0, metric = 0;
    if (ipv6) {
      std::string prefix, source, source_prefix, counter;
      if (!(fields >> dest >> prefix >> source >> source_prefix >> gateway >>
            std::hex >> metric >> counter >> counter >> flags >> name) ||
          dest != std::string_view("00000000000000000000000000000000") ||
          prefix != "00" || source_prefix != "00") continue;
    } else {
      unsigned refs, uses;
      std::string mask;
      if (!(fields >> name >> dest >> gateway >> std::hex >> flags >> std::dec >>
            refs >> uses >> metric >> mask) || dest != "00000000" || mask != "00000000") continue;
    }
    if ((flags & RTF_UP) == 0 || (flags & RTF_REJECT) != 0 || name == "lo") continue;
    if (best.empty() || metric < best_metric) {
      best = std::move(name);
      best_metric = metric;
    }
  }
  return best;
}

NetworkLink interface_link(const std::string &name) {
  const auto base = "/sys/class/net/" + name;
  std::ifstream info(base + "/uevent");
  for (std::string line; std::getline(info, line);)
    if (line == "DEVTYPE=wlan") return NetworkLink::wifi;
  std::error_code error;
  if (std::filesystem::is_directory(base + "/wireless", error)) return NetworkLink::wifi;
  int type = 0;
  if (std::ifstream(base + "/type") >> type && type == ARPHRD_ETHER) return NetworkLink::ethernet;
  return NetworkLink::unknown;
}

NetworkLink local_link(const std::vector<NetworkAddress> &addresses, bool routed) {
  if (routed) {
    auto primary = default_interface(false);
    if (primary.empty()) primary = default_interface(true);
    if (!primary.empty()) return interface_link(primary);
  }
  NetworkLink result = NetworkLink::unknown;
  std::string_view last;
  for (const auto &address : addresses) {
    if (address.interface == last) continue;
    last = address.interface;
    const auto link = interface_link(address.interface);
    if (result != NetworkLink::unknown && link != result && link != NetworkLink::unknown)
      return NetworkLink::unknown;
    if (link != NetworkLink::unknown) result = link;
  }
  return result;
}
} // namespace

NetworkProvider::~NetworkProvider() {
  g_cancellable_cancel(lifetime_);
  g_clear_object(&lifetime_);
  if (monitor_) g_signal_handlers_disconnect_by_data(monitor_, this);
  if (manager_) g_signal_handlers_disconnect_by_data(manager_, this);
  g_clear_object(&manager_);
  for (auto &object : wireless_) clear_proxy(object);
}

void NetworkProvider::start() {
  monitor_ = g_network_monitor_get_default();
  g_signal_connect(monitor_, "network-changed", G_CALLBACK(+[](GNetworkMonitor *, gboolean, gpointer data) {
    auto &provider = *static_cast<NetworkProvider *>(data);
    provider.refresh_links();
  }), this);
  refresh_links();
  g_dbus_proxy_new_for_bus(G_BUS_TYPE_SYSTEM, G_DBUS_PROXY_FLAGS_DO_NOT_AUTO_START,
      nullptr, service, path, service, lifetime_, [](GObject *, GAsyncResult *result, gpointer data) {
        std::unique_ptr<Pending> call(static_cast<Pending *>(data));
        auto *proxy = g_dbus_proxy_new_for_bus_finish(result, nullptr);
        if (!call->alive() || !proxy) {
          g_clear_object(&proxy);
          return;
        }
        auto &provider = *call->provider;
        provider.manager_ = proxy;
        g_signal_connect(proxy, "g-properties-changed", G_CALLBACK(+[](GDBusProxy *,
            GVariant *, const gchar *const *, gpointer data) {
          static_cast<NetworkProvider *>(data)->read_manager();
        }), &provider);
        g_signal_connect(proxy, "notify::g-name-owner", G_CALLBACK(+[](GObject *, GParamSpec *, gpointer data) {
          auto &provider = *static_cast<NetworkProvider *>(data);
          provider.state_.failed = false;
          provider.state_.busy = false;
          provider.read_manager();
        }), &provider);
        provider.read_manager();
      }, new Pending{this, G_CANCELLABLE(g_object_ref(lifetime_)), {}});
}

void NetworkProvider::refresh_links() {
  if (!monitor_) return;
  const bool routed = g_network_monitor_get_network_available(monitor_);
  std::vector<NetworkAddress> addresses;
  ifaddrs *raw = nullptr;
  if (getifaddrs(&raw) != 0) return;
  std::unique_ptr<ifaddrs, decltype(&freeifaddrs)> links(raw, freeifaddrs);
  for (auto *link = raw; link; link = link->ifa_next) {
    if (!link->ifa_addr || !(link->ifa_flags & IFF_UP) || !(link->ifa_flags & IFF_RUNNING) ||
        (link->ifa_flags & IFF_LOOPBACK)) continue;
    const int family = link->ifa_addr->sa_family;
    if (family != AF_INET && family != AF_INET6) continue;
    char address[NI_MAXHOST]{};
    if (getnameinfo(link->ifa_addr, family == AF_INET ? sizeof(sockaddr_in) : sizeof(sockaddr_in6),
                    address, sizeof(address), nullptr, 0, NI_NUMERICHOST) == 0) {
      g_autofree char *name = g_utf8_make_valid(link->ifa_name, -1);
      g_autofree char *ip = g_utf8_make_valid(address, -1);
      addresses.push_back({name, ip});
    }
  }
  std::ranges::sort(addresses);
  const auto link = local_link(addresses, routed);
  if (routed == state_.routed && addresses == state_.addresses && link == local_link_) return;
  state_.routed = routed;
  state_.addresses = std::move(addresses);
  local_link_ = link;
  read_wireless(true);
}

void NetworkProvider::read_manager() {
  const bool present = !owner(manager_).empty();
  state_.networking = present ? flag(manager_, "NetworkingEnabled") : std::nullopt;
  auto radios = property(manager_, "RadioFlags");
  const bool wlan = !radios || (g_variant_is_of_type(radios.get(), G_VARIANT_TYPE_UINT32) &&
                                (g_variant_get_uint32(radios.get()) & 1u));
  state_.wifi = present && wlan ? flag(manager_, "WirelessEnabled") : std::nullopt;
  state_.wifi_unblocked = flag(manager_, "WirelessHardwareEnabled").value_or(false);
  read_wireless(true);
}

void NetworkProvider::clear_proxy(WirelessProxy &object) {
  if (object.proxy) g_signal_handlers_disconnect_by_data(object.proxy, this);
  g_clear_object(&object.proxy);
}

GDBusProxy *NetworkProvider::follow(WirelessObject kind, std::string path) {
  auto &object = wireless_[static_cast<size_t>(kind)];
  if (object.path == path) return object.proxy;
  object.path = std::move(path);
  clear_proxy(object);
  const auto generation = ++object.generation;
  if (object.path.empty()) return nullptr;

  constexpr std::array interfaces{
      "org.freedesktop.NetworkManager.Connection.Active",
      "org.freedesktop.NetworkManager.Device.Wireless",
      "org.freedesktop.NetworkManager.AccessPoint"};
  struct Request : Pending {
    WirelessObject kind;
    uint64_t generation;
  };
  g_dbus_proxy_new(g_dbus_proxy_get_connection(manager_), G_DBUS_PROXY_FLAGS_DO_NOT_AUTO_START,
      nullptr, wireless_owner_.c_str(), object.path.c_str(), interfaces[static_cast<size_t>(kind)],
      lifetime_, [](GObject *, GAsyncResult *result, gpointer data) {
        std::unique_ptr<Request> request(static_cast<Request *>(data));
        auto *proxy = g_dbus_proxy_new_finish(result, nullptr);
        if (!request->alive() || !proxy) {
          g_clear_object(&proxy);
          return;
        }
        auto &provider = *request->provider;
        auto &object = provider.wireless_[static_cast<size_t>(request->kind)];
        if (request->generation != object.generation) {
          g_object_unref(proxy);
          return;
        }
        object.proxy = proxy;
        g_signal_connect(proxy, "g-properties-changed", G_CALLBACK(+[](GDBusProxy *,
            GVariant *, const gchar *const *, gpointer data) {
          static_cast<NetworkProvider *>(data)->read_wireless();
        }), &provider);
        provider.read_wireless();
      }, new Request{{this, G_CANCELLABLE(g_object_ref(lifetime_)), {}}, kind, generation});
  return nullptr;
}

void NetworkProvider::read_wireless(bool state_changed) {
  const auto old_link = state_.link;
  const auto old_strength = state_.signal_strength;
  const auto destination = manager_ ? owner(manager_) : std::string{};
  if (wireless_owner_ != destination) {
    wireless_owner_ = destination;
    for (auto &object : wireless_) {
      object.path.clear();
      ++object.generation;
      clear_proxy(object);
    }
  }
  state_.link = local_link_;
  std::string connection_path;
  if (!destination.empty()) {
    auto type = property(manager_, "PrimaryConnectionType");
    if (type && g_variant_is_of_type(type.get(), G_VARIANT_TYPE_STRING)) {
      const std::string_view value = g_variant_get_string(type.get(), nullptr);
      if (value == "802-3-ethernet") state_.link = NetworkLink::ethernet;
      if (value == "802-11-wireless") {
        state_.link = NetworkLink::wifi;
        connection_path = object_path(manager_, "PrimaryConnection");
      }
    }
  }
  auto *connection = follow(WirelessObject::connection, std::move(connection_path));
  auto *device = follow(WirelessObject::device, first_device(connection));
  auto *access_point = follow(WirelessObject::access_point, object_path(device, "ActiveAccessPoint"));
  state_.signal_strength.reset();
  if (access_point) {
    auto strength = property(access_point, "Strength");
    if (strength && g_variant_is_of_type(strength.get(), G_VARIANT_TYPE_BYTE))
      state_.signal_strength = std::min<unsigned>(100, g_variant_get_byte(strength.get()));
  }
  if (state_changed || state_.link != old_link || state_.signal_strength != old_strength)
    notify();
}

void NetworkProvider::set_enabled(bool wireless, bool enabled) {
  if (!manager_ || state_.busy || !state_.networking.has_value() ||
      (wireless && (!state_.wifi.has_value() || !*state_.networking || !state_.wifi_unblocked)))
    return;
  auto destination = owner(manager_);
  if (destination.empty()) return;
  state_.busy = true;
  state_.failed = false;
  notify();
  auto *args = wireless ? g_variant_new("(ssv)", service, "WirelessEnabled", g_variant_new_boolean(enabled))
                        : g_variant_new("(b)", enabled);
  g_dbus_connection_call(g_dbus_proxy_get_connection(manager_), destination.c_str(), path,
      wireless ? "org.freedesktop.DBus.Properties" : service, wireless ? "Set" : "Enable",
      args, G_VARIANT_TYPE_UNIT, G_DBUS_CALL_FLAGS_ALLOW_INTERACTIVE_AUTHORIZATION, 30000, lifetime_,
      [](GObject *source, GAsyncResult *result, gpointer data) {
        std::unique_ptr<Pending> call(static_cast<Pending *>(data));
        Variant reply(g_dbus_connection_call_finish(G_DBUS_CONNECTION(source), result, nullptr), g_variant_unref);
        if (!call->alive() || owner(call->provider->manager_) != call->owner) return;
        auto &provider = *call->provider;
        provider.state_.busy = false;
        provider.state_.failed = !reply;
        provider.read_manager();
      }, new Pending{this, G_CANCELLABLE(g_object_ref(lifetime_)), destination});
}

} // namespace plainroot::panel
