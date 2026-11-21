#ifndef PLAINROOT_PANEL_VOLUME_CONTROL_HPP
#define PLAINROOT_PANEL_VOLUME_CONTROL_HPP

#include "audio_volume.hpp"

#include <plainroot/toolkit/toolkit.h>

namespace plainroot::panel {

class AudioVolumeProvider;

class VolumeControl final {
 public:
  VolumeControl(plainroot_toolkit_application *app, AudioVolumeProvider &provider)
      : app_(app), provider_(provider) {}
  ~VolumeControl();

  bool build(plainroot_ui_context *context, plainroot_ui_widget *group,
             plainroot_ui_button_activated_fn open, void *data);
  void show(plainroot_toolkit_window *parent);
  void close();
  void update(const AudioLevels &levels);
  void reposition_after_layout();
  const plainroot_ui_widget *anchor() const { return popup_ != nullptr ? button_ : nullptr; }

 private:
  struct Controls {
    VolumeControl *owner = nullptr;
    AudioDevice device = output_device;
    plainroot_ui_widget *slider = nullptr;
    plainroot_ui_widget *mute = nullptr;
  };

  bool build_popup();
  bool position(plainroot_toolkit_layer_popup_position_v1 &position) const;
  void sync_popup();
  int draw(const plainroot_ui_rect_v1 &bounds,
           plainroot_render_command_list_v2 *commands) const;

  plainroot_toolkit_application *app_;
  AudioVolumeProvider &provider_;
  plainroot_toolkit_window *parent_ = nullptr;
  plainroot_toolkit_window *popup_ = nullptr;
  plainroot_ui_context *bar_context_ = nullptr;
  plainroot_ui_context *popup_context_ = nullptr;
  plainroot_ui_widget *group_ = nullptr;
  plainroot_ui_widget *button_ = nullptr;
  plainroot_ui_button_activated_fn opened_ = nullptr;
  void *open_data_ = nullptr;
  AudioLevels levels_;
  std::array<Controls, 2> controls_;
  unsigned reposition_source_ = 0;
  bool syncing_ = false;
};

} // namespace plainroot::panel

#endif
