#include "panel_session.hpp"
#include "status_bar_view.hpp"
#include "workspace_strip.hpp"
#include "tray_strip.hpp"
#include "tray_icon_lookup.hpp"
#include "panel_popup.hpp"

#include <plainroot/core/datetime.h>
#include <plainroot/i18n/i18n.h>

#include <glib-unix.h>
#include <sys/timerfd.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdio>
#include <utility>

namespace plainroot::panel {
namespace {

constexpr uint32_t kBarHeight = 36;

bool layer_popups_enabled() {
  return g_strcmp0(g_getenv("PLAINROOT_PANEL_LAYER_POPUPS"), "1") == 0;
}

std::string clock_field(unsigned value) {
  std::array<char, 24> text{};
  size_t length = 0;
  if (plainroot_i18n_format_number_for_tag_v1(nullptr, value, 2, 0, 0, 0,
          text.data(), text.size(), &length) == PLAINROOT_I18N_RESULT_OK)
    return {text.data(), length};
  std::snprintf(text.data(), text.size(), "%02u", value);
  return text.data();
}

}  // namespace

struct BarSurface {
  BarSurface(plainroot_toolkit_application *app, HyprlandProvider *provider,
             StatusNotifierHost *host)
      : application(app), hyprland(provider), tray_host(host), popup(app) {}

  ~BarSurface() {
    popup.close();
    if (window != nullptr)
      plainroot_toolkit_window_destroy(window);
    if (context != nullptr) {
      plainroot_toolkit_application_unfollow_active_theme_v1(application, context);
      plainroot_ui_context_destroy(context);
    }
  }

