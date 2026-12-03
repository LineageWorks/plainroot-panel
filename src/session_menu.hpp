#ifndef PLAINROOT_PANEL_SESSION_MENU_HPP
#define PLAINROOT_PANEL_SESSION_MENU_HPP

#include "notification_list.hpp"
#include "network_control.hpp"
#include "media_card.hpp"
#include "power_profile_control.hpp"
#include "panel_settings.hpp"
#include "widget_settings.hpp"
#include "volume_control.hpp"

#include <plainroot/toolkit/toolkit.h>

#include <array>
#include <optional>
#include <string>
#include <vector>

namespace plainroot::panel {

enum class SessionAction { restart, shutdown, logout, lock, appearance, system_monitor, about };

class SessionMenu final {
 public:
  using Activate = void (*)(void *, SessionAction);

  SessionMenu(plainroot_toolkit_application *app, const std::vector<NotificationEntry> &history,
              plainroot_notification_history_watch *watch, const PanelPreferences &preferences,
              VolumeControl &volume, NetworkControl &network, PowerProfileControl &profile,
              MediaProvider &media)
      : volume_(volume), network_(network), profile_(profile), media_(media), app_(app),
        history_(history), preferences_(preferences), notification_list_(app, watch) {}
  ~SessionMenu();

  bool build(plainroot_ui_context *context, plainroot_ui_widget *group,
             plainroot_ui_button_activated_fn open, Activate activate,
             WidgetSettings::EditorStarted editor_started, PanelSettings::Change change_preferences,
             void *data, const std::string &output);
  enum class Page : uint32_t { notifications, widgets, settings, audio, network, power_profile, count };
  void show(plainroot_toolkit_window *parent, Page page = Page::notifications);
  void audio_changed();
  void media_changed();
  void network_changed();
  void power_profile_changed();
  bool prepare(const plainroot_toolkit_font_set *fonts = nullptr);
  void close();
  void notifications_changed(plainroot_toolkit_window *bar);
  void preferences_changed();
  void stop_widget_editing() { widget_settings_.stop_editing(); }
  void set_available_size(uint32_t width, uint32_t height);
  void reposition_after_layout();
  const plainroot_ui_widget *anchor() const { return popup_ ? opener_ : nullptr; }
  plainroot_ui_widget *button() const { return button_; }

 private:
  struct ActionButton {
    SessionMenu *owner;
    SessionAction action;
  };

  bool build_popup(const plainroot_toolkit_font_set *fonts);
  bool add_shortcuts(plainroot_ui_widget *column);
  bool add_tabs(plainroot_ui_widget *column);
  bool update_notification_badge();
  bool position(plainroot_toolkit_layer_popup_position_v1 &result) const;
  bool reposition();
  void open(plainroot_toolkit_window *parent, Page page, bool grab);
  void toggle_preview();
  bool poll_preview();
  void confirm(SessionAction action);
  void activate(SessionAction action);

  VolumeControl &volume_;
  NetworkControl &network_;
  PowerProfileControl &profile_;
  MediaCard media_;
  MediaPreview preview_;
  plainroot_toolkit_window *preview_parent_ = nullptr;
  Page preview_page_ = Page::notifications;
  unsigned preview_start_source_ = 0;
  unsigned preview_poll_source_ = 0;
  bool grabbed_ = false;
  plainroot_ui_widget *opener_ = nullptr;
  plainroot_toolkit_application *app_;
  const std::vector<NotificationEntry> &history_;
  const PanelPreferences &preferences_;
  plainroot_toolkit_window *parent_ = nullptr;
  plainroot_toolkit_window *popup_ = nullptr;
  plainroot_ui_context *bar_context_ = nullptr;
  plainroot_ui_context *popup_context_ = nullptr;
  plainroot_ui_widget *button_ = nullptr;
  plainroot_ui_widget *badge_ = nullptr;
  size_t badge_count_ = 0;
  plainroot_ui_widget *first_action_ = nullptr;
  plainroot_ui_button_activated_fn open_ = nullptr;
  Activate activate_ = nullptr;
  void *data_ = nullptr;
  WidgetSettings::EditorStarted editor_started_ = nullptr;
  PanelSettings::Change change_preferences_ = nullptr;
  WidgetSettings widget_settings_;
  PanelSettings panel_settings_;
  NotificationList notification_list_;
  unsigned notification_focus_source_ = 0;
  plainroot_ui_widget *notification_focus_ = nullptr;
  std::string output_;
  plainroot_ui_widget *viewport_ = nullptr;
  plainroot_ui_widget *tabs_ = nullptr;
  std::array<plainroot_ui_widget *, static_cast<size_t>(Page::count)> pages_{};
  uint32_t available_height_ = 0;
  uint32_t available_width_ = 0;
  unsigned reposition_source_ = 0;
  std::optional<SessionAction> confirmation_;
  std::array<ActionButton, 4> action_buttons_{{
      {this, SessionAction::restart}, {this, SessionAction::shutdown},
      {this, SessionAction::logout}, {this, SessionAction::lock}}};
  std::array<ActionButton, 3> shortcut_buttons_{{
      {this, SessionAction::appearance}, {this, SessionAction::system_monitor},
      {this, SessionAction::about}}};
};

}  // namespace plainroot::panel

#endif
