#pragma once

#include <gio/gio.h>

#include <array>
#include <map>
#include <optional>
#include <string>
#include <utility>

namespace plainroot::panel {

const char *host_desktop_bus_address();

enum class MediaAction { previous, playback, next, mute };
using MediaPlayerKey = std::pair<size_t, std::string>;

struct MediaState {
  MediaPlayerKey key;
  std::string title;
  std::string artist;
  std::string artwork_uri;
  std::string player;
  bool playing = false;
  bool can_playback = false;
  bool can_previous = false;
  bool can_next = false;
  std::optional<double> volume;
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
  void activate(MediaPlayerKey key, MediaAction action);
  void set_volume(MediaPlayerKey key, double volume);
  const std::optional<MediaState> &state() const { return state_; }

 private:
  struct Player {
    std::string name;
    GDBusProxy *proxy = nullptr;
    unsigned request = 0;
    unsigned opened = 0;
    unsigned playback_request = 0;
    double restore_volume = 1;
    std::optional<double> desired_volume;
    bool writing_volume = false;
    bool failed = false;
  };
  struct Pending;
  struct VolumeWrite;
  struct Bus {
    GDBusConnection *connection = nullptr;
    guint subscription = 0;
  };
  void watch_bus(size_t index, GDBusConnection *connection);
  void connect(MediaPlayerKey key, bool opened = false);
  void disconnect(const MediaPlayerKey &key);
  void refresh();
  void write_volume(const MediaPlayerKey &key, Player &player);
  void finish_volume_write(const VolumeWrite &write, GVariant *confirmed_volume);

  Changed changed_;
  void *data_;
  GCancellable *lifetime_ = g_cancellable_new();
  std::array<Bus, 2> buses_{};
  std::map<MediaPlayerKey, Player> players_;
  unsigned connection_request_ = 0;
  unsigned playback_request_ = 0;
  unsigned open_sequence_ = 0;
  std::optional<MediaState> state_;
};

}  // namespace plainroot::panel
