#include "volume_control.hpp"

#include "audio_volume_provider.hpp"
#include "panel_popup.hpp"
#include "status_bar_view.hpp"

#include <plainroot/i18n/i18n.h>
#include <plainroot/render/canvas.hpp>
#include <plainroot/ui/style.h>

#include <glib.h>

#include <cstdio>
#include <string_view>
#include <utility>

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

VolumeControl::~VolumeControl() {
  close();
  if (popup_context_ != nullptr) {
    plainroot_toolkit_application_unfollow_active_theme_v1(app_, popup_context_);
    plainroot_ui_context_destroy(popup_context_);
  }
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
  return button_ != nullptr &&
      plainroot_ui_widget_set_minimum_size_v1(button_, 40, 0) == PLAINROOT_UI_RESULT_OK &&
      plainroot_ui_widget_set_style_classes_v1(button_, style_class.data(), style_class.size()) ==
          PLAINROOT_UI_RESULT_OK &&
      plainroot_ui_button_set_style_v1(button_, PLAINROOT_UI_BUTTON_STYLE_FLAT) ==
          PLAINROOT_UI_RESULT_OK &&
      plainroot_ui_widget_set_accessible_name_v1(button_, label.data(), label.size()) ==
          PLAINROOT_UI_RESULT_OK &&
      plainroot_ui_widget_set_render_callback_v1(button_, [](void *data,
          const plainroot_ui_rect_v1 *bounds, const plainroot_ui_theme_v1 *,
          plainroot_render_command_list_v2 *commands) {
        const auto &control = *static_cast<VolumeControl *>(data);
        return draw_audio_icon(control.bar_context_, output_device,
                               bar_audio_level(control.levels_), *bounds, commands);
      }, this) == PLAINROOT_UI_RESULT_OK &&
      plainroot_ui_widget_set_visible_v1(group_, false) == PLAINROOT_UI_RESULT_OK &&
      add(group, button_);
}

bool VolumeControl::build_popup(const plainroot_toolkit_font_set *fonts) {
  popup_context_ = create_status_bar_context(plainroot_i18n_language_tag_v1(), fonts);
  if (popup_context_ == nullptr) return false;
  float edge = 16;
  float gap = 8;
  plainroot_ui_context_spacing_v2(popup_context_, PLAINROOT_UI_SPACE_4, &edge);
  plainroot_ui_context_spacing_v2(popup_context_, PLAINROOT_UI_SPACE_2, &gap);
  auto *root = plainroot_ui_padding_create_v1(popup_context_, edge, edge, edge, edge, 0);
  auto *sections = plainroot_ui_box_create_v1(
      popup_context_, PLAINROOT_UI_AXIS_VERTICAL, gap, 0);
  constexpr std::string_view stylesheet = R"(
    .volume-mute { padding: 0px; border-radius: 24px; }
    .volume-mute:disabled { opacity: 0.38; }
    .volume-level:disabled { opacity: 0.38; }
  )";
  if (plainroot_ui_context_set_stylesheet_v1(popup_context_, stylesheet.data(),
          stylesheet.size()) != PLAINROOT_UI_RESULT_OK ||
      !add(root, sections) ||
      plainroot_ui_widget_set_surface_color_role_v1(
          root, PLAINROOT_UI_COLOR_SURFACE_CONTAINER_V3) != PLAINROOT_UI_RESULT_OK ||
      plainroot_ui_widget_set_corner_radius_v1(root, 12) != PLAINROOT_UI_RESULT_OK)
    return false;
  for (const auto device : {output_device, input_device}) {
    auto &controls = controls_[device];
    controls.owner = this;
    controls.device = device;
    auto *row = plainroot_ui_box_create_v1(popup_context_, PLAINROOT_UI_AXIS_HORIZONTAL, gap, 0);
    auto *icon = plainroot_ui_alignment_create_v1(
        popup_context_, PLAINROOT_UI_ALIGN_CENTER, PLAINROOT_UI_ALIGN_CENTER, 0);
    const std::string_view label = level_name(device);
    controls.slider = plainroot_ui_slider_create_v1(
        popup_context_, label.data(), label.size(), 0, 100, 1, 0, 1,
        [](void *data, plainroot_ui_widget *slider) {
          auto &controls = *static_cast<Controls *>(data);
          auto &control = *controls.owner;
          double value = 0;
          if (!control.syncing_ &&
              plainroot_ui_slider_get_value_v1(slider, &value) == PLAINROOT_UI_RESULT_OK &&
              !control.provider_.set_volume(controls.device, value)) {
            try { control.sync_popup(); } catch (...) {}
          }
        }, &controls);
    controls.mute = plainroot_ui_button_create_v1(popup_context_, "", 0, 0,
        [](void *data, plainroot_ui_widget *) {
          auto &controls = *static_cast<Controls *>(data);
          auto &control = *controls.owner;
          (void)control.provider_.set_mute(controls.device, !control.levels_[controls.device].muted);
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
          return draw_audio_icon(control.popup_context_, controls.device,
              control.levels_[controls.device], *bounds, commands);
        }, &controls) != PLAINROOT_UI_RESULT_OK ||
        plainroot_ui_widget_set_accessible_name_v1(
            controls.slider, label.data(), label.size()) != PLAINROOT_UI_RESULT_OK)
      return false;
  }
  return plainroot_ui_context_set_root_v1(popup_context_, root) == PLAINROOT_UI_RESULT_OK;
}

