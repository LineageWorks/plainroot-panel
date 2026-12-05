#include "media_card.hpp"
#include <plainroot/plugins/detail/media_artwork.hpp>
#include "volume_control.hpp"

#include <plainroot/i18n/i18n.h>
#include <plainroot/render/canvas.hpp>
#include <plainroot/ui/style.h>
#include <algorithm>
#include <cmath>
#include <memory>
#include <string_view>

namespace plainroot::panel {
namespace {
const char *_(const char *message) { return plainroot_i18n_gettext_v1("plainroot-panel", message); }

uint32_t widget_state(const plainroot_ui_widget *widget) {
  plainroot_ui_accessibility_info_v1 info{};
  info.struct_size = sizeof(info);
  (void)plainroot_ui_widget_accessibility_v1(widget, &info);
  return info.state;
}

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
  key_.reset();
  container_ = plainroot_ui_card_create_v1(context, PLAINROOT_UI_CARD_FILLED, 0);
  auto *inset = plainroot_ui_padding_create_v1(context, 12, 6, 12, 6, 0);
  auto *column = plainroot_ui_box_create_v1(context, PLAINROOT_UI_AXIS_VERTICAL, 4, 0);
  auto *header = plainroot_ui_box_create_v1(context, PLAINROOT_UI_AXIS_HORIZONTAL, 8, 0);
  auto *details = plainroot_ui_box_create_v1(context, PLAINROOT_UI_AXIS_VERTICAL, 0, 1);
  auto *control_row = plainroot_ui_box_create_v1(context, PLAINROOT_UI_AXIS_HORIZONTAL, 0, 0);
  auto *playback_slot = plainroot_ui_alignment_create_v1(
      context, PLAINROOT_UI_ALIGN_STRETCH, PLAINROOT_UI_ALIGN_END, 0);
  auto *playback_inset = plainroot_ui_padding_create_v1(context, 0, 0, 0, 4, 0);
  auto *button_row = plainroot_ui_box_create_v1(context, PLAINROOT_UI_AXIS_HORIZONTAL, 0, 0);
  auto *playback = plainroot_ui_box_create_v1(context, PLAINROOT_UI_AXIS_HORIZONTAL, 0, 0);
  auto *slider_slot = plainroot_ui_alignment_create_v1(
      context, PLAINROOT_UI_ALIGN_STRETCH, PLAINROOT_UI_ALIGN_END, 1);
  auto *trailing_space = plainroot_ui_box_create_v1(context, PLAINROOT_UI_AXIS_HORIZONTAL, 0, 1);
  image_row_ = plainroot_ui_alignment_create_v1(context, PLAINROOT_UI_ALIGN_CENTER, PLAINROOT_UI_ALIGN_CENTER, 0);
  image_ = plainroot_ui_image_create_v2(context, 0, 1, 1, 256, 144, PLAINROOT_UI_IMAGE_FIT_CONTAIN,
                                      nullptr, 0, 1, 0);
  title_ = plainroot_ui_label_create_v1(context, "", 0, PLAINROOT_UI_COLOR_ON_SURFACE_V3, 0);
  artist_ = plainroot_ui_label_create_v1(context, "", 0, PLAINROOT_UI_COLOR_ON_SURFACE_VARIANT_V3, 0);
  const std::string_view error = _("Could not control playback.");
  error_ = plainroot_ui_icon_create_v1(context, PLAINROOT_UI_ICON_INFO, 18, PLAINROOT_UI_COLOR_ERROR_V3,
                                     error.data(), error.size(), 0);
  artwork_button_ = plainroot_ui_button_create_v1(context, "", 0, 0,
      [](void *data, plainroot_ui_widget *) {
        auto &card = *static_cast<MediaCard *>(data);
        card.artwork_expanded_ = !card.artwork_expanded_;
        card.sync_artwork_visibility();
      }, this);
  slider_ = plainroot_ui_slider_create_v1(context, "", 0, 0, 100, 1, 0, 1,
      [](void *data, plainroot_ui_widget *slider) {
        auto &card = *static_cast<MediaCard *>(data);
        double value = 0;
        if (!card.syncing_ && card.key_ &&
            plainroot_ui_slider_get_value_v1(slider, &value) == PLAINROOT_UI_RESULT_OK)
          card.provider_.set_volume(*card.key_, value / 100);
      }, this);
  mute_ = plainroot_ui_button_create_v1(context, "", 0, 0,
      [](void *data, plainroot_ui_widget *) {
        auto &card = *static_cast<MediaCard *>(data);
        if (card.key_) card.provider_.activate(*card.key_, MediaAction::mute);
      }, this);

