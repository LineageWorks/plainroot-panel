#include "network_control.hpp"

#include <plainroot/i18n/i18n.h>
#include <plainroot/ui/style.h>
#include <sys/mman.h>
#include <unistd.h>

#include <array>
#include <cstdio>
#include <string_view>

namespace plainroot::panel {
namespace {
const char *_(const char *message) {
  return plainroot_i18n_gettext_v1("plainroot-panel", message);
}

const char *_F(const char *message) { return _(message); }

std::string status(const NetworkState &state) {
  if (state.link == NetworkLink::wifi) {
    if (state.signal_strength) {
      char percent[32]{};
      size_t size = 0;
      if (plainroot_i18n_format_number_for_tag_v1(nullptr, *state.signal_strength, 1, 0, 0, 0,
              percent, sizeof(percent), &size) != PLAINROOT_I18N_RESULT_OK)
        std::snprintf(percent, sizeof(percent), "%u", *state.signal_strength);
      char message[160]{};
      std::snprintf(message, sizeof(message), _F("Wi-Fi signal strength: %s%%"), percent);
      return message;
    }
    return _("Wi-Fi connected");
  }
  if (state.link == NetworkLink::ethernet) return _("Ethernet connected");
  if (state.routed) return _("Network connected");
  return state.addresses.empty() ? _("Network disconnected") : _("Local network only");
}

bool add(plainroot_ui_widget *parent, plainroot_ui_widget *child) {
  return plainroot_ui_widget_add_child_v1(parent, child) == PLAINROOT_UI_RESULT_OK;
}

void set_text(plainroot_ui_widget *widget, std::string_view text) {
  plainroot_ui_widget_set_text_v1(widget, text.data(), text.size());
}
} // namespace

void NetworkControl::draw_icon(render::Canvas2D &canvas, float x, float y, render::Color color) {
  canvas.fill_rect({x + 7, y + 3, 10, 7}, color, 1);
  canvas.stroke_line({x + 12, y + 10}, {x + 12, y + 14}, color, 2);
  canvas.stroke_line({x + 5, y + 14}, {x + 19, y + 14}, color, 2);
  for (float left : {3.f, 17.f})
    canvas.fill_rect({x + left, y + 14, 4, 5}, color, 1);
}

bool NetworkControl::build(plainroot_ui_context *context, plainroot_ui_widget *group,
                           plainroot_ui_button_activated_fn open, void *data, const ShellIcons *icons) {
  bar_context_ = context;
  icons_ = icons;
  open_ = open;
  data_ = data;
  button_ = plainroot_ui_button_create_v1(context, "", 0, 0, [](void *data, plainroot_ui_widget *button) {
    auto &view = *static_cast<NetworkControl *>(data);
    view.open_(view.data_, button);
  }, this);
  constexpr std::string_view style = "panel-action-icon";
  const std::string_view name = _("Network");
  return button_ && add(group, button_) &&
      plainroot_ui_widget_set_minimum_size_v1(button_, 36, 32) == PLAINROOT_UI_RESULT_OK &&
      plainroot_ui_button_set_style_v1(button_, PLAINROOT_UI_BUTTON_STYLE_FLAT) == PLAINROOT_UI_RESULT_OK &&
      plainroot_ui_widget_set_style_classes_v1(button_, style.data(), style.size()) == PLAINROOT_UI_RESULT_OK &&
      plainroot_ui_widget_set_accessible_name_v1(button_, name.data(), name.size()) == PLAINROOT_UI_RESULT_OK &&
      plainroot_ui_widget_set_render_callback_v1(button_, [](void *data, const plainroot_ui_rect_v1 *bounds,
          const plainroot_ui_theme_v1 *, plainroot_render_command_list_v2 *commands) {
        return static_cast<const NetworkControl *>(data)->draw_indicator(*bounds, commands);
      }, this) == PLAINROOT_UI_RESULT_OK;
}

void NetworkControl::set_target_size(uint32_t panel_height) {
  (void)plainroot_ui_widget_set_minimum_size_v1(button_, panel_height == 48 ? 48 : 36, panel_height);
}

int NetworkControl::draw_indicator(const plainroot_ui_rect_v1 &bounds,
                                   plainroot_render_command_list_v2 *commands) const {
  using namespace render;
  const auto &state = provider_.state();
  const float x = bounds.x + (bounds.width - 24) / 2;
  const float y = bounds.y + (bounds.height - 24) / 2;
  float rgba[4]{};
  plainroot_ui_context_theme_color_v5(bar_context_, PLAINROOT_UI_COLOR_ON_SURFACE_V3, rgba);
  const Color ink{rgba[0], rgba[1], rgba[2], rgba[3]};
  Canvas2D canvas(commands, {bounds.x, bounds.y, bounds.width, bounds.height});

  if (state.link == NetworkLink::wifi) {
    constexpr std::array icons{ShellIcon::wifi_0, ShellIcon::wifi_1, ShellIcon::wifi_2,
                               ShellIcon::wifi_3, ShellIcon::wifi_4};
    if (state.signal_strength && icons_ &&
        icons_->draw(canvas, icons[(*state.signal_strength + 24) / 25], x, y, ink))
      return canvas.finish();
    // A single arc identifies Wi-Fi when the access point's strength is unknown.
    Path arc;
    arc.move_to({x + 3, y + 10}).quadratic_to({x + 12, y + 1}, {x + 21, y + 10});
    canvas.stroke_path(arc, ink, 1.7F);
    canvas.fill_ellipse({x + 10.5, y + 16.5, 3, 3}, ink);
  } else if (state.link == NetworkLink::ethernet) {
    if (!icons_ || !icons_->draw(canvas, ShellIcon::network, x, y, ink))
      draw_icon(canvas, x, y, ink);
  } else if (!state.routed && state.addresses.empty()) {
    if (!icons_ || !icons_->draw(canvas, ShellIcon::network_disconnected, x, y, ink)) {
      canvas.stroke_line({x + 8, y + 8}, {x + 16, y + 16}, ink, 1.7F);
      canvas.stroke_line({x + 16, y + 8}, {x + 8, y + 16}, ink, 1.7F);
    }
  } else {
    // Generic network link for connections such as cellular and tunnels.
    canvas.stroke_arc({x + 4, y + 4, 16, 16}, {0, 1, 1.7F}, ink);
    canvas.stroke_line({x + 4, y + 12}, {x + 20, y + 12}, ink, 1.7F);
    canvas.stroke_line({x + 12, y + 4}, {x + 12, y + 20}, ink, 1.7F);
  }
  return canvas.finish();
}

void NetworkControl::sync_bar() {
  const auto text = status(provider_.state());
  plainroot_ui_widget_set_accessible_description_v1(button_, text.data(), text.size());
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
