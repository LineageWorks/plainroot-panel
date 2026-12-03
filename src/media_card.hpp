#pragma once

#include "media_provider.hpp"
#include <plainroot/toolkit/toolkit.h>

#include <array>
#include <map>
#include <memory>

namespace plainroot::panel {

class MediaCard final {
 public:
  explicit MediaCard(MediaProvider &provider) : provider_(provider) {}
  plainroot_ui_widget *build(plainroot_ui_context *context);
  void sync();

 private:
  struct Row;
  struct Button {
    Row *row;
    MediaAction action;
    plainroot_ui_widget *widget = nullptr;
  };
  struct Row {
    MediaCard &card;
    MediaPlayerKey key;
    plainroot_ui_widget *container = nullptr;
    plainroot_ui_widget *title = nullptr;
    plainroot_ui_widget *artist = nullptr;
    plainroot_ui_widget *slider = nullptr;
    plainroot_ui_widget *error = nullptr;
    bool playing = false;
    double volume = 0;
    std::array<Button, 4> buttons{{{this, MediaAction::previous}, {this, MediaAction::playback},
                                   {this, MediaAction::next}, {this, MediaAction::mute}}};
  };

  bool build_row(Row &row);
  void sync_row(Row &row, const MediaState &state);

  MediaProvider &provider_;
  plainroot_ui_context *context_ = nullptr;
  plainroot_ui_widget *container_ = nullptr;
  plainroot_ui_widget *scroll_ = nullptr;
  plainroot_ui_widget *list_ = nullptr;
  bool scrolling_ = false;
  bool syncing_ = false;
  std::map<MediaPlayerKey, std::unique_ptr<Row>> rows_;
};

}  // namespace plainroot::panel
