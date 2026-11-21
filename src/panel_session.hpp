#ifndef PLAINROOT_PANEL_SESSION_HPP
#define PLAINROOT_PANEL_SESSION_HPP

#include "panel_config.hpp"
#include "hyprland_provider.hpp"
#include "upower_provider.hpp"
#include "status_notifier_watcher.hpp"

#include <plainroot/toolkit/toolkit.h>

#include <map>
#include <memory>
#include <string>

namespace plainroot::panel {

struct BarSurface;

class PanelSession final {
 public:
  PanelSession(plainroot_toolkit_application *application,
               const PanelConfiguration &configuration);
  ~PanelSession();

  bool start();
  bool failed() const { return failed_; }

 private:
  bool reconcile_outputs();
  bool update_clock();
  void update_compositor(CompositorState state);
  void update_power(PowerState state);
  void fail();

  plainroot_toolkit_application *application_;
  const PanelConfiguration &configuration_;
  std::map<uint64_t, std::unique_ptr<BarSurface>> surfaces_;
  std::string clock_text_;
  CompositorState compositor_;
  PowerState power_;
  int clock_fd_ = -1;
  unsigned clock_source_ = 0;
  bool failed_ = false;
  HyprlandProvider hyprland_;
  UPowerProvider upower_;
  StatusNotifierWatcher tray_watcher_;
};

}  // namespace plainroot::panel

#endif
