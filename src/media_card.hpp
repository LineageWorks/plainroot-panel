#pragma once

#include "media_provider.hpp"
#include <plainroot/toolkit/toolkit.h>

#include <array>

namespace plainroot::panel {

class MediaCard final {
 public:
  explicit MediaCard(MediaProvider &provider) : provider_(provider) {}
  plainroot_ui_widget *build(plainroot_ui_context *context);
  void sync();
  void close_volume();

 private:
  struct Button {
    MediaCard *card;
    MediaAction action;
    plainroot_ui_widget *widget = nullptr;
  };

  void set_volume_open(bool open);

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
  std::optional<MediaPlayerKey> key_;
  bool syncing_ = false;
  std::array<Button, 3> buttons_{{{this, MediaAction::previous}, {this, MediaAction::playback},
                                  {this, MediaAction::next}}};
};

}  // namespace plainroot::panel
