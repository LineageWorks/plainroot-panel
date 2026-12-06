#include "network_control.hpp"

#include <plainroot/i18n/i18n.h>
#include <plainroot/ui/style.h>
#include <sys/mman.h>
#include <unistd.h>

#include <algorithm>
#include <cstdio>
#include <string_view>

namespace plainroot::panel {
namespace {
const char *_(const char *message) {
  return plainroot_i18n_gettext_v1("plainroot-panel", message);
}

const char *_F(const char *message) { return _(message); }

std::string number(double rate) {
  char buffer[64]{};
  size_t length = 0;
  // Keep small transfers visible while leaving room for both directions.
  const unsigned digits = rate < 0.01 ? 3 : rate < 10 ? 2 : rate < 100 ? 1 : 0;
  if (plainroot_i18n_format_number_for_tag_v1(nullptr, rate, 1, 0, digits, 0, buffer,
                                             sizeof(buffer), &length) != PLAINROOT_I18N_RESULT_OK)
    std::snprintf(buffer, sizeof(buffer), "%.3g", rate);
  return buffer;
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

void NetworkControl::draw_icon(render::Canvas2D &canvas, float x, float y, render::Color color) {
  canvas.fill_rect({x + 7, y + 3, 10, 7}, color, 1);
  canvas.stroke_line({x + 12, y + 10}, {x + 12, y + 14}, color, 2);
  canvas.stroke_line({x + 5, y + 14}, {x + 19, y + 14}, color, 2);
  for (float left : {3.f, 17.f})
    canvas.fill_rect({x + left, y + 14, 4, 5}, color, 1);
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
  auto *overlay = plainroot_ui_overlay_create_v1(context, 1);
  auto *column = plainroot_ui_box_create_v1(context, PLAINROOT_UI_AXIS_VERTICAL, 0, 0);
  auto *plot = plainroot_ui_box_create_v1(context, PLAINROOT_UI_AXIS_HORIZONTAL, 0, 1);
  traffic_plot_ = plot;
  auto *center = plainroot_ui_alignment_create_v1(
      context, PLAINROOT_UI_ALIGN_CENTER, PLAINROOT_UI_ALIGN_CENTER, 0);
  rate_label_ = plainroot_ui_label_create_v1(context, "", 0, PLAINROOT_UI_COLOR_ON_SURFACE_V3, 0);
  constexpr std::string_view rate_class = "panel-network-rate";
  constexpr std::string_view graph_class = "panel-network-graph";
  return button_ && add(group, overlay) && add(overlay, column) && add(column, center) &&
      add(center, rate_label_) && add(column, plot) && add(overlay, button_) &&
      plainroot_ui_widget_set_surface_color_role_v1(column, PLAINROOT_UI_COLOR_SURFACE_V3) == PLAINROOT_UI_RESULT_OK &&
      plainroot_ui_widget_set_corner_radius_v1(column, 0) == PLAINROOT_UI_RESULT_OK &&
      plainroot_ui_widget_set_style_classes_v1(rate_label_, rate_class.data(), rate_class.size()) == PLAINROOT_UI_RESULT_OK &&
      plainroot_ui_widget_set_text_direction_v1(rate_label_, PLAINROOT_UI_TEXT_LTR) == PLAINROOT_UI_RESULT_OK &&
      plainroot_ui_widget_set_minimum_size_v1(button_, 96, 32) == PLAINROOT_UI_RESULT_OK &&
      plainroot_ui_button_set_style_v1(button_, PLAINROOT_UI_BUTTON_STYLE_FLAT) == PLAINROOT_UI_RESULT_OK &&
      plainroot_ui_widget_set_style_classes_v1(button_, graph_class.data(), graph_class.size()) == PLAINROOT_UI_RESULT_OK &&
      plainroot_ui_widget_set_render_callback_v1(button_, [](void *data, const plainroot_ui_rect_v1 *bounds,
          const plainroot_ui_theme_v1 *, plainroot_render_command_list_v2 *commands) -> int {
        const auto &network = *static_cast<const NetworkControl *>(data);
        if (!network.compact_) return 1;
        float rgba[4]{};
        plainroot_ui_context_theme_color_v5(network.bar_context_, PLAINROOT_UI_COLOR_ON_SURFACE_V3, rgba);
        render::Canvas2D canvas(commands, {bounds->x, bounds->y, bounds->width, bounds->height});
        draw_icon(canvas, bounds->x + (bounds->width - 24) / 2,
                  bounds->y + (bounds->height - 24) / 2, {rgba[0], rgba[1], rgba[2], rgba[3]});
        return canvas.finish();
      }, this) == PLAINROOT_UI_RESULT_OK &&
      plainroot_ui_widget_set_render_callback_v1(plot, [](void *data, const plainroot_ui_rect_v1 *bounds,
          const plainroot_ui_theme_v1 *, plainroot_render_command_list_v2 *commands) -> int {
        return static_cast<const NetworkControl *>(data)->draw_traffic(*bounds, commands);
      }, this) == PLAINROOT_UI_RESULT_OK;
}

void NetworkControl::set_compact(bool compact) {
  compact_ = compact;
  (void)plainroot_ui_widget_set_minimum_size_v1(button_, compact ? 48 : 96, compact ? 48 : 32);
  (void)plainroot_ui_widget_set_visible_v1(rate_label_, !compact);
  (void)plainroot_ui_widget_set_visible_v1(traffic_plot_, !compact);
}

int NetworkControl::draw_traffic(const plainroot_ui_rect_v1 &bounds,
                                 plainroot_render_command_list_v2 *commands) const {
  const float left = bounds.x + 3;
  const float top = bounds.y + 2;
  const float bottom = bounds.y + bounds.height - 2;
  const float width = bounds.width - 6;
  if (top >= bottom || width <= 0) return 1;

  render::Canvas2D canvas(commands, {left, top, width, bottom - top + 1});
  const auto color = [&](uint32_t role) {
    float rgba[4]{};
    plainroot_ui_context_theme_color_v5(bar_context_, role, rgba);
    return render::Color{rgba[0], rgba[1], rgba[2], rgba[3]};
  };
  auto download = color(PLAINROOT_UI_COLOR_INFO_V5);
  auto upload = color(PLAINROOT_UI_COLOR_WARNING_V5);
  download.alpha *= 0.90F;
  upload.alpha *= 0.65F;
  auto axis = color(PLAINROOT_UI_COLOR_ON_SURFACE_V3);
  axis.alpha *= 0.25F;
  canvas.stroke_line({left, bottom}, {left + width, bottom}, axis, 1);
  const auto &history = traffic_.history();
  double peak = 0.001;
  for (const auto &sample : history)
    if (sample) peak = std::max({peak, sample->download, sample->upload});

  const double step = width / static_cast<double>(history.size() - 1);
  const auto y = [&](double rate) { return bottom - rate / peak * (bottom - top); };
  const auto fill_area = [&](double TransferRates::*rate, render::Color fill) {
    for (size_t i = 0; i < history.size();) {
      if (!history[i]) {
        ++i;
        continue;
      }
      const size_t first = i;
      bool above_baseline = false;
      render::Path segment;
      segment.move_to({left + first * step, bottom});
      do {
        const double sample_y = y((*history[i]).*rate);
        segment.line_to({left + i * step, sample_y});
        above_baseline |= sample_y < bottom;
        ++i;
      } while (i < history.size() && history[i]);
      if (i - first >= 2 && above_baseline) {
        segment.line_to({left + (i - 1) * step, bottom}).close();
        canvas.fill_path(segment, fill);
      }
    }
  };
  fill_area(&TransferRates::download, download);
  fill_area(&TransferRates::upload, upload);
  return canvas.finish();
}

void NetworkControl::sync_traffic() {
  const auto &sample = traffic_.history().back();
  const auto down = sample ? number(sample->download) : "—";
  const auto up = sample ? number(sample->upload) : "—";
  char text[160]{};
  std::snprintf(text, sizeof(text), _F("%s/%s MB/s"), down.c_str(), up.c_str());
  if (rate_text_ == text) return;
  rate_text_ = text;
  set_text(rate_label_, rate_text_);
  char description[320]{};
  std::snprintf(description, sizeof(description), _F("Download %s MB/s, upload %s MB/s"), down.c_str(), up.c_str());
  plainroot_ui_widget_set_accessible_description_v1(button_, description, std::string_view(description).size());
  plainroot_ui_widget_set_tooltip_v1(button_, description, std::string_view(description).size());
}

void NetworkControl::sync_bar() {
  const auto text = status(provider_.state());
  plainroot_ui_widget_set_accessible_name_v1(button_, text.data(), text.size());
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
