#include "panel_session.hpp"
#include "panel_outputs.hpp"
#include "status_bar_view.hpp"
#include "workspace_strip.hpp"
#include "tray_strip.hpp"
#include "tray_icon_lookup.hpp"
#include "panel_popup.hpp"
#include "session_menu.hpp"
#include "title_tooltip.hpp"
#include "volume_control.hpp"

#include <plainroot/core/datetime.h>
#include <plainroot/i18n/i18n.h>

#include <glib-unix.h>
#include <sys/timerfd.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdio>
#include <functional>
#include <utility>

namespace plainroot::panel {
namespace {

uint32_t bar_height(uint32_t width, uint32_t height) {
  return width < 1000 || height < 540 || width >= 1800 ? 48 : 32;
}
constexpr unsigned kFocusTimeoutMs = 2000;

}  // namespace

struct BarSurface {
  BarSurface(plainroot_toolkit_application *app, PanelSession *session,
             StatusNotifierHost *host)
      : application(app), session(session), tray_host(host), popup(app),
        title_tooltip(app), volume(session->audio_), network(app, session->network_, session->traffic_),
        profile(session->profiles_), session_menu(app, session->notifications_, session->notification_watch_,
                     session->preferences_, volume, network, profile, session->media_) {}

  ~BarSurface() {
    cancel_focus_timeout();
    title_tooltip.close();
    popup.close();
    session_menu.close();
    if (window != nullptr)
      plainroot_toolkit_window_destroy(window);
    if (context != nullptr) {
      plainroot_toolkit_application_unfollow_active_theme_v1(application, context);
      plainroot_ui_context_destroy(context);
    }
  }

