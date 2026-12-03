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

 private:
  struct Button {
    MediaCard *card;
    MediaAction action;
    plainroot_ui_widget *widget = nullptr;
  };

  MediaProvider &provider_;
  plainroot_ui_context *context_ = nullptr;
  plainroot_ui_widget *card_ = nullptr;
  plainroot_ui_widget *title_ = nullptr;
  plainroot_ui_widget *artist_ = nullptr;
  plainroot_ui_widget *error_ = nullptr;
  std::array<Button, 3> buttons_{{{this, MediaAction::previous}, {this, MediaAction::playback},
                                  {this, MediaAction::next}}};
};

}  // namespace plainroot::panel
