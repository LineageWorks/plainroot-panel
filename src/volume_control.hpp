#ifndef PLAINROOT_PANEL_VOLUME_CONTROL_HPP
#define PLAINROOT_PANEL_VOLUME_CONTROL_HPP

#include "audio_volume.hpp"

#include <plainroot/toolkit/toolkit.h>

namespace plainroot::panel {

class AudioVolumeProvider;

int draw_volume_icon(plainroot_ui_context *context, const AudioLevel &level,
                     const plainroot_ui_rect_v1 &bounds, plainroot_render_command_list_v2 *commands);

class VolumeControl final {
 public:
  explicit VolumeControl(AudioVolumeProvider &provider) : provider_(provider) {}
  bool build(plainroot_ui_context *context, plainroot_ui_widget *group,
             plainroot_ui_button_activated_fn open, void *data);
  plainroot_ui_widget *build_page(plainroot_ui_context *context);
  void sync_page();
  bool update(const AudioLevels &levels);
  plainroot_ui_widget *button() const { return button_; }
  plainroot_ui_widget *first_control() const { return controls_[bar_device()].mute; }

 private:
  struct Controls {
    VolumeControl *owner = nullptr;
    AudioDevice device = output_device;
    plainroot_ui_widget *slider = nullptr;
    plainroot_ui_widget *mute = nullptr;
  };

  AudioDevice bar_device() const {
    return levels_[output_device].available ? output_device : input_device;
  }

  AudioVolumeProvider &provider_;
  plainroot_ui_context *bar_context_ = nullptr;
  plainroot_ui_context *page_context_ = nullptr;
  plainroot_ui_widget *group_ = nullptr;
  plainroot_ui_widget *button_ = nullptr;
  plainroot_ui_button_activated_fn opened_ = nullptr;
  void *open_data_ = nullptr;
  AudioLevels levels_;
  std::array<Controls, 2> controls_;
  double scroll_remainder_ = 0;
  bool syncing_ = false;
};

} // namespace plainroot::panel

#endif
