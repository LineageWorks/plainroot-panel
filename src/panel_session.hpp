#ifndef PLAINROOT_PANEL_SESSION_HPP
#define PLAINROOT_PANEL_SESSION_HPP

#include "audio_volume_provider.hpp"
#include <plainroot/plugins/detail/media_provider.hpp>
#include "network_provider.hpp"
#include "network_traffic.hpp"
#include "panel_config.hpp"
#include "panel_control.hpp"
#include "panel_preferences.hpp"
#include "hyprland_provider.hpp"
#include "notification_list.hpp"
#include "session_actions.hpp"
#include "upower_provider.hpp"
#include "power_profiles.hpp"
#include "status_notifier_watcher.hpp"
#include "status_notifier_host.hpp"
#include "wayland_compositor_provider.hpp"

#include <plainroot/toolkit/toolkit.h>
#include <plainroot/notifications/client.h>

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
  friend struct BarSurface;

  void activate_workspace(const Workspace &workspace);
  bool reconcile_outputs(bool prepare_popups = false);
  bool update_clock();
  bool change_preferences(const PanelPreferences &next);
  bool apply_theme(const PanelPreferences &preferences);
  int focus_bar(std::string_view output);
  void update_compositor(CompositorState state);
  void update_power(PowerState state);
  void update_audio(const AudioLevels &levels);
  void update_tray(const std::vector<TrayItem> &items);
  void update_notifications(const plainroot_notification_history_entry_v5 *entries, size_t count);
  void fail();

  plainroot_toolkit_application *application_;
  const PanelConfiguration &configuration_;
  const std::filesystem::path preferences_path_ = panel_preferences_path();
  PanelPreferences preferences_ = load_panel_preferences(preferences_path_);
  bool restore_theme_ = !preferences_.theme_id.empty() || preferences_.theme != PanelTheme::system;
  std::vector<NotificationEntry> notifications_;
  plainroot_notification_history_watch *notification_watch_ = nullptr;
  std::map<uint64_t, std::unique_ptr<BarSurface>> surfaces_;
  std::string clock_text_;
  CompositorState compositor_;
  PowerState power_;
  AudioLevels audio_levels_;
  std::vector<TrayItem> tray_items_;
  int clock_fd_ = -1;
  unsigned clock_source_ = 0;
  bool failed_ = false;
  HyprlandProvider hyprland_;
  WaylandCompositorProvider wayland_;
  bool use_hyprland_ = false;
  pid_t compositor_pid_ = 0;
  SessionActions session_actions_;
  UPowerProvider upower_;
  AudioVolumeProvider audio_;
  NetworkProvider network_;
  PowerProfiles profiles_;
  media::MediaProvider media_;
  NetworkTraffic traffic_;
  guint traffic_source_ = 0;
  StatusNotifierWatcher tray_watcher_;
  StatusNotifierHost tray_host_;
  PanelControl control_;
};

}  // namespace plainroot::panel

#endif
