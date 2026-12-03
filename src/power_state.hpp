#ifndef PLAINROOT_PANEL_POWER_STATE_HPP
#define PLAINROOT_PANEL_POWER_STATE_HPP

#include <optional>

namespace plainroot::panel {

enum class PowerActivity {
  unavailable,
  mains,
  battery,
  charging,
  discharging,
  charged,
  waiting_to_charge,
  empty,
};

struct PowerState {
  PowerActivity activity = PowerActivity::unavailable;
  std::optional<double> percentage;
  std::optional<bool> on_battery;
  bool has_battery() const {
    return activity != PowerActivity::unavailable && activity != PowerActivity::mains;
  }

  bool operator==(const PowerState &) const = default;
};

}  // namespace plainroot::panel

#endif
