#ifndef PLAINROOT_PANEL_SESSION_MENU_HPP
#define PLAINROOT_PANEL_SESSION_MENU_HPP

#include <plainroot/toolkit/toolkit.h>

#include <array>
#include <optional>

namespace plainroot::panel {

enum class SessionAction { restart, shutdown, logout, lock, appearance, system_monitor, about };

class SessionMenu final {
 public:
  using Activate = void (*)(void *, SessionAction);

  explicit SessionMenu(plainroot_toolkit_application *app) : app_(app) {}
  ~SessionMenu();

  bool build(plainroot_ui_context *context, plainroot_ui_widget *group,
             plainroot_ui_button_activated_fn open, Activate activate, void *data);
  void show(plainroot_toolkit_window *parent);
  void close();
  void reposition_after_layout();
  const plainroot_ui_widget *anchor() const { return popup_ ? button_ : nullptr; }
  plainroot_ui_widget *button() const { return button_; }

 private:
  struct ActionButton {
    SessionMenu *owner;
    SessionAction action;
  };

  bool build_popup();
  bool add_shortcuts(plainroot_ui_widget *column);
  bool position(plainroot_toolkit_layer_popup_position_v1 &result) const;
  bool reposition();
  void confirm(SessionAction action);
  void show_confirmation();
  void activate(SessionAction action);

  plainroot_toolkit_application *app_;
  plainroot_toolkit_window *parent_ = nullptr;
  plainroot_toolkit_window *popup_ = nullptr;
  plainroot_ui_context *bar_context_ = nullptr;
  plainroot_ui_context *popup_context_ = nullptr;
  plainroot_ui_widget *button_ = nullptr;
  plainroot_ui_widget *first_action_ = nullptr;
  plainroot_ui_button_activated_fn open_ = nullptr;
  Activate activate_ = nullptr;
  void *data_ = nullptr;
  unsigned reposition_source_ = 0;
  std::optional<SessionAction> confirmation_;
  bool confirmation_open_ = false;
  std::array<ActionButton, 4> action_buttons_{{
      {this, SessionAction::restart}, {this, SessionAction::shutdown},
      {this, SessionAction::logout}, {this, SessionAction::lock}}};
  std::array<ActionButton, 3> shortcut_buttons_{{
      {this, SessionAction::appearance}, {this, SessionAction::system_monitor},
      {this, SessionAction::about}}};
};

}  // namespace plainroot::panel

#endif