  bool create(const plainroot_toolkit_output_v1 &output,
              const std::string &clock_text, const plainroot_toolkit_font_set *fonts) {
    output_name = output.name;
    width = output.width_logical;
    height = bar_height(output.width_logical, output.height_logical);
    set_menu_size(output.width_logical, output.height_logical);
    context = create_status_bar_context(plainroot_i18n_language_tag_v1(), fonts);
    if (context == nullptr || !view.build(context, clock_text,
        [](void *data, plainroot_ui_widget *) {
          auto &surface = *static_cast<BarSurface *>(data);
          try {
            surface.popup.close();
            surface.session_menu.close();
            surface.activate_after_keyboard([&surface] {
              surface.session_menu.stop_widget_editing();
            });
          } catch (...) {}
        }, this, [](void *data, plainroot_ui_widget *button) {
          auto &surface = *static_cast<BarSurface *>(data);
          try {
            const auto section = button == surface.view.battery_button ? SessionMenu::Status::battery
                : button == surface.view.keyboard_layout ? SessionMenu::Status::keyboard : SessionMenu::Status::time;
            surface.open_panel(button, SessionMenu::Page::status, section);
          } catch (...) {}
        }) ||
        !network.build(context, view.network, [](void *data, plainroot_ui_widget *button) {
          auto &surface = *static_cast<BarSurface *>(data);
          try {
            surface.open_panel(button, SessionMenu::Page::network);
          } catch (...) {}
        }, this) ||
        !profile.build(context, view.profile, [](void *data, plainroot_ui_widget *button) {
          auto &surface = *static_cast<BarSurface *>(data);
          try {
            surface.open_panel(button, SessionMenu::Page::power_profile);
          } catch (...) {}
        }, this) ||
        !volume.build(context, view.volume, [](void *data, plainroot_ui_widget *button) {
          auto &surface = *static_cast<BarSurface *>(data);
          try {
            surface.open_panel(button, SessionMenu::Page::audio);
          } catch (...) {}
        }, this) ||
        !session_menu.build(context, view.session_menu, view.notifications,
            [](void *data, plainroot_ui_widget *button) {
          auto &surface = *static_cast<BarSurface *>(data);
          try {
            surface.open_panel(button, SessionMenu::Page::notifications);
          } catch (...) {}
        }, [](void *data, SessionAction action) {
          auto &surface = *static_cast<BarSurface *>(data);
          try {
            surface.activate_after_keyboard([session = surface.session, action] {
              session->session_actions_.run(action, session->compositor_pid_);
            });
          } catch (...) {}
        }, [](void *data) {
          static_cast<BarSurface *>(data)->leave_keyboard();
        }, [](void *data, const PanelPreferences &preferences) {
          return static_cast<BarSurface *>(data)->session->change_preferences(preferences);
        }, this, output_name, output.output_id))
      return false;

    update_compact();
    clock_value = clock_text;
    session_menu.set_status(power_state, keyboard.full_name, clock_value);
    plainroot_toolkit_layer_window_options_v1 options{};
    options.struct_size = sizeof(options);
    options.output_id = output.output_id;
    options.namespace_name = "org.plainroot.Panel";
    options.layer = PLAINROOT_TOOLKIT_LAYER_TOP;
    options.anchors = PLAINROOT_TOOLKIT_LAYER_ANCHOR_TOP |
                      PLAINROOT_TOOLKIT_LAYER_ANCHOR_LEFT |
                      PLAINROOT_TOOLKIT_LAYER_ANCHOR_RIGHT;
    options.height = height;
    options.exclusive_zone = height;
    options.keyboard_interactivity = PLAINROOT_TOOLKIT_LAYER_KEYBOARD_NONE;
    options.ui_context = context;
    if (plainroot_ui_context_theme_color_v5(
            context, PLAINROOT_UI_COLOR_SURFACE_V3, options.clear_color) !=
        PLAINROOT_UI_RESULT_OK)
      return false;
    std::array<char, 512> error{};
    if (plainroot_toolkit_window_create_layer_v1(
            application, &options, nullptr, nullptr, &window, error.data(),
            error.size()) != PLAINROOT_TOOLKIT_RESULT_OK) {
      std::fprintf(stderr, "plainroot-panel: %s: %s\n", output.name, error.data());
      return false;
    }
    tray.set_window(window, context, view.tray, &popup, tray_host,
                    [](void *data, std::function<void()> action) {
                      auto &surface = *static_cast<BarSurface *>(data);
                      try {
                        surface.activate_after_keyboard(std::move(action));
                      } catch (...) {
                      }
                    }, this);
    tray.set_position(output.x, output.y);
    tray.resize(width);
    title_tooltip.attach(window, view.title, output.output_id, output.height_logical);
    if (plainroot_ui_label_set_overflow_tooltip_v1(view.title, 1) != PLAINROOT_UI_RESULT_OK ||
        plainroot_ui_context_set_overflow_tooltip_callback_v1(context,
            [](void *data, const plainroot_ui_widget *label, const char *text,
               uint32_t length, uint32_t pointer_triggered) {
              auto &tooltip = *static_cast<TitleTooltip *>(data);
              try {
                tooltip.request(text == nullptr ? std::string_view{}
                    : std::string_view(text, length), pointer_triggered != 0,
                    label != nullptr && pointer_triggered != 0);
              } catch (...) {
              }
            }, &title_tooltip) != PLAINROOT_UI_RESULT_OK)
      return false;
    const plainroot_toolkit_shortcut_v1 leave_shortcut{
        sizeof(leave_shortcut), "panel.leave-keyboard", nullptr,
        PLAINROOT_TOOLKIT_KEY_ESCAPE, 0, 0,
        [](void *data, plainroot_toolkit_application *, plainroot_toolkit_window *,
           const char *) { static_cast<BarSurface *>(data)->leave_keyboard(); },
        this};
    if (plainroot_toolkit_window_set_shortcuts_v1(window, &leave_shortcut, 1) !=
            PLAINROOT_TOOLKIT_RESULT_OK ||
        plainroot_toolkit_window_set_keyboard_focus_callback_v1(
            window, [](void *data, plainroot_toolkit_window *, uint32_t focused) {
              static_cast<BarSurface *>(data)->keyboard_focus_changed(focused != 0);
            }, this) != PLAINROOT_TOOLKIT_RESULT_OK)
      return false;
    if (plainroot_toolkit_window_set_ready_callback_v1(
            window, [](void *data, plainroot_toolkit_window *) {
              auto &surface = *static_cast<BarSurface *>(data);
              try {
                surface.tray.ready();
                surface.session_menu.bar_ready(surface.window);
              } catch (...) {
              }
            }, this) != PLAINROOT_TOOLKIT_RESULT_OK)
      return false;
    return plainroot_toolkit_window_set_resize_callback_v1(
        window, [](void *data, plainroot_toolkit_window *,
                   const plainroot_toolkit_window_state_v1 *state,
                   const plainroot_ui_rect_v1 *) {
          auto &surface = *static_cast<BarSurface *>(data);
          if (surface.width == state->width) return;
          const auto old_width = surface.width;
          surface.width = state->width;
          surface.title_tooltip.close();
          if (surface.popup.is_open(PanelPopup::Kind::workspace) &&
              (old_width < 600) != (surface.width < 600))
            surface.popup.close();
          try {
            surface.update_compact();
            surface.tray.resize(surface.width);
            if (surface.update_workspaces())
              plainroot_toolkit_window_request_redraw(surface.window);
            surface.popup.reposition_after_layout();
            surface.session_menu.reposition_after_layout();
          } catch (...) {
          }
        }, this) == PLAINROOT_TOOLKIT_RESULT_OK;
  }

