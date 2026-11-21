#include "upower_provider.hpp"

#include <cstdio>

namespace {

const char *activity_name(plainroot::panel::PowerActivity activity) {
  using enum plainroot::panel::PowerActivity;
  switch (activity) {
    case unavailable: return "unavailable";
    case mains: return "mains";
    case battery: return "battery";
    case charging: return "charging";
    case discharging: return "discharging";
    case charged: return "charged";
    case waiting_to_charge: return "paused";
    case empty: return "empty";
  }
  return "invalid";
}

}  // namespace

int main() {
  auto *loop = g_main_loop_new(nullptr, false);
  {
    plainroot::panel::UPowerProvider provider([](void *, plainroot::panel::PowerState state) {
      const auto *source = !state.on_battery ? "unknown"
          : *state.on_battery ? "battery" : "AC";
      std::printf("%s %.0f %s\n", activity_name(state.activity),
                  state.percentage.value_or(-1), source);
      std::fflush(stdout);
    }, nullptr);
    provider.start();
    g_timeout_add_seconds(12, [](gpointer data) -> gboolean {
      g_main_loop_quit(static_cast<GMainLoop *>(data));
      return G_SOURCE_REMOVE;
    }, loop);
    g_main_loop_run(loop);
  }
  g_main_loop_unref(loop);
}