bool VolumeControl::position(plainroot_toolkit_layer_popup_position_v1 &result) const {
  const bool rtl = plainroot_i18n_get_layout_direction_for_tag_v1(
      plainroot_i18n_language_tag_v1()) == PLAINROOT_I18N_LAYOUT_DIRECTION_RTL;
  return panel_popup_position(parent_, button_, 320, 200, !rtl, result);
}

bool VolumeControl::prepare(const plainroot_toolkit_font_set *fonts) {
  if (popup_context_ != nullptr || build_popup(fonts)) return true;
  if (popup_context_ != nullptr)
    plainroot_ui_context_destroy(std::exchange(popup_context_, nullptr));
  return false;
}

void VolumeControl::show(plainroot_toolkit_window *parent) {
  if (popup_ != nullptr || !prepare()) return;
  parent_ = parent;
  sync_popup();
  plainroot_toolkit_layer_popup_options_v1 options{};
  options.struct_size = sizeof(options);
  options.grab = 1;
  options.ui_context = popup_context_;
  if (!position(options.position) ||
      plainroot_toolkit_window_create_layer_popup_v1(
          parent, &options, [](void *data, plainroot_toolkit_window *) {
            static_cast<VolumeControl *>(data)->close();
            return 1;
          }, this, &popup_, nullptr, 0) != PLAINROOT_TOOLKIT_RESULT_OK)
    return;

  const auto device = levels_[output_device].available ? output_device : input_device;
  (void)plainroot_ui_widget_accessibility_perform_action_v1(
      controls_[device].mute, PLAINROOT_UI_ACCESSIBILITY_ACTION_FOCUS);
}

void VolumeControl::close() {
  if (reposition_source_ != 0) g_source_remove(std::exchange(reposition_source_, 0));
  if (popup_ != nullptr) plainroot_toolkit_window_destroy(std::exchange(popup_, nullptr));
  parent_ = nullptr;
}

bool VolumeControl::update(const AudioLevels &levels) {
  const auto &previous = bar_audio_level(levels_);
  const auto &next = bar_audio_level(levels);
  const bool visibility_changed = previous.available != next.available;
  const bool icon_changed = next.available &&
      (previous.muted != next.muted || speaker_waves(previous) != speaker_waves(next));
  if (visibility_changed) (void)plainroot_ui_widget_set_visible_v1(group_, next.available);
  levels_ = levels;
  if (!next.available) close();
  if (popup_ != nullptr) sync_popup();
  return visibility_changed || icon_changed;
}

void VolumeControl::sync_popup() {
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
  if (popup_ != nullptr) (void)plainroot_toolkit_window_request_redraw(popup_);
}

void VolumeControl::reposition_after_layout() {
  if (popup_ == nullptr || reposition_source_ != 0) return;
  reposition_source_ = g_idle_add([](void *data) -> gboolean {
    auto &control = *static_cast<VolumeControl *>(data);
    control.reposition_source_ = 0;
    plainroot_toolkit_layer_popup_position_v1 position{};
    if (!control.position(position) ||
        plainroot_toolkit_layer_popup_reposition_v1(control.popup_, &position) !=
            PLAINROOT_TOOLKIT_RESULT_OK)
      control.close();
    return G_SOURCE_REMOVE;
  }, this);
}

} // namespace plainroot::panel