  bool has_keyboard_action() const {
    return find_action() != nullptr;
  }

  void set_menu_size(uint32_t output_width, uint32_t output_height) {
    session_menu.set_available_size(output_width,
        output_height > height ? output_height - height : 0);
  }

  void open_panel(plainroot_ui_widget *button, SessionMenu::Page page,
                  SessionMenu::Status section = SessionMenu::Status::time) {
    popup.close();
    title_tooltip.close();
    session_menu.show(button, page, section);
  }

  void update_compact() {
    const bool compact = width < 440;
    view.set_compact(compact);
    network.set_compact(compact);
    for (auto *button : {session_menu.button(), session_menu.notification_button(), volume.button()})
      (void)plainroot_ui_widget_set_minimum_size_v1(button, height == 48 ? 48 : 36, height);
  }

  bool enter_keyboard() {
    if (pending_activation) return false;
    if (keyboard_active) return true;
    popup.close();
    session_menu.close();
    if (plainroot_toolkit_layer_window_set_keyboard_interactivity_v1(
            window, PLAINROOT_TOOLKIT_LAYER_KEYBOARD_EXCLUSIVE) !=
        PLAINROOT_TOOLKIT_RESULT_OK)
      return false;
    keyboard_active = true;
    start_focus_timeout();
    return true;
  }

  void start_focus_timeout() {
    cancel_focus_timeout();
    focus_timeout = g_timeout_add(kFocusTimeoutMs, [](gpointer data) -> gboolean {
      auto &surface = *static_cast<BarSurface *>(data);
      surface.focus_timeout = 0;
      surface.leave_keyboard();
      return G_SOURCE_REMOVE;
    }, this);
  }

  void leave_keyboard() {
    pending_activation = {};
    cancel_focus_timeout();
    release_keyboard();
  }

  void release_keyboard() {
    if (!keyboard_active) return;
    keyboard_active = false;
    restore_action_id = 0;
    title_tooltip.close();
    popup.close();
    session_menu.close();
    (void)plainroot_toolkit_layer_window_set_keyboard_interactivity_v1(
        window, PLAINROOT_TOOLKIT_LAYER_KEYBOARD_NONE);
  }

  void activate_after_keyboard(std::function<void()> action) {
    if (!keyboard_active) {
      if (!pending_activation) action();
      return;
    }
    pending_activation = std::move(action);
    start_focus_timeout();
    // A native menu restores focus to the bar when it unmaps. Once the
    // compositor has released the bar, send the activation to the other app
    // or the workspace provider through its separate connection.
    if (bar_focused) release_keyboard();
  }

  void keyboard_focus_changed(bool focused) {
    bar_focused = focused;
    if (pending_activation) {
      if (focused && keyboard_active)
        release_keyboard();
      else if (!focused && !keyboard_active) {
        cancel_focus_timeout();
        auto action = std::exchange(pending_activation, {});
        try { action(); } catch (...) {}
      }
      return;
    }
    if (!keyboard_active) return;
    cancel_focus_timeout();
    if (!focused) {
      const auto *anchor = popup.anchor();
      if (anchor == nullptr) anchor = session_menu.anchor();
      if (anchor != nullptr)
        (void)plainroot_ui_widget_get_accessibility_id_v1(anchor, &restore_action_id);
      else
        leave_keyboard();
      return;
    }
    auto *action = find_action(std::exchange(restore_action_id, 0));
    if (action == nullptr) action = find_action();
    if (action == nullptr || plainroot_ui_widget_accessibility_perform_action_v1(
            action, PLAINROOT_UI_ACCESSIBILITY_ACTION_FOCUS) != PLAINROOT_UI_RESULT_OK) {
      leave_keyboard();
      return;
    }
    (void)plainroot_toolkit_window_request_redraw(window);
  }

  void cancel_focus_timeout() {
    if (focus_timeout != 0) g_source_remove(focus_timeout);
    focus_timeout = 0;
  }

