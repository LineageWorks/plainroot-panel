#include "media_card.hpp"
#include "volume_control.hpp"

#include <plainroot/i18n/i18n.h>
#include <plainroot/render/canvas.hpp>
#include <plainroot/ui/style.h>
#include <algorithm>
#include <cmath>
#include <string_view>

namespace plainroot::panel {
namespace {
constexpr size_t visible_rows = 3;
constexpr float row_gap = 4;
constexpr float row_height = 124;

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
  rows_.clear();
  scrolling_ = false;
  container_ = plainroot_ui_box_create_v1(context, PLAINROOT_UI_AXIS_VERTICAL, 0, 0);
  list_ = plainroot_ui_box_create_v1(context, PLAINROOT_UI_AXIS_VERTICAL, row_gap, 0);
  scroll_ = plainroot_ui_vertical_scroll_area_create_v1(
      context, 0, visible_rows * row_height + (visible_rows - 1) * row_gap, 0);
  if (!add(container_, list_) ||
      plainroot_ui_scroll_area_set_keyboard_navigation_v1(scroll_, true) != PLAINROOT_UI_RESULT_OK)
    return nullptr;
  sync();
  return container_;
}

bool MediaCard::build_row(Row &row) {
  row.container = plainroot_ui_card_create_v1(context_, PLAINROOT_UI_CARD_FILLED, 0);
  auto *inset = plainroot_ui_padding_create_v1(context_, 12, 6, 12, 6, 0);
  auto *column = plainroot_ui_box_create_v1(context_, PLAINROOT_UI_AXIS_VERTICAL, 4, 0);
  auto *header = plainroot_ui_box_create_v1(context_, PLAINROOT_UI_AXIS_HORIZONTAL, 8, 0);
  auto *details = plainroot_ui_box_create_v1(context_, PLAINROOT_UI_AXIS_VERTICAL, 0, 1);
  auto *controls = plainroot_ui_box_create_v1(context_, PLAINROOT_UI_AXIS_HORIZONTAL, 0, 0);
  auto *volume = plainroot_ui_box_create_v1(context_, PLAINROOT_UI_AXIS_HORIZONTAL, 4, 0);
  row.title = plainroot_ui_label_create_v1(context_, "", 0, PLAINROOT_UI_COLOR_ON_SURFACE_V3, 0);
  row.artist = plainroot_ui_label_create_v1(context_, "", 0, PLAINROOT_UI_COLOR_ON_SURFACE_VARIANT_V3, 0);
  const std::string_view error = _("Could not control playback.");
  row.error = plainroot_ui_icon_create_v1(context_, PLAINROOT_UI_ICON_INFO, 18, PLAINROOT_UI_COLOR_ERROR_V3, error.data(), error.size(), 0);
  row.slider = plainroot_ui_slider_create_v1(context_, "", 0, 0, 100, 1, 0, 1,
      [](void *data, plainroot_ui_widget *slider) {
        auto &row = *static_cast<Row *>(data);
        double value = 0;
        if (!row.card.syncing_ && plainroot_ui_slider_get_value_v1(slider, &value) == PLAINROOT_UI_RESULT_OK)
          row.card.provider_.set_volume(row.key, value / 100);
      }, &row);
  const std::string_view volume_name = _("Volume");
  if (!add(row.container, inset) || !add(inset, column) ||
      !add(column, header) || !add(column, volume) ||
      !add(header, details) || !add(header, row.error) || !add(header, controls) ||
      !add(details, row.title) || !add(details, row.artist) ||
      plainroot_ui_widget_set_style_classes_v1(row.container, "panel-app-card", 14) != PLAINROOT_UI_RESULT_OK ||
      plainroot_ui_widget_set_minimum_size_v1(row.container, 0, row_height) != PLAINROOT_UI_RESULT_OK ||
      plainroot_ui_label_set_typography_v1(row.title, PLAINROOT_UI_LABEL_TITLE_SMALL) != PLAINROOT_UI_RESULT_OK ||
      plainroot_ui_label_set_typography_v1(row.artist, PLAINROOT_UI_LABEL_BODY_SMALL) != PLAINROOT_UI_RESULT_OK ||
      plainroot_ui_widget_set_text_direction_v1(controls, PLAINROOT_UI_TEXT_LTR) != PLAINROOT_UI_RESULT_OK ||
      plainroot_ui_widget_set_accessible_name_v1(row.error, error.data(), error.size()) != PLAINROOT_UI_RESULT_OK ||
      plainroot_ui_widget_set_tooltip_v1(row.error, error.data(), error.size()) != PLAINROOT_UI_RESULT_OK ||
      plainroot_ui_widget_set_accessible_name_v1(row.slider, volume_name.data(), volume_name.size()) !=
          PLAINROOT_UI_RESULT_OK ||
      plainroot_ui_widget_set_style_classes_v1(row.slider, "volume-level", 12) != PLAINROOT_UI_RESULT_OK)
    return false;

  for (auto &button : row.buttons) {
    auto *parent = button.action == MediaAction::mute ? volume : controls;
    button.widget = plainroot_ui_button_create_v1(context_, "", 0, 0, [](void *data, plainroot_ui_widget *) {
      const auto &binding = *static_cast<Button *>(data);
      binding.row->card.provider_.activate(binding.row->key, binding.action);
    }, &button);
    const auto style = button.action == MediaAction::playback
        ? PLAINROOT_UI_BUTTON_STYLE_FILLED_TONAL : PLAINROOT_UI_BUTTON_STYLE_FLAT;
    constexpr std::string_view style_class = "panel-media-control";
    if (!add(parent, button.widget) ||
        plainroot_ui_button_set_style_v1(button.widget, style) != PLAINROOT_UI_RESULT_OK ||
        plainroot_ui_widget_set_style_classes_v1(button.widget, style_class.data(), style_class.size()) !=
            PLAINROOT_UI_RESULT_OK ||
        plainroot_ui_widget_set_minimum_size_v1(button.widget, 40, 40) != PLAINROOT_UI_RESULT_OK ||
        plainroot_ui_widget_set_render_callback_v1(button.widget, [](void *data, const plainroot_ui_rect_v1 *bounds,
            const plainroot_ui_theme_v1 *, plainroot_render_command_list_v2 *commands) {
          const auto &binding = *static_cast<Button *>(data);
          const auto &row = *binding.row;
          if (binding.action == MediaAction::mute) {
            return draw_volume_icon(row.card.context_,
                {.description = {}, .percent = static_cast<unsigned>(std::round(std::min(row.volume, 1.0) * 100)),
                 .muted = row.volume == 0, .available = true}, *bounds, commands);
          }
          return draw_control(row.card.context_, binding.action, row.playing, *bounds, commands);
        }, &button) != PLAINROOT_UI_RESULT_OK)
      return false;
  }
  return add(volume, row.slider) && add(list_, row.container);
}

void MediaCard::sync() {
  syncing_ = true;
  const auto &states = provider_.states();
  std::erase_if(rows_, [&](const auto &entry) {
    if (std::ranges::find(states, entry.first, &MediaState::key) != states.end()) return false;
    return plainroot_ui_widget_destroy_subtree_v1(entry.second->container) == PLAINROOT_UI_RESULT_OK;
  });
  for (const auto &state : states) {
    auto entry = rows_.find(state.key);
    if (entry == rows_.end()) {
      auto row = std::make_unique<Row>(*this, state.key);
      if (!build_row(*row)) {
        if (row->container) plainroot_ui_widget_destroy_subtree_v1(row->container);
        continue;
      }
      entry = rows_.emplace(state.key, std::move(row)).first;
    }
    sync_row(*entry->second, state);
  }
  const bool scroll = rows_.size() > visible_rows;
  if (scroll && !scrolling_) {
    plainroot_ui_widget_remove_child_v1(container_, list_);
    add(scroll_, list_);
    add(container_, scroll_);
    plainroot_ui_scroll_area_set_offset_v1(scroll_, 0, 0);
  } else if (!scroll && scrolling_) {
    plainroot_ui_widget_remove_child_v1(scroll_, list_);
    plainroot_ui_widget_remove_child_v1(container_, scroll_);
    add(container_, list_);
  }
  scrolling_ = scroll;
  plainroot_ui_widget_set_visible_v1(container_, !rows_.empty());
  syncing_ = false;
}

void MediaCard::sync_row(Row &row, const MediaState &state) {
  row.playing = state.playing;
  row.volume = state.volume.value_or(0);
  text(row.title, state.title.empty() ? state.player : state.title);
  text(row.artist, state.artist.empty() && !state.title.empty() ? state.player : state.artist);
  plainroot_ui_widget_set_visible_v1(row.artist, !state.artist.empty() || !state.title.empty());
  plainroot_ui_widget_set_visible_v1(row.error, state.failed);
  plainroot_ui_widget_set_enabled_v1(row.slider, state.volume.has_value());
  plainroot_ui_slider_set_value_v1(row.slider, std::min(row.volume, 1.0) * 100);
  const std::array<std::string_view, 4> labels{
      _("Previous track"), state.playing ? _("Pause") : _("Play"), _("Next track"),
      row.volume > 0 ? _("Mute media player") : _("Unmute media player")};
  const std::array enabled{state.can_previous, state.can_playback, state.can_next, state.volume.has_value()};
  for (size_t i = 0; i < row.buttons.size(); ++i) {
    auto *button = row.buttons[i].widget;
    plainroot_ui_widget_set_enabled_v1(button, enabled[i]);
    plainroot_ui_widget_set_accessible_name_v1(button, labels[i].data(), labels[i].size());
    plainroot_ui_widget_set_tooltip_v1(button, labels[i].data(), labels[i].size());
  }
}

}  // namespace plainroot::panel
