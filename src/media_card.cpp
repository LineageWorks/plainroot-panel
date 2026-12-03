#include "media_card.hpp"

#include <plainroot/i18n/i18n.h>
#include <plainroot/render/canvas.hpp>
#include <plainroot/ui/style.h>
#include <string_view>

namespace plainroot::panel {
namespace {
const char *_(const char *message) { return plainroot_i18n_gettext_v1("plainroot-panel", message); }

bool add(plainroot_ui_widget *parent, plainroot_ui_widget *child) {
  return plainroot_ui_widget_add_child_v1(parent, child) == PLAINROOT_UI_RESULT_OK;
}

void text(plainroot_ui_widget *label, std::string_view value) {
  plainroot_ui_widget_set_text_v1(label, value.data(), value.size());
}

int draw_control(plainroot_ui_context *context, MediaAction action, bool playing,
                 const plainroot_ui_rect_v1 &bounds, plainroot_render_command_list_v2 *commands) {
  using namespace render;
  Canvas2D canvas(commands, {bounds.x, bounds.y, bounds.width, bounds.height});
  float rgba[4]{};
  plainroot_ui_context_theme_color_v5(context, action == MediaAction::playback
      ? PLAINROOT_UI_COLOR_ON_SECONDARY_CONTAINER_V3 : PLAINROOT_UI_COLOR_ON_SURFACE_V3, rgba);
  const Color color{rgba[0], rgba[1], rgba[2], rgba[3]};
  const float x = bounds.x + bounds.width / 2, y = bounds.y + bounds.height / 2;
  if (action == MediaAction::playback && playing) {
    canvas.fill_rect({x - 6, y - 7, 4, 14}, color, 1);
    canvas.fill_rect({x + 2, y - 7, 4, 14}, color, 1);
  } else {
    const float direction = action == MediaAction::previous ? -1 : 1;
    canvas.fill_convex_polygon(std::array<Point, 3>{{{x - 5 * direction, y - 7}, {x + 6 * direction, y},
                                                    {x - 5 * direction, y + 7}}}, color);
    if (action != MediaAction::playback)
      canvas.fill_rect({x + (direction > 0 ? 8 : -10), y - 7, 2, 14}, color, 1);
  }
  return canvas.finish() ? 1 : 0;
}
}  // namespace

plainroot_ui_widget *MediaCard::build(plainroot_ui_context *context) {
  context_ = context;
  card_ = plainroot_ui_card_create_v1(context, PLAINROOT_UI_CARD_FILLED, 0);
  auto *inset = plainroot_ui_padding_create_v1(context, 12, 8, 12, 8, 0);
  auto *column = plainroot_ui_box_create_v1(context, PLAINROOT_UI_AXIS_VERTICAL, 4, 0);
  auto *row = plainroot_ui_box_create_v1(context, PLAINROOT_UI_AXIS_HORIZONTAL, 8, 0);
  auto *details = plainroot_ui_box_create_v1(context, PLAINROOT_UI_AXIS_VERTICAL, 0, 1);
  auto *controls = plainroot_ui_box_create_v1(context, PLAINROOT_UI_AXIS_HORIZONTAL, 0, 0);
  title_ = plainroot_ui_label_create_v1(context, "", 0, PLAINROOT_UI_COLOR_ON_SURFACE_V3, 0);
  artist_ = plainroot_ui_label_create_v1(context, "", 0, PLAINROOT_UI_COLOR_ON_SURFACE_VARIANT_V3, 0);
  const std::string_view error = _("Could not control playback.");
  error_ = plainroot_ui_label_create_v1(context, error.data(), error.size(), PLAINROOT_UI_COLOR_ERROR_V3, 0);
  if (!add(card_, inset) || !add(inset, column) || !add(column, row) || !add(column, error_) ||
      !add(row, details) || !add(row, controls) || !add(details, title_) || !add(details, artist_) ||
      plainroot_ui_widget_set_style_classes_v1(card_, "panel-app-card", 14) != PLAINROOT_UI_RESULT_OK ||
      plainroot_ui_label_set_typography_v1(title_, PLAINROOT_UI_LABEL_TITLE_SMALL) != PLAINROOT_UI_RESULT_OK ||
      plainroot_ui_label_set_typography_v1(artist_, PLAINROOT_UI_LABEL_BODY_SMALL) != PLAINROOT_UI_RESULT_OK ||
      plainroot_ui_widget_set_text_direction_v1(controls, PLAINROOT_UI_TEXT_LTR) != PLAINROOT_UI_RESULT_OK)
    return nullptr;
  for (auto &button : buttons_) {
    button.widget = plainroot_ui_button_create_v1(context, "", 0, 0, [](void *data, plainroot_ui_widget *) {
      const auto &binding = *static_cast<Button *>(data);
      binding.card->provider_.activate(binding.action);
    }, &button);
    const auto style = button.action == MediaAction::playback
        ? PLAINROOT_UI_BUTTON_STYLE_FILLED_TONAL : PLAINROOT_UI_BUTTON_STYLE_FLAT;
    constexpr std::string_view style_class = "panel-media-control";
    if (!add(controls, button.widget) ||
        plainroot_ui_button_set_style_v1(button.widget, style) != PLAINROOT_UI_RESULT_OK ||
        plainroot_ui_widget_set_style_classes_v1(button.widget, style_class.data(), style_class.size()) !=
            PLAINROOT_UI_RESULT_OK ||
        plainroot_ui_widget_set_minimum_size_v1(button.widget, 40, 40) != PLAINROOT_UI_RESULT_OK ||
        plainroot_ui_widget_set_render_callback_v1(button.widget, [](void *data, const plainroot_ui_rect_v1 *bounds,
            const plainroot_ui_theme_v1 *, plainroot_render_command_list_v2 *commands) {
          const auto &binding = *static_cast<Button *>(data);
          return draw_control(binding.card->context_, binding.action, binding.card->provider_.state().playing,
                              *bounds, commands);
        }, &button) != PLAINROOT_UI_RESULT_OK)
      return nullptr;
  }
  sync();
  return card_;
}

void MediaCard::sync() {
  const auto &state = provider_.state();
  plainroot_ui_widget_set_visible_v1(card_, !state.player.empty());
  if (state.player.empty()) return;
  text(title_, state.title.empty() ? state.player : state.title);
  text(artist_, state.artist.empty() && !state.title.empty() ? state.player : state.artist);
  plainroot_ui_widget_set_visible_v1(artist_, !state.artist.empty() || !state.title.empty());
  plainroot_ui_widget_set_visible_v1(error_, state.failed);
  const std::array<std::string_view, 3> labels{
      _("Previous track"), state.playing ? _("Pause") : _("Play"), _("Next track")};
  const std::array enabled{state.can_previous, state.can_playback, state.can_next};
  for (size_t i = 0; i < buttons_.size(); ++i) {
    auto *button = buttons_[i].widget;
    plainroot_ui_widget_set_enabled_v1(button, enabled[i]);
    plainroot_ui_widget_set_accessible_name_v1(button, labels[i].data(), labels[i].size());
    plainroot_ui_widget_set_tooltip_v1(button, labels[i].data(), labels[i].size());
  }
}

}  // namespace plainroot::panel