  plainroot_ui_widget *find_action(uint64_t id = 0) const {
    for (const auto *group : {view.edit_actions, view.workspaces, view.tray, view.volume}) {
      uint8_t visible = 0;
      if (plainroot_ui_widget_get_visible_v1(group, &visible) != PLAINROOT_UI_RESULT_OK ||
          !visible)
        continue;
      size_t count = 0;
      (void)plainroot_ui_widget_accessibility_child_count_v1(group, &count);
      for (size_t index = 0; index < count; ++index) {
        const plainroot_ui_widget *widget = nullptr;
        if (plainroot_ui_widget_accessibility_child_at_v1(group, index, &widget) !=
                PLAINROOT_UI_RESULT_OK || widget == nullptr)
          continue;
        plainroot_ui_accessibility_info_v1 info{};
        info.struct_size = sizeof(info);
        if (plainroot_ui_widget_accessibility_v1(widget, &info) != PLAINROOT_UI_RESULT_OK ||
            (info.state & PLAINROOT_UI_WIDGET_STATE_DISABLED) != 0)
          continue;
        uint64_t candidate_id = 0;
        if (id == 0 ||
            (plainroot_ui_widget_get_accessibility_id_v1(widget, &candidate_id) ==
                 PLAINROOT_UI_RESULT_OK && candidate_id == id))
          return const_cast<plainroot_ui_widget *>(widget);
      }
    }
    uint64_t title_id = 0;
    uint32_t needs_tooltip = 0;
    if ((id == 0 || (plainroot_ui_widget_get_accessibility_id_v1(view.title, &title_id) ==
                      PLAINROOT_UI_RESULT_OK && title_id == id)) &&
        plainroot_ui_label_get_overflow_tooltip_needed_v1(view.title, &needs_tooltip) ==
            PLAINROOT_UI_RESULT_OK && needs_tooltip)
      return view.title;
    uint8_t profile_visible = 0;
    (void)plainroot_ui_widget_get_visible_v1(view.profile, &profile_visible);
    uint8_t battery_visible = 0, keyboard_visible = 0;
    (void)plainroot_ui_widget_get_visible_v1(view.power, &battery_visible);
    (void)plainroot_ui_widget_get_visible_v1(view.keyboard_layout, &keyboard_visible);
    for (auto *button : {session_menu.notification_button(), network.button(),
                         profile_visible ? profile.button() : nullptr,
                         battery_visible ? view.battery_button : nullptr,
                         keyboard_visible ? view.keyboard_layout : nullptr,
                         view.clock, session_menu.button()}) {
      if (!button) continue;
      uint64_t button_id = 0;
      if (id == 0 || (plainroot_ui_widget_get_accessibility_id_v1(button, &button_id) ==
                          PLAINROOT_UI_RESULT_OK && button_id == id))
        return button;
    }
    return nullptr;
  }

  void set_compositor(const CompositorState &snapshot) {
    const auto found = snapshot.outputs.find(output_name);
    const CompositorOutput empty;
    const auto &next = found == snapshot.outputs.end() ? empty : found->second;
    const bool edit_changed = snapshot.widget_editing != widget_editing;
    const bool workspaces_changed = next.workspaces != compositor.workspaces ||
                                    next.active_workspace != compositor.active_workspace;
    const bool title_changed = next.active_title != compositor.active_title;
    const bool keyboard_changed = snapshot.keyboard_layout != keyboard;
    if (!edit_changed && !workspaces_changed && !title_changed && !keyboard_changed) return;

    if ((edit_changed || workspaces_changed) && popup.is_open(PanelPopup::Kind::workspace))
      popup.close();
    if (title_changed) title_tooltip.close();
    const bool visible_keyboard_changed = snapshot.keyboard_layout.short_name != keyboard.short_name;
    compositor = next;
    keyboard = snapshot.keyboard_layout;
    widget_editing = snapshot.widget_editing;
    bool redraw = false;
    if (title_changed) redraw |= view.set_title(compositor.active_title);
    if (keyboard_changed) {
      session_menu.set_status(power_state, keyboard.full_name, clock_value);
      const bool updated = view.set_keyboard_label(keyboard.short_name, keyboard.full_name);
      redraw |= updated && visible_keyboard_changed;
    }
    if (edit_changed || (workspaces_changed && !widget_editing)) redraw |= update_workspaces();
    if (redraw) plainroot_toolkit_window_request_redraw(window);
  }

  bool update_workspaces() {
    if (!view.set_widget_editing(widget_editing, width)) return false;
    if (widget_editing) return true;
    return workspace_strip.update(context, view.workspaces, compositor, width,
        [](void *data, const Workspace &workspace) {
          auto &surface = *static_cast<BarSurface *>(data);
          try {
            surface.activate_workspace(workspace);
          } catch (...) {
          }
        }, this, [](void *data, plainroot_ui_widget *anchor) {
          try {
            static_cast<BarSurface *>(data)->show_workspaces(anchor);
          } catch (...) {
          }
        }, session->preferences_.workspaces);
  }

