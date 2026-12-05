#pragma once

#include <plainroot/plugins/detail/media_provider.hpp>
#include <plainroot/toolkit/toolkit.h>

#include <array>

namespace plainroot::panel {

using media::MediaAction;
using media::MediaPlayerKey;
using media::MediaProvider;

class MediaCard final {
 public:
  explicit MediaCard(MediaProvider &provider) : provider_(provider) {}
  ~MediaCard() {
    stop_volume_tracking();
    cancel_artwork();
  }
  plainroot_ui_widget *build(plainroot_ui_context *context);
  void attach(plainroot_toolkit_window *window);
  void detach();
  void sync();

 private:
  struct Button {
    MediaCard *card;
    MediaAction action;
    plainroot_ui_widget *widget = nullptr;
  };

  void track_volume();
  void stop_volume_tracking();
  void sync_slider_visibility();
  void sync_artwork();
  void cancel_artwork();
  void sync_artwork_visibility();
  void show_image(const plainroot_toolkit_image_data_v1 &pixels);

  MediaProvider &provider_;
  plainroot_ui_context *context_ = nullptr;
  plainroot_ui_widget *container_ = nullptr;
  plainroot_ui_widget *title_ = nullptr;
  plainroot_ui_widget *artist_ = nullptr;
  plainroot_ui_widget *error_ = nullptr;
  plainroot_ui_widget *artwork_button_ = nullptr;
  plainroot_ui_widget *mute_ = nullptr;
  plainroot_ui_widget *slider_ = nullptr;
  plainroot_ui_widget *image_row_ = nullptr;
  plainroot_ui_widget *image_ = nullptr;
  plainroot_toolkit_window *window_ = nullptr;
  plainroot_render_image_id texture_ = 0;
  std::string artwork_uri_;
  GCancellable *artwork_cancel_ = nullptr;
  bool artwork_ready_ = false;
  bool artwork_expanded_ = true;
  std::optional<MediaPlayerKey> key_;
  unsigned volume_source_ = 0;
  bool pointer_volume_focus_ = false;
  bool syncing_ = false;
  std::array<Button, 3> buttons_{{{this, MediaAction::previous}, {this, MediaAction::playback},
                                  {this, MediaAction::next}}};
};

}  // namespace plainroot::panel