  const std::string_view volume_name = _("Volume");
  // Reserve space for the native slider so revealing it doesn't move the
  // playback buttons or the sections below the media card.
  constexpr float slider_width = 180.0F;
  constexpr float control_row_height = 68.0F;
  if (!add(container_, inset) || !add(inset, column) ||
      !add(column, header) || !add(header, details) || !add(header, error_) ||
      !add(header, artwork_button_) ||
      !add(column, image_row_) || !add(image_row_, image_) ||
      !add(column, control_row) || !add(control_row, playback_slot) ||
      !add(playback_slot, playback_inset) || !add(playback_inset, button_row) || !add(button_row, playback) ||
      !add(control_row, slider_slot) || !add(slider_slot, slider_) || !add(control_row, trailing_space) ||
      !add(details, title_) || !add(details, artist_) ||
      plainroot_ui_widget_set_minimum_size_v1(control_row, 0, control_row_height) != PLAINROOT_UI_RESULT_OK ||
      plainroot_ui_widget_set_minimum_size_v1(trailing_space, slider_width, 0) != PLAINROOT_UI_RESULT_OK ||
      plainroot_ui_widget_set_minimum_size_v1(slider_slot, slider_width, 0) != PLAINROOT_UI_RESULT_OK ||
      plainroot_ui_widget_set_style_classes_v1(container_, "panel-app-card", 14) != PLAINROOT_UI_RESULT_OK ||
      plainroot_ui_label_set_typography_v1(title_, PLAINROOT_UI_LABEL_TITLE_SMALL) != PLAINROOT_UI_RESULT_OK ||
      plainroot_ui_label_set_typography_v1(artist_, PLAINROOT_UI_LABEL_BODY_SMALL) != PLAINROOT_UI_RESULT_OK ||
      plainroot_ui_widget_set_text_direction_v1(playback, PLAINROOT_UI_TEXT_LTR) != PLAINROOT_UI_RESULT_OK ||
      plainroot_ui_widget_set_tooltip_v1(error_, error.data(), error.size()) != PLAINROOT_UI_RESULT_OK ||
      plainroot_ui_widget_set_accessible_name_v1(slider_, volume_name.data(), volume_name.size()) !=
          PLAINROOT_UI_RESULT_OK ||
      plainroot_ui_widget_set_style_classes_v1(slider_, "volume-level", 12) != PLAINROOT_UI_RESULT_OK)
    return nullptr;