  void show_workspaces(plainroot_ui_widget *anchor) {
    title_tooltip.close();
    session_menu.close();
    auto workspaces = compositor.workspaces;
    std::vector<PanelPopup::Entry> entries;
    entries.reserve(workspaces.size());
    for (const auto &workspace : workspaces) {
      const bool active = compositor.active_workspace &&
          workspace.same_workspace(*compositor.active_workspace);
      entries.push_back({.label = workspace_label(workspace, session->preferences_.workspaces), .checked = active,
                         .enabled = workspace.activatable});
    }
    popup.show(PanelPopup::Kind::workspace, window, anchor, std::move(entries),
        [this, workspaces = std::move(workspaces)](size_t index) {
          activate_workspace(workspaces.at(index));
        }, true);
  }

  void activate_workspace(const Workspace &workspace) {
    if (widget_editing || !workspace.activatable) return;
    activate_after_keyboard([session = session, workspace] {
      session->activate_workspace(workspace);
    });
  }

  void set_power(PowerState state) {
    power_state = state;
    session_menu.set_status(power_state, keyboard.full_name, clock_value);
    if (view.set_power(state)) plainroot_toolkit_window_request_redraw(window);
  }

  void set_audio(const AudioLevels &levels) {
    if (volume.update(levels)) plainroot_toolkit_window_request_redraw(window);
    session_menu.audio_changed();
  }

  void set_tray(const std::vector<TrayItem> &items) {
    tray.update(items);
  }

  void set_clock(const std::string &text) {
    clock_value = text;
    session_menu.set_status(power_state, keyboard.full_name, clock_value);
    if (plainroot_ui_widget_set_text_v1(
            view.clock, text.data(), static_cast<uint32_t>(text.size())) ==
        PLAINROOT_UI_RESULT_OK)
      plainroot_toolkit_window_request_redraw(window);
  }

