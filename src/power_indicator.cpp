#include "power_indicator.hpp"

#include <plainroot/i18n/i18n.h>
#include <plainroot/render/canvas.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>
#include <string_view>

namespace plainroot::panel {
namespace {

const char *_(const char *message) {
  return plainroot_i18n_gettext_v1("plainroot-panel", message);
}

const char *_F(const char *message) {
  return _(message);
}

std::string format_percentage(double value) {
  std::array<char, 32> number{};
  size_t length = 0;
  if (plainroot_i18n_format_number_for_tag_v1(
          nullptr, std::round(value), 1, 0, 0, 0, number.data(),
          number.size(), &length) != PLAINROOT_I18N_RESULT_OK)
    std::snprintf(number.data(), number.size(), "%.0f", value);
  std::array<char, 64> label{};
  std::snprintf(label.data(), label.size(), _F("%s%%"), number.data());
  return label.data();
}

std::string_view power_description(const PowerState &state) {
  switch (state.activity) {
    case PowerActivity::mains: return _("AC power");
    case PowerActivity::charging: return _("Battery charging");
    case PowerActivity::charged: return _("Battery fully charged");
    case PowerActivity::waiting_to_charge: return _("Battery charging paused");
    case PowerActivity::empty: return _("Battery empty");
    case PowerActivity::discharging:
      return state.percentage ? _("Running on battery")
                              : _("Battery level unavailable");
    case PowerActivity::battery:
      if (!state.percentage) return _("Battery level unavailable");
      return state.on_battery == false ? _("AC power connected") : _("Battery");
    case PowerActivity::unavailable: return {};
  }
  return {};
}

}  // namespace

plainroot_ui_widget *PowerIndicator::build(plainroot_ui_context *context) {
  context_ = context;
  group_ = plainroot_ui_box_create_v1(context, PLAINROOT_UI_AXIS_HORIZONTAL, 3, 0);
  auto *icon = plainroot_ui_box_create_v1(context, PLAINROOT_UI_AXIS_HORIZONTAL, 0, 0);
  percentage_ = plainroot_ui_label_create_v1(
      context, "", 0, PLAINROOT_UI_COLOR_ON_SURFACE_V3, 0);
  const std::string_view name = _("Power supply");
  if (plainroot_ui_widget_set_minimum_size_v1(icon, 18, 16) != PLAINROOT_UI_RESULT_OK ||
      plainroot_ui_widget_set_render_callback_v1(icon,
          [](void *data, const plainroot_ui_rect_v1 *bounds,
             const plainroot_ui_theme_v1 *, plainroot_render_command_list_v2 *commands) {
            return static_cast<PowerIndicator *>(data)->draw(*bounds, commands);
          }, this) != PLAINROOT_UI_RESULT_OK ||
      plainroot_ui_label_set_typography_v1(percentage_, PLAINROOT_UI_LABEL_LABEL_MEDIUM) !=
          PLAINROOT_UI_RESULT_OK ||
      plainroot_ui_widget_set_accessible_name_v1(
          group_, name.data(), static_cast<uint32_t>(name.size())) != PLAINROOT_UI_RESULT_OK ||
      plainroot_ui_widget_add_child_v1(group_, icon) != PLAINROOT_UI_RESULT_OK ||
      plainroot_ui_widget_add_child_v1(group_, percentage_) != PLAINROOT_UI_RESULT_OK ||
      !update({}))
    return nullptr;
  return group_;
}

bool PowerIndicator::update(PowerState state) {
  const bool available = state.activity != PowerActivity::unavailable;
  const bool has_battery = available && state.activity != PowerActivity::mains;
  const auto description = power_description(state);
  const auto text = state.percentage ? format_percentage(*state.percentage)
                                    : std::string("—");
  if (plainroot_ui_widget_set_visible_v1(group_, available) != PLAINROOT_UI_RESULT_OK ||
      plainroot_ui_widget_set_visible_v1(percentage_, has_battery) != PLAINROOT_UI_RESULT_OK ||
      plainroot_ui_widget_set_text_v1(
          percentage_, text.data(), static_cast<uint32_t>(text.size())) != PLAINROOT_UI_RESULT_OK ||
      plainroot_ui_widget_set_accessible_description_v1(
          group_, description.data(), static_cast<uint32_t>(description.size())) !=
          PLAINROOT_UI_RESULT_OK)
    return false;
  state_ = state;
  return true;
}

int PowerIndicator::draw(const plainroot_ui_rect_v1 &bounds,
                         plainroot_render_command_list_v2 *commands) const {
  if (bounds.width < 18 || bounds.height < 16) return 1;
  using plainroot::render::Canvas2D;
  using plainroot::render::Color;
  Canvas2D canvas(commands, {bounds.x, bounds.y, bounds.width, bounds.height});
  const auto color = [this](uint32_t role) {
    float rgba[4]{};
    plainroot_ui_context_theme_color_v5(context_, role, rgba);
    return Color{rgba[0], rgba[1], rgba[2], rgba[3]};
  };
  const bool low = state_.activity == PowerActivity::empty ||
      (state_.on_battery == true && state_.percentage && *state_.percentage <= 15);
  const Color foreground = color(low ? PLAINROOT_UI_COLOR_ERROR_V3
                                      : PLAINROOT_UI_COLOR_ON_SURFACE_V3);
  const Color surface = color(PLAINROOT_UI_COLOR_SURFACE_V3);
  const float x = bounds.x + (bounds.width - 18) / 2;
  const float y = bounds.y + (bounds.height - 16) / 2;

  if (state_.activity == PowerActivity::mains) {
    canvas.fill_rect({x + 5, y + 2, 2, 4}, foreground);
    canvas.fill_rect({x + 11, y + 2, 2, 4}, foreground);
    canvas.fill_rect({x + 4, y + 5, 10, 6}, foreground, 2);
    canvas.fill_rect({x + 8, y + 10, 2, 4}, foreground);
    return canvas.finish();
  }

  canvas.fill_rect({x + 1, y + 3, 14, 10}, foreground, 2);
  canvas.fill_rect({x + 15, y + 6, 2, 4}, foreground, 1);
  canvas.fill_rect({x + 2.5F, y + 4.5F, 11, 7}, surface, 0.8F);
  if (state_.activity == PowerActivity::charging) {
    canvas.stroke_line({x + 9, y + 5}, {x + 6.5F, y + 8}, foreground, 1.4F);
    canvas.stroke_line({x + 6.5F, y + 8}, {x + 9.5F, y + 8}, foreground, 1.4F);
    canvas.stroke_line({x + 9.5F, y + 8}, {x + 7, y + 11}, foreground, 1.4F);
  } else if (state_.percentage && *state_.percentage > 0) {
    const auto fill = static_cast<float>(std::clamp(*state_.percentage, 0.0, 100.0) * 0.11);
    canvas.fill_rect({x + 2.5F, y + 4.5F, fill, 7}, foreground);
  }
  return canvas.finish();
}

}  // namespace plainroot::panel