  if (plainroot_ui_widget_set_minimum_size_v1(artwork_button_, 40, 40) != PLAINROOT_UI_RESULT_OK ||
      plainroot_ui_widget_set_style_classes_v1(artwork_button_, "panel-media-control", 19) != PLAINROOT_UI_RESULT_OK ||
      plainroot_ui_button_set_style_v1(artwork_button_, PLAINROOT_UI_BUTTON_STYLE_FLAT) != PLAINROOT_UI_RESULT_OK ||
      plainroot_ui_widget_set_render_callback_v1(artwork_button_, [](void *data, const plainroot_ui_rect_v1 *bounds,
          const plainroot_ui_theme_v1 *, plainroot_render_command_list_v2 *commands) {
        const auto &card = *static_cast<MediaCard *>(data);
        render::Canvas2D canvas(commands, {bounds->x, bounds->y, bounds->width, bounds->height});
        float rgba[4]{};
        plainroot_ui_context_theme_color_v5(card.context_, PLAINROOT_UI_COLOR_ON_SURFACE_VARIANT_V3, rgba);
        const render::Color color{rgba[0], rgba[1], rgba[2], rgba[3]};
        const float x = bounds->x + bounds->width / 2;
        const float y = bounds->y + bounds->height / 2;
        const float direction = card.artwork_expanded_ ? -1.0F : 1.0F;
        render::Path chevron;
        chevron.move_to({x - 5, y - 2.5F * direction})
            .line_to({x, y + 2.5F * direction}).line_to({x + 5, y - 2.5F * direction});
        canvas.stroke_path(chevron, color, 2);
        return canvas.finish() ? 1 : 0;
      }, this) != PLAINROOT_UI_RESULT_OK)
    return nullptr;

  for (auto &button : buttons_) {
    button.widget = plainroot_ui_button_create_v1(context, "", 0, 0, [](void *data, plainroot_ui_widget *) {
      const auto &binding = *static_cast<Button *>(data);
      if (binding.card->key_)
        binding.card->provider_.activate(*binding.card->key_, binding.action);
    }, &button);
    const auto style = button.action == MediaAction::playback
        ? PLAINROOT_UI_BUTTON_STYLE_FILLED_TONAL : PLAINROOT_UI_BUTTON_STYLE_FLAT;
    constexpr std::string_view style_class = "panel-media-control";
    if (!add(playback, button.widget) ||
        plainroot_ui_button_set_style_v1(button.widget, style) != PLAINROOT_UI_RESULT_OK ||
        plainroot_ui_widget_set_style_classes_v1(button.widget, style_class.data(), style_class.size()) !=
            PLAINROOT_UI_RESULT_OK ||
        plainroot_ui_widget_set_minimum_size_v1(button.widget, 40, 40) != PLAINROOT_UI_RESULT_OK ||
        plainroot_ui_widget_set_render_callback_v1(button.widget, [](void *data, const plainroot_ui_rect_v1 *bounds,
            const plainroot_ui_theme_v1 *, plainroot_render_command_list_v2 *commands) {
          const auto &binding = *static_cast<Button *>(data);
          const auto &state = binding.card->provider_.state();
          return draw_control(binding.card->context_, binding.action, state && state->playing, *bounds, commands);
        }, &button) != PLAINROOT_UI_RESULT_OK)
      return nullptr;
  }
  if (!add(button_row, mute_) ||
      plainroot_ui_widget_set_minimum_size_v1(mute_, 40, 40) != PLAINROOT_UI_RESULT_OK ||
      plainroot_ui_widget_set_style_classes_v1(mute_, "panel-media-control", 19) != PLAINROOT_UI_RESULT_OK ||
      plainroot_ui_button_set_style_v1(mute_, PLAINROOT_UI_BUTTON_STYLE_FLAT) != PLAINROOT_UI_RESULT_OK ||
      plainroot_ui_widget_set_render_callback_v1(mute_, [](void *data, const plainroot_ui_rect_v1 *bounds,
          const plainroot_ui_theme_v1 *, plainroot_render_command_list_v2 *commands) {
        const auto &card = *static_cast<MediaCard *>(data);
        const auto &state = card.provider_.state();
        const double volume = state ? state->volume.value_or(0) : 0;
        return draw_volume_icon(card.context_,
            {.description = {}, .percent = static_cast<unsigned>(std::round(std::min(volume, 1.0) * 100)),
             .muted = volume == 0, .available = true}, *bounds, commands);
      }, this) != PLAINROOT_UI_RESULT_OK)
    return nullptr;

