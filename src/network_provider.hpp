#pragma once

#include <gio/gio.h>
#include <compare>
#include <optional>
#include <string>
#include <vector>

namespace plainroot::panel {

struct NetworkAddress {
  std::string interface;
  std::string address;
  auto operator<=>(const NetworkAddress &) const = default;
};

struct NetworkState {
  bool routed = false;
  bool wireless_connection = false;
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
  void read_manager();
  void notify() { changed_(data_); }

  Changed changed_;
  void *data_;
  NetworkState state_;
  GNetworkMonitor *monitor_ = nullptr;
  GDBusProxy *manager_ = nullptr;
  GCancellable *lifetime_ = g_cancellable_new();
};

} // namespace plainroot::panel
