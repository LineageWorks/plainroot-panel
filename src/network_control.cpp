#include "network_control.hpp"

#include <plainroot/i18n/i18n.h>
#include <plainroot/ui/style.h>
#include <sys/mman.h>
#include <unistd.h>

#include <string_view>

namespace plainroot::panel {
namespace {
const char *_(const char *message) {
  return plainroot_i18n_gettext_v1("plainroot-panel", message);
}

std::string_view status(const NetworkState &state) {
  if (state.routed) return state.wireless_connection ? _("Wi-Fi connected") : _("Network connected");
  return state.addresses.empty() ? _("Network disconnected") : _("Local network only");
}

bool add(plainroot_ui_widget *parent, plainroot_ui_widget *child) {
  return plainroot_ui_widget_add_child_v1(parent, child) == PLAINROOT_UI_RESULT_OK;
}

void set_text(plainroot_ui_widget *widget, std::string_view text) {
  plainroot_ui_widget_set_text_v1(widget, text.data(), text.size());
}
} // namespace

void NetworkControl::draw_icon(render::Canvas2D &canvas, float x, float y, render::Color color,
                               bool wireless, bool connected) {
  if (wireless) {
    for (const float radius : {10.f, 6.f}) {
      render::Path arc;
      arc.move_to({x + 12 - radius, y + 19 - radius})
          .quadratic_to({x + 12, y + 18 - radius * 2}, {x + 12 + radius, y + 19 - radius});
      canvas.stroke_path(arc, color, 2);
    }
    canvas.fill_ellipse({x + 10, y + 16, 4, 4}, color);
  } else {
    canvas.fill_rect({x + 7, y + 3, 10, 7}, color, 1);
    canvas.stroke_line({x + 12, y + 10}, {x + 12, y + 14}, color, 2);
    canvas.stroke_line({x + 5, y + 14}, {x + 19, y + 14}, color, 2);
    for (float left : {3.f, 17.f})
      canvas.fill_rect({x + left, y + 14, 4, 5}, color, 1);
  }
  if (!connected) canvas.stroke_line({x + 2, y + 3}, {x + 22, y + 22}, color, 2);
}

bool NetworkControl::build(plainroot_ui_context *context, plainroot_ui_widget *group,
                           plainroot_ui_button_activated_fn open, void *data) {
  bar_context_ = context;
  open_ = open;
  data_ = data;
  button_ = plainroot_ui_button_create_v1(context, "", 0, 0, [](void *data, plainroot_ui_widget *button) {
    auto &view = *static_cast<NetworkControl *>(data);
    view.open_(view.data_, button);
  }, this);
  return button_ && add(group, button_) &&
      plainroot_ui_widget_set_minimum_size_v1(button_, 40, 0) == PLAINROOT_UI_RESULT_OK &&
      plainroot_ui_button_set_style_v1(button_, PLAINROOT_UI_BUTTON_STYLE_FLAT) == PLAINROOT_UI_RESULT_OK &&
      plainroot_ui_widget_set_style_classes_v1(button_, "panel-action-icon", 17) == PLAINROOT_UI_RESULT_OK &&
      plainroot_ui_widget_set_render_callback_v1(button_, [](void *data, const plainroot_ui_rect_v1 *bounds,
          const plainroot_ui_theme_v1 *, plainroot_render_command_list_v2 *commands) -> int {
        const auto &view = *static_cast<NetworkControl *>(data);
        const auto &state = view.provider_.state();
        render::Canvas2D canvas(commands, {bounds->x, bounds->y, bounds->width, bounds->height});
        float color[4]{};
        plainroot_ui_context_theme_color_v5(view.bar_context_, PLAINROOT_UI_COLOR_ON_SURFACE_V3, color);
        draw_icon(canvas, bounds->x + (bounds->width - 24) / 2, bounds->y + (bounds->height - 24) / 2,
                  {color[0], color[1], color[2], color[3]}, state.wireless_connection, state.routed);
        return canvas.finish();
      }, this) == PLAINROOT_UI_RESULT_OK;
}

void NetworkControl::sync_bar() {
  const auto text = status(provider_.state());
  plainroot_ui_widget_set_accessible_name_v1(button_, text.data(), text.size());
  plainroot_ui_widget_set_tooltip_v1(button_, text.data(), text.size());
}

plainroot_ui_widget *NetworkControl::build_page(plainroot_ui_context *context) {
  page_context_ = context;
  address_rows_.clear();
  auto *inset = plainroot_ui_padding_create_v1(context, 12, 8, 12, 4, 0);
  page_ = plainroot_ui_box_create_v1(context, PLAINROOT_UI_AXIS_VERTICAL, 8, 0);
  status_ = plainroot_ui_label_create_v1(context, "", 0, PLAINROOT_UI_COLOR_ON_SURFACE_V3, 0);
  auto toggle = [](void *data, plainroot_ui_widget *widget) {
    auto &view = *static_cast<NetworkControl *>(data);
    uint32_t enabled = 0;
    if (!view.syncing_ && plainroot_ui_switch_get_checked_v1(widget, &enabled) == PLAINROOT_UI_RESULT_OK)
      view.provider_.set_enabled(widget == view.wifi_, enabled);
  };
  const std::string_view networking = _("Enable networking"), wifi = _("Wi-Fi"), copy = _("Copy IP addresses");
  networking_ = plainroot_ui_switch_create_v1(context, networking.data(), networking.size(), 0, 0, toggle, this);
  wifi_ = plainroot_ui_switch_create_v1(context, wifi.data(), wifi.size(), 0, 0, toggle, this);
  copy_ = plainroot_ui_button_create_v1(context, copy.data(), copy.size(), 0, [](void *data, plainroot_ui_widget *) {
    static_cast<NetworkControl *>(data)->copy_addresses();
  }, this);
  error_ = plainroot_ui_label_create_v1(context, "", 0, PLAINROOT_UI_COLOR_ERROR_V3, 0);
  if (!add(inset, page_) || !add(page_, status_) || !add(page_, networking_) || !add(page_, wifi_) ||
      !add(page_, copy_) || !add(page_, error_)) return nullptr;
  return inset;
}

void NetworkControl::sync_page() {
  syncing_ = true;
  const auto &state = provider_.state();
  set_text(status_, status(state));
  plainroot_ui_widget_set_visible_v1(networking_, state.networking.has_value());
  plainroot_ui_widget_set_enabled_v1(networking_, !state.busy);
  plainroot_ui_switch_set_checked_v1(networking_, state.networking.value_or(false));
  plainroot_ui_widget_set_visible_v1(wifi_, state.wifi.has_value());
  plainroot_ui_widget_set_enabled_v1(wifi_, !state.busy && state.networking.value_or(false) && state.wifi_unblocked);
  plainroot_ui_switch_set_checked_v1(wifi_, state.wifi.value_or(false));
  plainroot_ui_widget_set_enabled_v1(copy_, !state.addresses.empty());
  set_text(copy_, _("Copy IP addresses"));
  set_text(error_, _("Could not change network settings."));
  plainroot_ui_widget_set_visible_v1(error_, state.failed);
  for (size_t index = 0; index < state.addresses.size(); ++index) {
    if (index == address_rows_.size()) {
      auto *label = plainroot_ui_label_create_v1(page_context_, "", 0, PLAINROOT_UI_COLOR_ON_SURFACE_V3, 0);
      if (!add(page_, label)) break;
      plainroot_ui_widget_set_text_direction_v1(label, PLAINROOT_UI_TEXT_LTR);
      plainroot_ui_label_set_overflow_tooltip_v1(label, true);
      address_rows_.push_back(label);
    }
    const auto &entry = state.addresses[index];
    set_text(address_rows_[index], entry.interface + "  " + entry.address);
  }
  for (size_t index = 0; index < address_rows_.size(); ++index)
    plainroot_ui_widget_set_visible_v1(address_rows_[index], index < state.addresses.size());
  syncing_ = false;
}

plainroot_ui_widget *NetworkControl::first_control() const {
  const auto &state = provider_.state();
  if (state.networking.has_value() && !state.busy) return networking_;
  return state.addresses.empty() ? nullptr : copy_;
}

void NetworkControl::copy_addresses() {
  std::string text;
  for (const auto &entry : provider_.state().addresses) text += entry.address + '\n';
  if (text.empty()) return;
  const int fd = memfd_create("network-addresses", MFD_CLOEXEC);
  const bool copied = fd >= 0 && write(fd, text.data(), text.size()) == static_cast<ssize_t>(text.size()) &&
      plainroot_toolkit_application_set_clipboard_file_v1(app_, fd, text.size(), nullptr, 0) ==
          PLAINROOT_TOOLKIT_RESULT_OK;
  if (fd >= 0) close(fd);
  if (copied) set_text(copy_, _("Copied"));
  else {
    set_text(error_, _("Could not copy IP addresses."));
    plainroot_ui_widget_set_visible_v1(error_, true);
  }
}

} // namespace plainroot::panel