  for (auto *control : {mute_, slider_}) {
    if (plainroot_ui_widget_set_input_callbacks_v1(control,
          [](void *data, plainroot_ui_widget *, const plainroot_ui_event_v1 *event, uint8_t *) {
            auto &card = *static_cast<MediaCard *>(data);
            if (event->type == PLAINROOT_UI_EVENT_POINTER_DOWN) card.pointer_volume_focus_ = true;
            if (event->type == PLAINROOT_UI_EVENT_KEY_DOWN) {
              card.pointer_volume_focus_ = false;
              card.sync_slider_visibility();
            }
            return PLAINROOT_UI_RESULT_OK;
          }, nullptr, nullptr, this) != PLAINROOT_UI_RESULT_OK)
      return nullptr;
  }
  (void)plainroot_ui_widget_set_visible_v1(slider_, false);
  sync_artwork_visibility();
  sync();
  return container_;
}

void MediaCard::track_volume() {
  const auto &state = provider_.state();
  if (!window_ || !state || !state->volume || volume_source_) return;
  // Hover and focus are exposed as widget state. Sample only while this
  // popup has a player with adjustable volume.
  volume_source_ = g_timeout_add(33, [](void *data) -> gboolean {
    static_cast<MediaCard *>(data)->sync_slider_visibility();
    return G_SOURCE_CONTINUE;
  }, this);
}

void MediaCard::stop_volume_tracking() {
  if (volume_source_) g_source_remove(std::exchange(volume_source_, 0));
  pointer_volume_focus_ = false;
}

void MediaCard::sync_slider_visibility() {
  const auto &state = provider_.state();
  const uint32_t interaction = widget_state(mute_) | widget_state(slider_);
  const bool focused = (interaction & PLAINROOT_UI_WIDGET_STATE_FOCUSED) != 0;
  if (!focused) pointer_volume_focus_ = false;
  const bool engaged = (interaction & (PLAINROOT_UI_WIDGET_STATE_HOVERED | PLAINROOT_UI_WIDGET_STATE_PRESSED)) ||
      (focused && !pointer_volume_focus_);
  const bool visible = state && state->volume && engaged;
  uint8_t was_visible = 0;
  (void)plainroot_ui_widget_get_visible_v1(slider_, &was_visible);
  if (visible == (was_visible != 0)) return;
  (void)plainroot_ui_widget_set_visible_v1(slider_, visible);
  if (window_) plainroot_toolkit_window_request_redraw(window_);
}

void MediaCard::sync() {
  const auto &state = provider_.state();
  plainroot_ui_widget_set_visible_v1(container_, state.has_value());
  if (state && state->volume) {
    track_volume();
  } else {
    stop_volume_tracking();
    (void)plainroot_ui_widget_set_visible_v1(slider_, false);
  }
  sync_artwork();
  if (!state) {
    key_.reset();
    return;
  }
  key_ = state->key;
  text(title_, state->title.empty() ? state->player : state->title);
  text(artist_, state->artist.empty() && !state->title.empty() ? state->player : state->artist);
  plainroot_ui_widget_set_visible_v1(artist_, !state->artist.empty() || !state->title.empty());
  plainroot_ui_widget_set_visible_v1(error_, state->failed);
  plainroot_ui_widget_set_enabled_v1(mute_, state->volume.has_value());
  const double volume = state->volume.value_or(0);
  const std::string_view mute_label = volume > 0 ? _("Mute media player") : _("Unmute media player");
  plainroot_ui_widget_set_accessible_name_v1(mute_, mute_label.data(), mute_label.size());
  plainroot_ui_widget_set_tooltip_v1(mute_, mute_label.data(), mute_label.size());
  syncing_ = true;
  plainroot_ui_slider_set_value_v1(slider_, std::min(volume, 1.0) * 100);
  syncing_ = false;
  const std::array<std::string_view, 3> labels{
      _("Previous track"), state->playing ? _("Pause") : _("Play"), _("Next track")};
  const std::array enabled{state->can_previous, state->can_playback, state->can_next};
  for (size_t i = 0; i < buttons_.size(); ++i) {
    auto *button = buttons_[i].widget;
    plainroot_ui_widget_set_enabled_v1(button, enabled[i]);
    plainroot_ui_widget_set_accessible_name_v1(button, labels[i].data(), labels[i].size());
    plainroot_ui_widget_set_tooltip_v1(button, labels[i].data(), labels[i].size());
  }
}

void MediaCard::attach(plainroot_toolkit_window *window) {
  window_ = window;
  track_volume();
  sync_artwork();
}

void MediaCard::cancel_artwork() {
  if (artwork_cancel_) g_cancellable_cancel(artwork_cancel_);
  g_clear_object(&artwork_cancel_);
  artwork_uri_.clear();
  artwork_ready_ = false;
}

void MediaCard::detach() {
  const bool attached = std::exchange(window_, nullptr) != nullptr;
  stop_volume_tracking();
  texture_ = 0;
  cancel_artwork();
  if (!attached) return;
  (void)plainroot_ui_widget_set_visible_v1(slider_, false);
  (void)plainroot_ui_image_set_resource_v1(image_, 0, 1, 1);
  sync_artwork_visibility();
}

void MediaCard::sync_artwork_visibility() {
  (void)plainroot_ui_widget_set_visible_v1(artwork_button_, artwork_ready_);
  (void)plainroot_ui_widget_set_visible_v1(image_row_, artwork_ready_ && artwork_expanded_);
  const std::string_view label = artwork_expanded_ ? _("Hide artwork") : _("Show artwork");
  (void)plainroot_ui_widget_set_accessible_name_v1(artwork_button_, label.data(), label.size());
  (void)plainroot_ui_widget_set_tooltip_v1(artwork_button_, label.data(), label.size());
}

void MediaCard::show_image(const plainroot_toolkit_image_data_v1 &pixels) {
  const auto result = texture_ == 0
      ? plainroot_toolkit_window_create_image_v1(window_, &pixels, &texture_, nullptr, 0)
      : plainroot_toolkit_window_update_image_v1(window_, texture_, &pixels, nullptr, 0);
  if (result != PLAINROOT_TOOLKIT_RESULT_OK) return;
  (void)plainroot_ui_image_set_resource_v1(image_, texture_, pixels.width, pixels.height);
  artwork_ready_ = true;
  sync_artwork_visibility();
  plainroot_toolkit_window_request_redraw(window_);
}

void MediaCard::sync_artwork() {
  if (!window_) return;
  const auto &state = provider_.state();
  const std::string_view uri = state ? std::string_view(state->artwork_uri) : std::string_view{};
  if (artwork_uri_ == uri) return;
  cancel_artwork();
  sync_artwork_visibility();
  if (uri.empty()) return;
  artwork_uri_ = uri;
  artwork_cancel_ = g_cancellable_new();
  media::load_media_artwork(artwork_uri_.c_str(), artwork_cancel_, [](GObject *, GAsyncResult *result, void *data) {
    auto *task = G_TASK(result);
    if (g_cancellable_is_cancelled(g_task_get_cancellable(task))) return;
    auto &card = *static_cast<MediaCard *>(data);
    const std::unique_ptr<plainroot_image, decltype(&plainroot_image_destroy)> artwork(
        static_cast<plainroot_image *>(g_task_propagate_pointer(task, nullptr)), plainroot_image_destroy);
    plainroot_image_data_v1 pixels{};
    pixels.struct_size = sizeof(pixels);
    if (artwork && plainroot_image_get_data_v1(artwork.get(), &pixels) == PLAINROOT_IMAGE_RESULT_OK) {
      const plainroot_toolkit_image_data_v1 data{sizeof(data), pixels.width, pixels.height,
          pixels.row_stride, pixels.rgba, pixels.byte_count};
      card.show_image(data);
    }
  }, this);
}

}  // namespace plainroot::panel
