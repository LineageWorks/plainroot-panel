#pragma once

#include "media_provider.hpp"
#include <plainroot/toolkit/toolkit.h>

#include <array>

namespace plainroot::panel {

class MediaCard final {
 public:
  explicit MediaCard(MediaProvider &provider) : provider_(provider) {}
  ~MediaCard() { cancel_artwork(); }
  plainroot_ui_widget *build(plainroot_ui_context *context);
  void attach(plainroot_toolkit_window *window);
  void detach();
  void sync();
  void close_volume();

 private:
  struct Button {
    MediaCard *card;
    MediaAction action;
    plainroot_ui_widget *widget = nullptr;
  };

  void set_volume_open(bool open);
  void sync_artwork();
  void cancel_artwork();
  void show_image(const plainroot_toolkit_image_data_v1 &pixels);

  MediaProvider &provider_;
  plainroot_ui_context *context_ = nullptr;
  plainroot_ui_widget *container_ = nullptr;
  plainroot_ui_widget *title_ = nullptr;
  plainroot_ui_widget *artist_ = nullptr;
  plainroot_ui_widget *error_ = nullptr;
  plainroot_ui_widget *volume_chip_ = nullptr;
  plainroot_ui_widget *volume_controls_ = nullptr;
  plainroot_ui_widget *mute_ = nullptr;
  plainroot_ui_widget *slider_ = nullptr;
  plainroot_ui_widget *image_row_ = nullptr;
  plainroot_ui_widget *image_ = nullptr;
  plainroot_toolkit_window *window_ = nullptr;
  plainroot_render_image_id texture_ = 0;
  std::string artwork_uri_;
  GCancellable *artwork_cancel_ = nullptr;
  std::optional<MediaPlayerKey> key_;
  bool syncing_ = false;
  std::array<Button, 3> buttons_{{{this, MediaAction::previous}, {this, MediaAction::playback},
                                  {this, MediaAction::next}}};
};

}  // namespace plainroot::panel
