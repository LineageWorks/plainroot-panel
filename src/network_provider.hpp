#pragma once

#include <gio/gio.h>
#include <array>
#include <compare>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace plainroot::panel {

enum class NetworkLink { unknown, ethernet, wifi };

struct NetworkAddress {
  std::string interface;
  std::string address;
  auto operator<=>(const NetworkAddress &) const = default;
};

struct NetworkState {
  bool routed = false;
  NetworkLink link = NetworkLink::unknown;
  std::optional<unsigned> signal_strength;
  std::vector<NetworkAddress> addresses;
  std::optional<bool> networking;
  std::optional<bool> wifi;
  bool wifi_unblocked = false;
  bool busy = false;
  bool failed = false;
};

class NetworkProvider final {
 public:
  using Changed = void (*)(void *);
  NetworkProvider(Changed changed, void *data) : changed_(changed), data_(data) {}
  ~NetworkProvider();
  NetworkProvider(const NetworkProvider &) = delete;
  NetworkProvider &operator=(const NetworkProvider &) = delete;
  void start();
  void refresh_links();
  void set_enabled(bool wireless, bool enabled);
  const NetworkState &state() const { return state_; }

 private:
  enum class WirelessObject { connection, device, access_point };
  struct WirelessProxy {
    std::string path;
    GDBusProxy *proxy = nullptr;
    uint64_t generation = 0;
  };

  void read_manager();
  void read_wireless(bool state_changed = false);
  void clear_proxy(WirelessProxy &object);
  GDBusProxy *follow(WirelessObject kind, std::string path);
  void notify() { changed_(data_); }

  Changed changed_;
  void *data_;
  NetworkState state_;
  NetworkLink local_link_ = NetworkLink::unknown;
  std::string wireless_owner_;
  std::array<WirelessProxy, 3> wireless_;
  GNetworkMonitor *monitor_ = nullptr;
  GDBusProxy *manager_ = nullptr;
  GCancellable *lifetime_ = g_cancellable_new();
};

} // namespace plainroot::panel
