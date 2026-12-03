#include "power_profile_control.hpp"

#include <plainroot/i18n/i18n.h>
#include <plainroot/ui/style.h>
#include <string_view>

namespace plainroot::panel {
namespace {
const char *_(const char *message) { return plainroot_i18n_gettext_v1("plainroot-panel", message); }

std::string_view label(PowerMode mode) {
  switch (mode) {
    case PowerMode::saver: return _("Power saver");
    case PowerMode::balanced: return _("Balanced");
    case PowerMode::performance: return _("Performance");
  }
  return {};
}

bool add(plainroot_ui_widget *parent, plainroot_ui_widget *child) {
  return plainroot_ui_widget_add_child_v1(parent, child) == PLAINROOT_UI_RESULT_OK;
}
} // namespace

void PowerProfileControl::draw_gauge(render::Canvas2D &canvas, float x, float y,
                                     render::Color color, std::optional<PowerMode> mode) {
  render::Path dial;
  dial.move_to({x + 3, y + 18}).cubic_to({x - 1, y + 2}, {x + 25, y + 2}, {x + 21, y + 18});
  canvas.stroke_path(dial, color, 2);
  if (mode) {
    const float dx = *mode == PowerMode::saver ? -5 : *mode == PowerMode::performance ? 5 : 0;
    canvas.stroke_line({x + 12, y + 16}, {x + 12 + dx, y + (dx == 0 ? 9 : 12)}, color, 2);
  }
  canvas.fill_ellipse({x + 10, y + 14, 4, 4}, color);
}

bool PowerProfileControl::build(plainroot_ui_context *context, plainroot_ui_widget *parent,
                                plainroot_ui_button_activated_fn open, void *data) {
  bar_ = context;
  open_ = open;
  open_data_ = data;
  button_ = plainroot_ui_button_create_v1(context, "", 0, 0, [](void *data, plainroot_ui_widget *button) {
    auto &self = *static_cast<PowerProfileControl *>(data);
    self.open_(self.open_data_, button);
  }, this);
  const std::string_view name = _("Power profile");
  if (!add(parent, button_) ||
      plainroot_ui_widget_set_minimum_size_v1(button_, 30, 32) != PLAINROOT_UI_RESULT_OK ||
      plainroot_ui_button_set_style_v1(button_, PLAINROOT_UI_BUTTON_STYLE_FLAT) != PLAINROOT_UI_RESULT_OK ||
      plainroot_ui_widget_set_style_classes_v1(button_, "panel-action-icon", 17) != PLAINROOT_UI_RESULT_OK ||
      plainroot_ui_widget_set_accessible_name_v1(button_, name.data(), name.size()) != PLAINROOT_UI_RESULT_OK ||
      plainroot_ui_widget_set_render_callback_v1(button_, [](void *data, const plainroot_ui_rect_v1 *bounds,
             const plainroot_ui_theme_v1 *, plainroot_render_command_list_v2 *commands) {
        const auto &self = *static_cast<PowerProfileControl *>(data);
        float rgba[4]{};
        plainroot_ui_context_theme_color_v5(self.bar_, PLAINROOT_UI_COLOR_ON_SURFACE_V3, rgba);
        render::Canvas2D canvas(commands, {bounds->x, bounds->y, bounds->width, bounds->height});
        draw_gauge(canvas, bounds->x + (bounds->width - 24) / 2, bounds->y + (bounds->height - 24) / 2,
                   {rgba[0], rgba[1], rgba[2], rgba[3]}, self.profiles_.state().active);
        return canvas.finish() ? 1 : 0;
      }, this) != PLAINROOT_UI_RESULT_OK) return false;
  sync_bar();
  return true;
}

void PowerProfileControl::sync_bar() {
  const auto active = profiles_.state().active;
  const auto value = active ? label(*active) : std::string_view(_("Power profiles unavailable"));
  plainroot_ui_widget_set_accessible_description_v1(button_, value.data(), value.size());
  plainroot_ui_widget_set_tooltip_v1(button_, value.data(), value.size());
}

plainroot_ui_widget *PowerProfileControl::build_page(plainroot_ui_context *context) {
  auto *inset = plainroot_ui_padding_create_v1(context, 12, 8, 12, 4, 0);
  auto *column = plainroot_ui_box_create_v1(context, PLAINROOT_UI_AXIS_VERTICAL, 8, 0);
  const std::string_view title = _("Power profile");
  auto *heading = plainroot_ui_label_create_v1(context, title.data(), title.size(), PLAINROOT_UI_COLOR_ON_SURFACE_V3, 0);
  group_ = plainroot_ui_radio_group_create_v1(context, 4, 0, [](void *data, plainroot_ui_widget *group) {
    auto &self = *static_cast<PowerProfileControl *>(data);
    int32_t value = 0;
    uint32_t has_value = 0;
    if (!self.syncing_ && plainroot_ui_radio_group_get_value_v1(group, &value, &has_value) == PLAINROOT_UI_RESULT_OK && has_value) {
      self.profiles_.select(static_cast<PowerMode>(value));
      self.sync_page();
    }
  }, this);
  status_ = plainroot_ui_label_create_v1(context, "", 0, PLAINROOT_UI_COLOR_ON_SURFACE_V3, 0);
  if (!add(inset, column) || !add(column, heading) || !add(column, group_) || !add(column, status_) ||
      plainroot_ui_widget_set_accessible_name_v1(group_, title.data(), title.size()) != PLAINROOT_UI_RESULT_OK)
    return nullptr;
  for (size_t i = 0; i < choices_.size(); ++i) {
    const auto name = label(static_cast<PowerMode>(i));
    choices_[i] = plainroot_ui_radio_button_create_v1(context, name.data(), name.size(), i, 0);
    if (!add(group_, choices_[i])) return nullptr;
  }
  sync_page();
  return inset;
}

void PowerProfileControl::sync_page() {
  const auto &state = profiles_.state();
  syncing_ = true;
  for (size_t i = 0; i < choices_.size(); ++i) {
    plainroot_ui_widget_set_visible_v1(choices_[i], state.supported[i]);
    plainroot_ui_widget_set_enabled_v1(choices_[i], state.supported[i]);
  }
  plainroot_ui_widget_set_visible_v1(group_, state.active.has_value());
  if (state.active) plainroot_ui_radio_group_set_value_v1(group_, static_cast<int>(*state.active));
  std::string_view status;
  if (!state.active) status = _("Power profiles unavailable");
  else if (state.failed) status = _("Could not change power profile.");
  else if (state.busy) status = _("Switching power profile…");
  else if (state.active == PowerMode::performance && state.degraded) status = _("Performance is limited.");
  plainroot_ui_widget_set_text_v1(status_, status.empty() ? "" : status.data(), status.size());
  plainroot_ui_widget_set_visible_v1(status_, !status.empty());
  syncing_ = false;
}

plainroot_ui_widget *PowerProfileControl::selected() const {
  const auto active = profiles_.state().active;
  return active ? choices_[static_cast<size_t>(*active)] : nullptr;
}

} // namespace plainroot::panel