  bool create(const plainroot_toolkit_output_v1 &output,
              const std::string &clock_text) {
    output_name = output.name;
    width = output.width_logical;
    context = create_status_bar_context(plainroot_i18n_language_tag_v1());
    if (context == nullptr || !view.build(context, clock_text)) return false;

    plainroot_toolkit_layer_window_options_v1 options{};
    options.struct_size = sizeof(options);
    options.output_id = output.output_id;
    options.namespace_name = "org.plainroot.Panel";
    options.layer = PLAINROOT_TOOLKIT_LAYER_TOP;
    options.anchors = PLAINROOT_TOOLKIT_LAYER_ANCHOR_TOP |
                      PLAINROOT_TOOLKIT_LAYER_ANCHOR_LEFT |
                      PLAINROOT_TOOLKIT_LAYER_ANCHOR_RIGHT;
    options.height = kBarHeight;
    options.exclusive_zone = kBarHeight;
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
    tray.set_window(window, context, view.tray, tray_host,
                    layer_popups ? &popup : nullptr);
    tray.set_position(output.x, output.y);
    tray.resize(width);
    if (plainroot_toolkit_window_set_ready_callback_v1(
            window, [](void *data, plainroot_toolkit_window *) {
              auto &surface = *static_cast<BarSurface *>(data);
              try {
                surface.tray.ready();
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
          if (surface.popup.is_open(PanelPopup::Kind::workspace) &&
              (old_width < 600) != (surface.width < 600))
            surface.popup.close();
          try {
            surface.tray.resize(surface.width);
            if (surface.update_workspaces())
              plainroot_toolkit_window_request_redraw(surface.window);
            surface.popup.reposition_after_layout();
          } catch (...) {
          }
        }, this) == PLAINROOT_TOOLKIT_RESULT_OK;
  }

  void set_compositor(const CompositorState &snapshot) {
    const auto found = snapshot.outputs.find(output_name);
    const CompositorOutput empty;
    const auto &next = found == snapshot.outputs.end() ? empty : found->second;
    if (next == compositor && snapshot.keyboard_layout == keyboard) return;
    if (popup.is_open(PanelPopup::Kind::workspace) &&
        (next.workspaces != compositor.workspaces ||
         next.active_workspace != compositor.active_workspace))
      popup.close();
    compositor = next;
    keyboard = snapshot.keyboard_layout;
    if (view.set_compositor_labels(compositor.active_title,
                                   keyboard.short_name, keyboard.full_name) &&
        update_workspaces())
      plainroot_toolkit_window_request_redraw(window);
  }

  bool update_workspaces() {
    return workspace_strip.update(context, view.workspaces, compositor, width,
        [](void *data, const Workspace &workspace) {
          auto &surface = *static_cast<BarSurface *>(data);
          try {
            surface.hyprland->activate_workspace(workspace);
          } catch (...) {
          }
        }, this, layer_popups ? +[](void *data, plainroot_ui_widget *anchor) {
          try {
            static_cast<BarSurface *>(data)->show_workspaces(anchor);
          } catch (...) {
          }
        } : nullptr);
  }

  void show_workspaces(plainroot_ui_widget *anchor) {
    auto workspaces = compositor.workspaces;
    std::vector<PanelPopup::Entry> entries;
    entries.reserve(workspaces.size());
    for (const auto &workspace : workspaces) {
      const bool active = compositor.active_workspace &&
          workspace.id == compositor.active_workspace->id;
      entries.push_back({workspace_label(workspace), active});
    }
    popup.show(PanelPopup::Kind::workspace, window, anchor, std::move(entries),
        [this, workspaces = std::move(workspaces)](size_t index) {
          hyprland->activate_workspace(workspaces.at(index));
        }, true);
  }

  void set_power(PowerState state) {
    if (view.set_power(state))
      plainroot_toolkit_window_request_redraw(window);
  }

  void set_tray(const std::vector<TrayItem> &items) {
    tray.update(items);
  }

  void set_clock(const std::string &text) {
    if (plainroot_ui_widget_set_text_v1(
            view.clock, text.data(), static_cast<uint32_t>(text.size())) ==
        PLAINROOT_UI_RESULT_OK)
      plainroot_toolkit_window_request_redraw(window);
  }

  plainroot_toolkit_application *application;
  HyprlandProvider *hyprland;
  StatusNotifierHost *tray_host;
  plainroot_toolkit_window *window = nullptr;
  plainroot_ui_context *context = nullptr;
  StatusBarView view;
  PanelPopup popup;
  TrayStrip tray;
  WorkspaceStrip workspace_strip;
  CompositorOutput compositor;
  KeyboardLayout keyboard;
  std::string output_name;
  uint32_t width = 0;
  const bool layer_popups = layer_popups_enabled();
};

PanelSession::PanelSession(plainroot_toolkit_application *application,
                           const PanelConfiguration &configuration)
    : application_(application), configuration_(configuration),
      hyprland_([](void *data, CompositorState state) {
        static_cast<PanelSession *>(data)->update_compositor(std::move(state));
      }, this),
      upower_([](void *data, PowerState state) {
        static_cast<PanelSession *>(data)->update_power(state);
      }, this),
      tray_host_([](void *data, const std::vector<TrayItem> &items) {
        static_cast<PanelSession *>(data)->update_tray(items);
      }, this) {}

PanelSession::~PanelSession() {
  plainroot_toolkit_application_set_outputs_changed_callback_v1(
      application_, nullptr, nullptr);
  if (clock_source_ != 0) g_source_remove(clock_source_);
  if (clock_fd_ >= 0) close(clock_fd_);
}

bool PanelSession::start() {
  clock_fd_ = timerfd_create(CLOCK_REALTIME, TFD_CLOEXEC | TFD_NONBLOCK);
  if (clock_fd_ < 0 || !update_clock() || !reconcile_outputs())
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

  const auto instance = hyprland_instance_path();
  if (!instance.empty()) hyprland_.start(instance);
  upower_.start();
  tray_watcher_.start();
  return clock_source_ != 0 &&
         plainroot_toolkit_application_set_outputs_changed_callback_v1(
             application_,
             [](void *data, plainroot_toolkit_application *) {
               auto &session = *static_cast<PanelSession *>(data);
               if (!session.reconcile_outputs()) session.fail();
             },
             this) == PLAINROOT_TOOLKIT_RESULT_OK;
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

void PanelSession::update_power(PowerState state) {
  power_ = state;
  for (const auto &[id, surface] : surfaces_)
    surface->set_power(state);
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
    text = clock_field(local.local.time.hour) + ":" +
           clock_field(local.local.time.minute);
  if (text != clock_text_) {
    clock_text_ = std::move(text);
    for (const auto &[id, surface] : surfaces_) surface->set_clock(clock_text_);
  }

  const auto second = valid_time ? local.local.time.second : 0U;
  itimerspec timer{};
  timer.it_value.tv_sec = instant.unix_seconds + 60 - second;
  return timerfd_settime(clock_fd_, TFD_TIMER_ABSTIME | TFD_TIMER_CANCEL_ON_SET,
                         &timer, nullptr) == 0;
}

bool PanelSession::reconcile_outputs() {
  std::map<uint64_t, plainroot_toolkit_output_v1> eligible;
  const auto count = plainroot_toolkit_application_output_count_v1(application_);
  for (size_t index = 0; index < count; ++index) {
    plainroot_toolkit_output_v1 output{};
    output.struct_size = sizeof(output);
    if (plainroot_toolkit_application_get_output_v1(
            application_, index, &output) != PLAINROOT_TOOLKIT_RESULT_OK)
      return false;
    if (configuration_.matches(output.name))
      eligible.emplace(output.output_id, output);
  }
  std::erase_if(surfaces_, [&eligible](const auto &entry) {
    return !eligible.contains(entry.first);
  });
  for (const auto &[id, output] : eligible) {
    if (const auto old = surfaces_.find(id); old != surfaces_.end()) {
      old->second->tray.set_position(output.x, output.y);
      continue;
    }
    auto surface = std::make_unique<BarSurface>(application_, &hyprland_, &tray_host_);
    if (!surface->create(output, clock_text_)) return false;
    surface->set_compositor(compositor_);
    surface->set_power(power_);
    surface->set_tray(tray_items_);
    surfaces_.emplace(id, std::move(surface));
  }
  if (surfaces_.empty())
    tray_host_.stop();
  else
    tray_host_.start();
  return true;
}

}  // namespace plainroot::panel