  plainroot_toolkit_application *application;
  PanelSession *session;
  StatusNotifierHost *tray_host;
  plainroot_toolkit_window *window = nullptr;
  plainroot_ui_context *context = nullptr;
  StatusBarView view;
  PanelPopup popup;
  TitleTooltip title_tooltip;
  VolumeControl volume;
  NetworkControl network;
  PowerProfileControl profile;
  SessionMenu session_menu;
  TrayStrip tray;
  WorkspaceStrip workspace_strip;
  CompositorOutput compositor;
  PowerState power_state;
  std::string clock_value;
  uint32_t height = 0;
  KeyboardLayout keyboard;
  std::string output_name;
  uint32_t width = 0;
  unsigned focus_timeout = 0;
  std::function<void()> pending_activation;
  uint64_t restore_action_id = 0;
  bool widget_editing = false;
  bool keyboard_active = false;
  bool bar_focused = false;
};

PanelSession::PanelSession(plainroot_toolkit_application *application,
                           const PanelConfiguration &configuration)
    : application_(application), configuration_(configuration),
      hyprland_([](void *data, CompositorState state) {
        static_cast<PanelSession *>(data)->update_compositor(std::move(state));
      }, this),
      wayland_([](void *data, CompositorState state) {
        static_cast<PanelSession *>(data)->update_compositor(std::move(state));
      }, this),
      upower_([](void *data, PowerState state) {
        static_cast<PanelSession *>(data)->update_power(state);
      }, this),
      audio_([](void *data, const AudioLevels &levels) {
        static_cast<PanelSession *>(data)->update_audio(levels);
      }, this),
      network_([](void *data) {
        for (const auto &[id, surface] : static_cast<PanelSession *>(data)->surfaces_) {
          surface->network.sync_bar();
          plainroot_toolkit_window_request_redraw(surface->window);
          surface->session_menu.network_changed();
        }
      }, this),
      profiles_([](void *data) {
        for (const auto &[id, surface] : static_cast<PanelSession *>(data)->surfaces_) {
          surface->profile.sync_bar();
          plainroot_toolkit_window_request_redraw(surface->window);
          surface->session_menu.power_profile_changed();
        }
      }, this),
      media_([](void *data) {
        for (const auto &[id, surface] : static_cast<PanelSession *>(data)->surfaces_)
          surface->session_menu.media_changed();
      }, this),
      tray_host_([](void *data, const std::vector<TrayItem> &items) {
        static_cast<PanelSession *>(data)->update_tray(items);
      }, this) {}

PanelSession::~PanelSession() {
  if (traffic_source_) g_source_remove(traffic_source_);
  surfaces_.clear();
  plainroot_notification_history_watch_destroy_v1(notification_watch_);
  plainroot_toolkit_application_set_outputs_changed_callback_v1(
      application_, nullptr, nullptr);
  if (clock_source_ != 0) g_source_remove(clock_source_);
  if (clock_fd_ >= 0) close(clock_fd_);
}

bool PanelSession::start() {
  notification_watch_ = plainroot_notification_history_watch_create_v6(
      [](void *data, const plainroot_notification_history_entry_v6 *entries, size_t count) {
        try {
          static_cast<PanelSession *>(data)->update_notifications(entries, count);
        } catch (...) {
        }
      }, this);
  clock_fd_ = timerfd_create(CLOCK_REALTIME, TFD_CLOEXEC | TFD_NONBLOCK);
  if (clock_fd_ < 0 || !update_clock() || !reconcile_outputs(true))
    return false;

  clock_source_ = g_unix_fd_add(
      clock_fd_, static_cast<GIOCondition>(G_IO_IN | G_IO_ERR | G_IO_HUP),
      [](int fd, GIOCondition condition, gpointer data) -> gboolean {
        auto &session = *static_cast<PanelSession *>(data);
        uint64_t expirations = 0;
        const ssize_t bytes = read(fd, &expirations, sizeof(expirations));
        if ((condition & (G_IO_ERR | G_IO_HUP)) == 0) {
          if (bytes < 0 && (errno == EAGAIN || errno == EINTR))
            return G_SOURCE_CONTINUE;
          if (bytes == sizeof(expirations) ||
              (bytes < 0 && errno == ECANCELED)) {
            try {
              if (session.update_clock()) return G_SOURCE_CONTINUE;
            } catch (...) {
            }
          }
        }
        session.clock_source_ = 0;
        session.fail();
        return G_SOURCE_REMOVE;
      }, this);

  wayland_.start();
  compositor_pid_ = wayland_.compositor_pid();
  const auto instance = hyprland_instance_path();
  use_hyprland_ = hyprland_matches_compositor(instance, compositor_pid_) &&
      hyprland_.start(instance);
  if (use_hyprland_) wayland_.stop();
  upower_.start();
  audio_.start();
  network_.start();
  profiles_.start();
  media_.start();
  tray_watcher_.start();
  control_.start([](void *data, std::string_view output) {
    return static_cast<PanelSession *>(data)->focus_bar(output);
  }, this);
  return clock_source_ != 0 &&
         plainroot_toolkit_application_set_outputs_changed_callback_v1(
             application_,
             [](void *data, plainroot_toolkit_application *) {
               auto &session = *static_cast<PanelSession *>(data);
               if (!session.reconcile_outputs()) session.fail();
             },
             this) == PLAINROOT_TOOLKIT_RESULT_OK;
}

int PanelSession::focus_bar(std::string_view output) {
  if (surfaces_.empty()) return -ENODEV;
  const auto preferred = output.empty() ? std::string_view(compositor_.focused_output) : output;
  auto target = std::ranges::find_if(surfaces_, [&](const auto &entry) {
    return entry.second->output_name == preferred;
  });
  if (target == surfaces_.end()) {
    if (!output.empty()) return -ENODEV;
    target = surfaces_.begin();
  }
  if (!target->second->has_keyboard_action()) return -ENODATA;
  for (const auto &entry : surfaces_)
    if (entry.first != target->first) entry.second->leave_keyboard();
  return target->second->enter_keyboard() ? 0 : -EAGAIN;
}

void PanelSession::fail() {
  failed_ = true;
  plainroot_toolkit_application_quit(application_);
}

void PanelSession::update_compositor(CompositorState state) {
  compositor_ = std::move(state);
  for (const auto &[id, surface] : surfaces_)
    surface->set_compositor(compositor_);
}

void PanelSession::activate_workspace(const Workspace &workspace) {
  if (use_hyprland_)
    hyprland_.activate_workspace(workspace);
  else
    wayland_.activate_workspace(workspace);
}

void PanelSession::update_power(PowerState state) {
  power_ = state;
  for (const auto &[id, surface] : surfaces_)
    surface->set_power(state);
}

void PanelSession::update_audio(const AudioLevels &levels) {
  audio_levels_ = levels;
  for (const auto &[id, surface] : surfaces_)
    surface->set_audio(audio_levels_);
}

void PanelSession::update_tray(const std::vector<TrayItem> &items) {
  auto next = items;
  for (auto &item : next) {
    if (item.icon || item.icon_name.empty()) continue;
    const auto cached = std::ranges::find(tray_items_, item.address, &TrayItem::address);
    if (cached != tray_items_.end() && cached->resolved_icon_name &&
        cached->icon_name == item.icon_name &&
        cached->icon_theme_path == item.icon_theme_path)
      item.icon = cached->icon;
    else
      item.icon = load_tray_icon(item);
    item.resolved_icon_name = true;
  }
  tray_items_ = std::move(next);
  for (const auto &[id, surface] : surfaces_)
    surface->set_tray(tray_items_);
}

void PanelSession::update_notifications(const plainroot_notification_history_entry_v6 *entries,
                                        size_t count) {
  std::vector<NotificationEntry> next;
  next.reserve(count);
  for (size_t index = 0; index < count; ++index) {
    const auto &snapshot = entries[index].base;
    const auto &entry = snapshot.base.base;
    std::shared_ptr<const NotificationIcon> icon;
    if (entry.icon.rgba != nullptr) {
      const auto &pixels = entry.icon;
      const std::span rgba(pixels.rgba, size_t(pixels.width) * pixels.height * 4);
      const auto previous = std::ranges::find(notifications_, entry.base.id, &NotificationEntry::id);
      if (previous != notifications_.end() && previous->icon &&
          previous->icon->width == pixels.width && previous->icon->height == pixels.height &&
          std::ranges::equal(previous->icon->rgba, rgba)) {
        icon = previous->icon;
      } else {
        icon = std::make_shared<NotificationIcon>(NotificationIcon{
            pixels.width, pixels.height, {rgba.begin(), rgba.end()}});
      }
    }
    auto &item = next.emplace_back(NotificationEntry{
        entry.base.id, entry.base.summary, entry.base.body, entry.base.urgency,
        std::move(icon), snapshot.base.application, {}, snapshot.action_icons != 0,
        entries[index].timestamp, entries[index].style, entries[index].unread != 0,
        snapshot.base.category, snapshot.base.desktop_entry});
    item.actions.reserve(snapshot.action_count);
    for (size_t index = 0; index < snapshot.action_count; ++index)
      item.actions.push_back({snapshot.actions[index].key, snapshot.actions[index].label});
  }
  if (next == notifications_) return;
  notifications_ = std::move(next);
  for (const auto &[id, surface] : surfaces_)
    surface->session_menu.notifications_changed(surface->window);
}

bool PanelSession::apply_theme(const PanelPreferences &preferences) {
  constexpr std::array variants{PLAINROOT_TOOLKIT_THEME_VARIANT_FOLLOW_ACTIVE,
                                PLAINROOT_TOOLKIT_THEME_VARIANT_LIGHT,
                                PLAINROOT_TOOLKIT_THEME_VARIANT_DARK};
  std::array<char, 512> error{};
  if (plainroot_toolkit_application_set_theme_selection_v1(
          application_, preferences.theme_id.c_str(), variants[static_cast<size_t>(preferences.theme)],
          error.data(), error.size()) ==
      PLAINROOT_TOOLKIT_RESULT_OK)
    return true;
  std::fprintf(stderr, "plainroot-panel: unable to apply the panel theme: %s\n", error.data());
  return false;
}

bool PanelSession::change_preferences(const PanelPreferences &next) {
  const auto previous = preferences_;
  if (next == previous) return true;
  const bool theme_changed = next.theme != previous.theme || next.theme_id != previous.theme_id;
  if (theme_changed && !apply_theme(next)) return false;
  if (!save_panel_preferences(preferences_path_, next)) {
    if (theme_changed) (void)apply_theme(previous);
    std::fprintf(stderr, "plainroot-panel: unable to save %s\n", preferences_path_.c_str());
    return false;
  }
  preferences_ = next;
  if (theme_changed) restore_theme_ = false;
  if ((next.twelve_hour_clock != previous.twelve_hour_clock ||
       next.show_seconds != previous.show_seconds) && !update_clock())
    fail();
  for (const auto &[id, surface] : surfaces_) {
    if (next.workspaces != previous.workspaces) {
      if (surface->popup.is_open(PanelPopup::Kind::workspace)) surface->popup.close();
      if (surface->update_workspaces())
        plainroot_toolkit_window_request_redraw(surface->window);
    }
    surface->session_menu.preferences_changed();
  }
  return true;
}

bool PanelSession::update_clock() {
  plainroot_core_instant_v1 instant{sizeof(instant), 0, 0};
  if (plainroot_core_datetime_now_v1(&instant) != PLAINROOT_CORE_DATETIME_OK)
    return false;
  plainroot_core_time_zone *raw_zone = nullptr;
  plainroot_core_zoned_datetime_v1 local{};
  local.struct_size = sizeof(local);
  const auto zone_result = plainroot_core_time_zone_local_v1(&raw_zone);
  const auto zone = std::unique_ptr<plainroot_core_time_zone,
      decltype(&plainroot_core_time_zone_release_v1)>(
      raw_zone, plainroot_core_time_zone_release_v1);
  const bool valid_time = zone_result == PLAINROOT_CORE_DATETIME_OK &&
      plainroot_core_time_zone_to_local_v1(zone.get(), &instant, &local) ==
          PLAINROOT_CORE_DATETIME_OK;

  std::string text;
  if (valid_time)
    text = panel_clock_text(local.local.time.hour, local.local.time.minute,
                            local.local.time.second, preferences_);
  if (text != clock_text_) {
    clock_text_ = std::move(text);
    for (const auto &[id, surface] : surfaces_) surface->set_clock(clock_text_);
  }

  const auto second = valid_time ? local.local.time.second : 0U;
  itimerspec timer{};
  timer.it_value.tv_sec = instant.unix_seconds + (preferences_.show_seconds ? 1 : 60 - second);
  return timerfd_settime(clock_fd_, TFD_TIMER_ABSTIME | TFD_TIMER_CANCEL_ON_SET,
                         &timer, nullptr) == 0;
}

bool PanelSession::reconcile_outputs(bool prepare_popups) {
  const auto count = plainroot_toolkit_application_output_count_v1(application_);
  std::vector<plainroot_toolkit_output_v1> outputs(count);
  for (size_t index = 0; index < count; ++index) {
    auto &output = outputs[index];
    output.struct_size = sizeof(output);
    if (plainroot_toolkit_application_get_output_v1(
            application_, index, &output) != PLAINROOT_TOOLKIT_RESULT_OK)
      return false;
  }
  // Crossing a height class needs a new exclusive zone on the layer surface.
  for (const auto &output : outputs) {
    const auto surface = surfaces_.find(output.output_id);
    if (surface != surfaces_.end() &&
        surface->second->height != bar_height(output.width_logical, output.height_logical))
      surfaces_.erase(surface);
  }
  StatusBarFonts regular_fonts(nullptr, plainroot_toolkit_font_set_destroy);
  if (!reconcile_output_surfaces(
          configuration_, outputs, surfaces_,
          [&](const auto &output) -> std::unique_ptr<BarSurface> {
            const auto *language = plainroot_i18n_language_tag_v1();
            if (prepare_popups && !regular_fonts) regular_fonts = resolve_status_bar_fonts(language);
            auto surface =
                std::make_unique<BarSurface>(application_, this, &tray_host_);
            if (!surface->create(output, clock_text_, regular_fonts.get())) return nullptr;
            if (prepare_popups) {
              // Resolve fonts before entering the event loop to keep first clicks cheap.
              (void)surface->session_menu.prepare(regular_fonts.get());
              (void)surface->popup.prepare(regular_fonts.get());
              (void)surface->title_tooltip.prepare(regular_fonts.get());
            }
            surface->set_compositor(compositor_);
            surface->set_power(power_);
            surface->set_audio(audio_levels_);
            surface->network.sync_bar();
            surface->network.sync_traffic();
            surface->set_tray(tray_items_);
            return surface;
          },
          [](BarSurface &surface, const auto &output) {
            surface.tray.set_position(output.x, output.y);
            surface.title_tooltip.set_output_height(output.height_logical);
            surface.set_menu_size(output.width_logical, output.height_logical);
          }))
    return false;
  if (surfaces_.empty()) {
    if (traffic_source_) g_source_remove(std::exchange(traffic_source_, 0));
    traffic_ = {};
    tray_host_.stop();
  } else {
    if (!traffic_source_) {
      traffic_.update(system_info::sample_network());
      traffic_source_ = g_timeout_add_seconds(1, [](gpointer data) -> gboolean {
        auto &session = *static_cast<PanelSession *>(data);
        if (session.traffic_.update(system_info::sample_network())) {
          for (const auto &[id, surface] : session.surfaces_) {
            surface->network.sync_traffic();
            plainroot_toolkit_window_request_redraw(surface->window);
          }
        }
        return G_SOURCE_CONTINUE;
      }, this);
    }
    if (restore_theme_) {
      if (!apply_theme(preferences_) && !preferences_.theme_id.empty()) {
        preferences_.theme_id.clear();
        (void)apply_theme(preferences_);
      }
      restore_theme_ = false;
    }
    tray_host_.start();
  }
  return true;
}

}  // namespace plainroot::panel
