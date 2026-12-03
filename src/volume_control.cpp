#include "volume_control.hpp"

#include "audio_volume_provider.hpp"

#include <plainroot/i18n/i18n.h>
#include <plainroot/render/canvas.hpp>
#include <plainroot/ui/style.h>

#include <cmath>
#include <cstdio>
#include <string_view>

namespace plainroot::panel {
namespace {

const char *_(const char *message) {
  return plainroot_i18n_gettext_v1("plainroot-panel", message);
}

const char *_F(const char *message) { return _(message); }

std::string percentage(unsigned value) {
  std::array<char, 32> number{};
  size_t length = 0;
  if (plainroot_i18n_format_number_for_tag_v1(nullptr, value, 1, 0, 0, 0,
          number.data(), number.size(), &length) != PLAINROOT_I18N_RESULT_OK)
    std::snprintf(number.data(), number.size(), "%u", value);
  std::array<char, 64> label{};
  std::snprintf(label.data(), label.size(), _F("%s%%"), number.data());
  return label.data();
}

std::string_view level_name(AudioDevice device) {
  return device == output_device ? _("Output volume") : _("Input volume");
}

std::string_view mute_action(AudioDevice device, bool muted) {
  if (device == output_device) return muted ? _("Unmute output") : _("Mute output");
  return muted ? _("Unmute input") : _("Mute input");
}

bool add(plainroot_ui_widget *parent, plainroot_ui_widget *child) {
  return plainroot_ui_widget_add_child_v1(parent, child) == PLAINROOT_UI_RESULT_OK;
}

unsigned speaker_waves(const AudioLevel &level) {
  if (level.muted || level.percent == 0) return 0;
  return level.percent >= 50 ? 2 : 1;
}

const AudioLevel &bar_audio_level(const AudioLevels &levels) {
  return levels[levels[output_device].available ? output_device : input_device];
}

int draw_audio_icon(plainroot_ui_context *context, AudioDevice device,
                    const AudioLevel &level, const plainroot_ui_rect_v1 &bounds,
                    plainroot_render_command_list_v2 *commands) {
  using plainroot::render::Canvas2D;
  using plainroot::render::Color;
  using plainroot::render::Path;
  if (bounds.width < 22 || bounds.height < 22) return 1;

  Canvas2D canvas(commands, {bounds.x, bounds.y, bounds.width, bounds.height});
  float rgba[4]{};
  plainroot_ui_context_theme_color_v5(context, PLAINROOT_UI_COLOR_ON_SURFACE_V3, rgba);
  const Color foreground{rgba[0], rgba[1], rgba[2], rgba[3]};
  const float x = bounds.x + (bounds.width - 22) / 2;
  const float y = bounds.y + (bounds.height - 22) / 2;
  if (device == input_device) {
    canvas.fill_rect({x + 8, y + 3, 6, 10}, foreground, 3);
    Path cradle;
    cradle.move_to({x + 5, y + 10})
        .cubic_to({x + 5, y + 18}, {x + 17, y + 18}, {x + 17, y + 10});
    canvas.stroke_path(cradle, foreground, 1.6F);
    canvas.stroke_line({x + 11, y + 16}, {x + 11, y + 20}, foreground, 1.6F);
    if (level.muted) {
      float surface[4]{};
      plainroot_ui_context_theme_color_v5(context, PLAINROOT_UI_COLOR_SURFACE_CONTAINER_V3, surface);
      const Color background{surface[0], surface[1], surface[2], surface[3]};
      canvas.stroke_line({x + 4, y + 4}, {x + 18, y + 18}, background, 3.6F);
      canvas.stroke_line({x + 4, y + 4}, {x + 18, y + 18}, foreground, 1.5F);
    }
    return canvas.finish();
  }
  Path speaker;
  speaker.move_to({x + 2, y + 8}).line_to({x + 6, y + 8})
      .line_to({x + 11, y + 4}).line_to({x + 11, y + 18})
      .line_to({x + 6, y + 14}).line_to({x + 2, y + 14}).close();
  canvas.fill_path(speaker, foreground);

  if (level.muted) {
    canvas.stroke_line({x + 14, y + 8}, {x + 20, y + 14}, foreground, 1.6F);
    canvas.stroke_line({x + 20, y + 8}, {x + 14, y + 14}, foreground, 1.6F);
  } else if (const auto waves = speaker_waves(level); waves != 0) {
    Path wave;
    wave.move_to({x + 14, y + 7}).quadratic_to({x + 19, y + 11}, {x + 14, y + 15});
    canvas.stroke_path(wave, foreground, 1.6F);
    if (waves == 2) {
      Path outer;
      outer.move_to({x + 17, y + 4}).quadratic_to({x + 25, y + 11}, {x + 17, y + 18});
      canvas.stroke_path(outer, foreground, 1.6F);
    }
  }
  return canvas.finish();
}

} // namespace

int draw_volume_icon(plainroot_ui_context *context, const AudioLevel &level,
                     const plainroot_ui_rect_v1 &bounds, plainroot_render_command_list_v2 *commands) {
  return draw_audio_icon(context, output_device, level, bounds, commands);
}

bool VolumeControl::build(plainroot_ui_context *context, plainroot_ui_widget *group,
                          plainroot_ui_button_activated_fn open, void *data) {
  bar_context_ = context;
  group_ = group;
  opened_ = open;
  open_data_ = data;
  // The widget shares one callback-data slot between activation and rendering.
  button_ = plainroot_ui_button_create_v1(context, "", 0, 0,
      [](void *data, plainroot_ui_widget *button) {
        const auto &control = *static_cast<VolumeControl *>(data);
        control.opened_(control.open_data_, button);
      }, this);
  constexpr std::string_view style_class = "panel-volume";
  const std::string_view label = _("Volume");
  const std::string_view hint = _("Scroll or press + or - to adjust volume. Press M to mute or unmute.");
  return button_ != nullptr &&
      plainroot_ui_widget_set_minimum_size_v1(button_, 40, 0) == PLAINROOT_UI_RESULT_OK &&
      plainroot_ui_widget_set_style_classes_v1(button_, style_class.data(), style_class.size()) ==
          PLAINROOT_UI_RESULT_OK &&
      plainroot_ui_button_set_style_v1(button_, PLAINROOT_UI_BUTTON_STYLE_FLAT) ==
          PLAINROOT_UI_RESULT_OK &&
      plainroot_ui_widget_set_accessible_name_v1(button_, label.data(), label.size()) ==
          PLAINROOT_UI_RESULT_OK &&
      plainroot_ui_widget_set_accessible_description_v1(button_, hint.data(), hint.size()) ==
          PLAINROOT_UI_RESULT_OK &&
      plainroot_ui_widget_set_render_callback_v1(button_, [](void *data,
          const plainroot_ui_rect_v1 *bounds, const plainroot_ui_theme_v1 *,
          plainroot_render_command_list_v2 *commands) {
        const auto &control = *static_cast<VolumeControl *>(data);
        return draw_audio_icon(control.bar_context_, control.bar_device(),
                               bar_audio_level(control.levels_), *bounds, commands);
      }, this) == PLAINROOT_UI_RESULT_OK &&
      plainroot_ui_widget_set_visible_v1(group_, false) == PLAINROOT_UI_RESULT_OK &&
      plainroot_ui_widget_set_input_callbacks_v1(button_, nullptr,
          [](void *data, plainroot_ui_widget *, const char *text, uint32_t length, uint8_t *handled) {
            auto &control = *static_cast<VolumeControl *>(data);
            const std::string_view key(text, length);
            const auto device = control.bar_device();
            if (key == "+" || key == "-") {
              control.provider_.adjust_volume(device, key == "+" ? 5 : -5);
              *handled = 1;
            } else if (key == "m" || key == "M") {
              control.provider_.toggle_mute(device);
              *handled = 1;
            }
            return PLAINROOT_UI_RESULT_OK;
          }, [](void *data, plainroot_ui_widget *, float, float dy, uint8_t *handled) {
            auto &control = *static_cast<VolumeControl *>(data);
            if (dy != 0 && std::isfinite(dy)) {
              // Preserve small touchpad deltas. Ten axis units is a typical wheel detent.
              double steps = 0;
              control.scroll_remainder_ = std::modf(control.scroll_remainder_ - dy * 0.5, &steps);
              if (steps != 0) control.provider_.adjust_volume(control.bar_device(), steps);
              *handled = 1;
            }
            return PLAINROOT_UI_RESULT_OK;
          }, this) == PLAINROOT_UI_RESULT_OK && add(group, button_);
}

plainroot_ui_widget *VolumeControl::build_page(plainroot_ui_context *context) {
  page_context_ = context;
  float gap = 8;
  plainroot_ui_context_spacing_v2(context, PLAINROOT_UI_SPACE_2, &gap);
  auto *sections = plainroot_ui_box_create_v1(context, PLAINROOT_UI_AXIS_VERTICAL, gap, 0);
  for (const auto device : {output_device, input_device}) {
    auto &controls = controls_[device];
    controls.owner = this;
    controls.device = device;
    auto *row = plainroot_ui_box_create_v1(page_context_, PLAINROOT_UI_AXIS_HORIZONTAL, gap, 0);
    auto *icon = plainroot_ui_alignment_create_v1(
        page_context_, PLAINROOT_UI_ALIGN_CENTER, PLAINROOT_UI_ALIGN_CENTER, 0);
    const std::string_view label = level_name(device);
    controls.slider = plainroot_ui_slider_create_v1(
        page_context_, label.data(), label.size(), 0, 100, 1, 0, 1,
        [](void *data, plainroot_ui_widget *slider) {
          auto &controls = *static_cast<Controls *>(data);
          auto &control = *controls.owner;
          double value = 0;
          if (!control.syncing_ &&
              plainroot_ui_slider_get_value_v1(slider, &value) == PLAINROOT_UI_RESULT_OK &&
              !control.provider_.set_volume(controls.device, value)) {
            try { control.sync_page(); } catch (...) {}
          }
        }, &controls);
    controls.mute = plainroot_ui_button_create_v1(page_context_, "", 0, 0,
        [](void *data, plainroot_ui_widget *) {
          auto &controls = *static_cast<Controls *>(data);
          auto &control = *controls.owner;
          control.provider_.toggle_mute(controls.device);
        }, &controls);
    if (!add(sections, row) || !add(row, icon) || !add(icon, controls.mute) ||
        !add(row, controls.slider) ||
        plainroot_ui_widget_set_minimum_size_v1(controls.mute, 48, 48) != PLAINROOT_UI_RESULT_OK ||
        plainroot_ui_button_set_style_v1(controls.mute, PLAINROOT_UI_BUTTON_STYLE_FLAT) !=
            PLAINROOT_UI_RESULT_OK ||
        plainroot_ui_widget_set_style_classes_v1(controls.mute, "volume-mute", 11) !=
            PLAINROOT_UI_RESULT_OK ||
        plainroot_ui_widget_set_style_classes_v1(controls.slider, "volume-level", 12) !=
            PLAINROOT_UI_RESULT_OK ||
        plainroot_ui_widget_set_render_callback_v1(controls.mute, [](void *data,
            const plainroot_ui_rect_v1 *bounds, const plainroot_ui_theme_v1 *,
            plainroot_render_command_list_v2 *commands) {
          const auto &controls = *static_cast<Controls *>(data);
          const auto &control = *controls.owner;
          return draw_audio_icon(control.page_context_, controls.device,
              control.levels_[controls.device], *bounds, commands);
        }, &controls) != PLAINROOT_UI_RESULT_OK ||
        plainroot_ui_widget_set_accessible_name_v1(
            controls.slider, label.data(), label.size()) != PLAINROOT_UI_RESULT_OK)
      return nullptr;
  }
  return sections;
}

bool VolumeControl::update(const AudioLevels &levels) {
  const auto &previous = bar_audio_level(levels_);
  const auto &next = bar_audio_level(levels);
  const bool visibility_changed = previous.available != next.available;
  const bool icon_changed = next.available &&
      (previous.muted != next.muted || speaker_waves(previous) != speaker_waves(next));
  if (visibility_changed) (void)plainroot_ui_widget_set_visible_v1(group_, next.available);
  const auto previous_device = bar_device();
  levels_ = levels;
  if (previous_device != bar_device() || next.muted || !next.available) scroll_remainder_ = 0;

  return visibility_changed || icon_changed || previous_device != bar_device();
}

void VolumeControl::sync_page() {
  struct Reset {
    bool &value;
    ~Reset() { value = false; }
  } reset{syncing_};
  syncing_ = true;
  for (const auto &controls : controls_) {
    const auto &state = levels_[controls.device];
    const auto label = std::string(controls.device == output_device ? _("Output") : _("Input")) + " · " +
        (state.available ? percentage(state.percent) : _("Unavailable"));
    const auto action = mute_action(controls.device, state.muted);
    const std::string_view description = state.available
        ? std::string_view(state.description) : _("No default audio device");
    (void)plainroot_ui_widget_set_text_v1(controls.slider, label.data(), label.size());
    (void)plainroot_ui_widget_set_accessible_description_v1(
        controls.slider, description.data(), description.size());
    (void)plainroot_ui_widget_set_accessible_name_v1(
        controls.mute, action.data(), action.size());
    (void)plainroot_ui_widget_set_enabled_v1(controls.slider, state.available && !state.muted);
    (void)plainroot_ui_widget_set_enabled_v1(controls.mute, state.available);
    (void)plainroot_ui_slider_set_value_v1(controls.slider, state.percent);
  }
}

} // namespace plainroot::panel
