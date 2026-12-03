#pragma once

#include <gio/gio.h>
#include <array>
#include <optional>

namespace plainroot::panel {

enum class PowerMode { saver, balanced, performance };
struct PowerProfilesState {
  std::array<bool, 3> supported{};
  std::optional<PowerMode> active;
  bool degraded = false;
  bool busy = false;
  bool failed = false;
};

class PowerProfiles final {
 public:
  using Changed = void (*)(void *);
  PowerProfiles(Changed changed, void *data) : changed_(changed), data_(data) {}
  ~PowerProfiles();
  PowerProfiles(const PowerProfiles &) = delete;
  PowerProfiles &operator=(const PowerProfiles &) = delete;
  void start();
  void select(PowerMode mode);
  const PowerProfilesState &state() const { return state_; }

 private:
  void refresh();
  Changed changed_;
  void *data_;
  PowerProfilesState state_;
  GDBusProxy *proxy_ = nullptr;
  GCancellable *lifetime_ = g_cancellable_new();
};

} // namespace plainroot::panel
