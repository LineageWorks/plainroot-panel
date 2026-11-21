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

bool add(plainroot_ui_widget *parent, plainroot_ui_widget *child) {
  return plainroot_ui_widget_add_child_v1(parent, child) == PLAINROOT_UI_RESULT_OK;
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
        return static_cast<VolumeControl *>(data)->draw(*bounds, commands);
      }, this) == PLAINROOT_UI_RESULT_OK &&
      plainroot_ui_widget_set_visible_v1(group_, false) == PLAINROOT_UI_RESULT_OK &&
      add(group, button_);
}

int VolumeControl::draw(const plainroot_ui_rect_v1 &bounds,
                         plainroot_render_command_list_v2 *commands) const {
  using plainroot::render::Canvas2D;
  using plainroot::render::Color;
  using plainroot::render::Path;
  if (bounds.width < 22 || bounds.height < 22) return 1;

  Canvas2D canvas(commands, {bounds.x, bounds.y, bounds.width, bounds.height});
  float rgba[4]{};
  plainroot_ui_context_theme_color_v5(bar_context_, PLAINROOT_UI_COLOR_ON_SURFACE_V3, rgba);
  const Color foreground{rgba[0], rgba[1], rgba[2], rgba[3]};
  const float x = bounds.x + (bounds.width - 22) / 2;
  const float y = bounds.y + (bounds.height - 22) / 2;
  Path speaker;
  speaker.move_to({x + 2, y + 8}).line_to({x + 6, y + 8})
      .line_to({x + 11, y + 4}).line_to({x + 11, y + 18})
      .line_to({x + 6, y + 14}).line_to({x + 2, y + 14}).close();
  canvas.fill_path(speaker, foreground);

  const auto &level = levels_[output_device].available ? levels_[output_device]
                                                       : levels_[input_device];
  if (level.muted) {
    canvas.stroke_line({x + 14, y + 8}, {x + 20, y + 14}, foreground, 1.6F);
    canvas.stroke_line({x + 20, y + 8}, {x + 14, y + 14}, foreground, 1.6F);
  } else if (level.percent != 0) {
    Path wave;
    wave.move_to({x + 14, y + 7}).quadratic_to({x + 19, y + 11}, {x + 14, y + 15});
    canvas.stroke_path(wave, foreground, 1.6F);
    if (level.percent >= 50) {
      Path outer;
      outer.move_to({x + 17, y + 4}).quadratic_to({x + 25, y + 11}, {x + 17, y + 18});
      canvas.stroke_path(outer, foreground, 1.6F);
    }
  }
  return canvas.finish();
}

bool VolumeControl::build_popup() {
  popup_context_ = create_status_bar_context(plainroot_i18n_language_tag_v1());
  if (popup_context_ == nullptr) return false;
  float edge = 16;
  float gap = 8;
  plainroot_ui_context_spacing_v2(popup_context_, PLAINROOT_UI_SPACE_4, &edge);
  plainroot_ui_context_spacing_v2(popup_context_, PLAINROOT_UI_SPACE_2, &gap);
  auto *root = plainroot_ui_padding_create_v1(popup_context_, edge, edge, edge, edge, 0);
  auto *sections = plainroot_ui_box_create_v1(
      popup_context_, PLAINROOT_UI_AXIS_VERTICAL, gap, 0);
  if (!add(root, sections) ||
      plainroot_ui_widget_set_surface_color_role_v1(
          root, PLAINROOT_UI_COLOR_SURFACE_CONTAINER_V3) != PLAINROOT_UI_RESULT_OK ||
      plainroot_ui_widget_set_corner_radius_v1(root, 12) != PLAINROOT_UI_RESULT_OK)
    return false;
  for (const auto device : {output_device, input_device}) {
    auto &controls = controls_[device];
    controls.owner = this;
    controls.device = device;
    const std::string_view label = level_name(device);
    const std::string_view mute = device == output_device ? _("Mute output") : _("Mute input");
    controls.slider = plainroot_ui_slider_create_v1(
        popup_context_, label.data(), label.size(), 0, 100, 1, 0, 0,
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
    controls.mute = plainroot_ui_switch_create_v1(
        popup_context_, mute.data(), mute.size(), false, 0,
        [](void *data, plainroot_ui_widget *toggle) {
          auto &controls = *static_cast<Controls *>(data);
          auto &control = *controls.owner;
          uint32_t muted = 0;
          if (!control.syncing_ &&
              plainroot_ui_switch_get_checked_v1(toggle, &muted) == PLAINROOT_UI_RESULT_OK &&
              !control.provider_.set_mute(controls.device, muted != 0)) {
            try { control.sync_popup(); } catch (...) {}
          }
        }, &controls);
    if (!add(sections, controls.slider) ||
        !add(sections, controls.mute) ||
        plainroot_ui_widget_set_accessible_name_v1(
            controls.slider, label.data(), label.size()) != PLAINROOT_UI_RESULT_OK)
      return false;
  }
  return plainroot_ui_context_set_root_v1(popup_context_, root) == PLAINROOT_UI_RESULT_OK;
}

bool VolumeControl::position(plainroot_toolkit_layer_popup_position_v1 &result) const {
  const bool rtl = plainroot_i18n_get_layout_direction_for_tag_v1(
      plainroot_i18n_language_tag_v1()) == PLAINROOT_I18N_LAYOUT_DIRECTION_RTL;
  return panel_popup_position(parent_, button_, 320, 304, !rtl, result);
}

void VolumeControl::show(plainroot_toolkit_window *parent) {
  if (popup_ != nullptr) return;
  if (popup_context_ == nullptr && !build_popup()) {
    if (popup_context_ != nullptr)
      plainroot_ui_context_destroy(std::exchange(popup_context_, nullptr));
    return;
  }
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
      controls_[device].slider, PLAINROOT_UI_ACCESSIBILITY_ACTION_FOCUS);
}

void VolumeControl::close() {
  if (reposition_source_ != 0) g_source_remove(std::exchange(reposition_source_, 0));
  if (popup_ != nullptr) plainroot_toolkit_window_destroy(std::exchange(popup_, nullptr));
  parent_ = nullptr;
}

void VolumeControl::update(const AudioLevels &levels) {
  levels_ = levels;
  const bool available = levels_[output_device].available || levels_[input_device].available;
  (void)plainroot_ui_widget_set_visible_v1(group_, available);
  if (!available) close();
  if (popup_ != nullptr) sync_popup();
}

void VolumeControl::sync_popup() {
  struct Reset {
    bool &value;
    ~Reset() { value = false; }
  } reset{syncing_};
  syncing_ = true;
  for (const auto &controls : controls_) {
    const auto &state = levels_[controls.device];
    const auto label = std::string(level_name(controls.device)) + " · " +
        (state.available ? percentage(state.percent) : _("Unavailable"));
    const std::string_view description = state.available
        ? std::string_view(state.description) : _("No default audio device");
    (void)plainroot_ui_widget_set_text_v1(controls.slider, label.data(), label.size());
    (void)plainroot_ui_widget_set_accessible_description_v1(
        controls.slider, description.data(), description.size());
    (void)plainroot_ui_widget_set_enabled_v1(controls.slider, state.available);
    (void)plainroot_ui_widget_set_enabled_v1(controls.mute, state.available);
    (void)plainroot_ui_slider_set_value_v1(controls.slider, state.percent);
    (void)plainroot_ui_switch_set_checked_v1(controls.mute, state.muted);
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
