#pragma once

#include <gio/gio.h>

#include <array>
#include <map>
#include <string>
#include <utility>

namespace plainroot::panel {

enum class MediaAction { previous, playback, next };

struct MediaState {
  std::string title;
  std::string artist;
  std::string player;
  bool playing = false;
  bool can_playback = false;
  bool can_previous = false;
  bool can_next = false;
  bool failed = false;
  bool operator==(const MediaState &) const = default;
};

class MediaProvider final {
 public:
  using Changed = void (*)(void *);
  MediaProvider(Changed changed, void *data) : changed_(changed), data_(data) {}
  ~MediaProvider();
  MediaProvider(const MediaProvider &) = delete;
  MediaProvider &operator=(const MediaProvider &) = delete;
  void start();
  void activate(MediaAction action);
  const MediaState &state() const { return state_; }

 private:
  struct Player {
    std::string name;
    GDBusProxy *proxy = nullptr;
    unsigned request = 0;
  };
  struct Pending;
  struct Bus {
    GDBusConnection *connection = nullptr;
    guint subscription = 0;
  };
  using PlayerKey = std::pair<size_t, std::string>;
  void watch_bus(size_t index, GDBusConnection *connection);
  void connect(PlayerKey key);
  void disconnect(const PlayerKey &key);
  void refresh();

  Changed changed_;
  void *data_;
  GCancellable *lifetime_ = g_cancellable_new();
  std::array<Bus, 2> buses_{};
  std::map<PlayerKey, Player> players_;
  GDBusProxy *selected_ = nullptr;
  unsigned connection_request_ = 0;
  unsigned playback_request_ = 0;
  MediaState state_;
};

}  // namespace plainroot::panel
