#include "media_provider.hpp"

#include <memory>
#include <string_view>
#include <utility>

namespace plainroot::panel {
namespace {
constexpr char path[] = "/org/mpris/MediaPlayer2";
constexpr char interface[] = "org.mpris.MediaPlayer2.Player";
constexpr char prefix[] = "org.mpris.MediaPlayer2.";

bool capability(GDBusProxy *proxy, const char *property) {
  g_autoptr(GVariant) value = g_dbus_proxy_get_cached_property(proxy, property);
  return value && g_variant_is_of_type(value, G_VARIANT_TYPE_BOOLEAN) && g_variant_get_boolean(value);
}

struct Playback {
  MediaState state;
  int priority = 0;
};

Playback read_player(GDBusProxy *proxy, const std::string &name) {
  g_autoptr(GVariant) status = g_dbus_proxy_get_cached_property(proxy, "PlaybackStatus");
  if (!status || !g_variant_is_of_type(status, G_VARIANT_TYPE_STRING)) return {};
  const std::string_view value = g_variant_get_string(status, nullptr);
  const bool playing = value == "Playing";
  const bool paused = value == "Paused";
  const bool can_play = capability(proxy, "CanPlay");

  MediaState state;
  g_autoptr(GVariant) metadata = g_dbus_proxy_get_cached_property(proxy, "Metadata");
  const char *track_id = nullptr;
  if (metadata && g_variant_is_of_type(metadata, G_VARIANT_TYPE_VARDICT)) {
    const char *title = nullptr;
    if (g_variant_lookup(metadata, "xesam:title", "&s", &title)) state.title = title;
    g_autoptr(GVariant) artists = g_variant_lookup_value(metadata, "xesam:artist", G_VARIANT_TYPE_STRING_ARRAY);
    if (artists) {
      GVariantIter iter;
      g_variant_iter_init(&iter, artists);
      const char *artist = nullptr;
      while (g_variant_iter_next(&iter, "&s", &artist)) {
        if (!*artist) continue;
        if (!state.artist.empty()) state.artist += ", ";
        state.artist += artist;
      }
    }
    g_variant_lookup(metadata, "mpris:trackid", "&o", &track_id);
  }
  const bool has_track = track_id && !g_str_equal(track_id, "/org/mpris/MediaPlayer2/TrackList/NoTrack");
  if (!playing && !paused && !(can_play && (has_track || !state.title.empty()))) return {};
  state.player = name;
  state.playing = playing;
  if (capability(proxy, "CanControl")) {
    state.can_playback = playing ? capability(proxy, "CanPause") : can_play;
    state.can_previous = capability(proxy, "CanGoPrevious");
    state.can_next = capability(proxy, "CanGoNext");
  }
  return {std::move(state), playing ? 3 : paused ? 2 : 1};
}
}  // namespace

struct MediaProvider::Pending {
  MediaProvider *provider;
  GCancellable *lifetime;
  std::string instance;
  unsigned request;
  ~Pending() { g_object_unref(lifetime); }
  bool alive() const { return !g_cancellable_is_cancelled(lifetime); }
};

MediaProvider::~MediaProvider() {
  g_cancellable_cancel(lifetime_);
  if (manager_) g_signal_handlers_disconnect_by_data(manager_, this);
  g_clear_object(&manager_);
  for (auto &[instance, player] : players_) {
    if (player.proxy) g_signal_handlers_disconnect_by_data(player.proxy, this);
    g_clear_object(&player.proxy);
  }
  g_clear_object(&lifetime_);
}

void MediaProvider::start() {
  manager_ = playerctl_player_manager_new(nullptr);
  if (!manager_) return;
  g_signal_connect(manager_, "name-appeared", G_CALLBACK(+[](PlayerctlPlayerManager *,
      PlayerctlPlayerName *name, gpointer data) { static_cast<MediaProvider *>(data)->connect(*name); }), this);
  g_signal_connect(manager_, "name-vanished", G_CALLBACK(+[](PlayerctlPlayerManager *,
      PlayerctlPlayerName *name, gpointer data) { static_cast<MediaProvider *>(data)->disconnect(*name); }), this);
  GList *names = nullptr;
  g_object_get(manager_, "player-names", &names, nullptr);
  for (const auto *entry = names; entry; entry = entry->next)
    connect(*static_cast<const PlayerctlPlayerName *>(entry->data));
}

void MediaProvider::connect(const PlayerctlPlayerName &name) {
  if (name.source != PLAYERCTL_SOURCE_DBUS_SESSION || players_.contains(name.instance)) return;
  const auto request = ++connection_request_;
  players_.emplace(name.instance, Player{name.name, nullptr, request});
  const std::string destination = std::string(prefix) + name.instance;
  // Use an asynchronous proxy so a slow player cannot stall the panel.
  constexpr auto flags = static_cast<GDBusProxyFlags>(
      G_DBUS_PROXY_FLAGS_DO_NOT_AUTO_START | G_DBUS_PROXY_FLAGS_GET_INVALIDATED_PROPERTIES);
  g_dbus_proxy_new_for_bus(G_BUS_TYPE_SESSION, flags, nullptr,
      destination.c_str(), path, interface, lifetime_, [](GObject *, GAsyncResult *result, gpointer data) {
        std::unique_ptr<Pending> pending(static_cast<Pending *>(data));
        auto *proxy = g_dbus_proxy_new_for_bus_finish(result, nullptr);
        if (pending->alive()) {
          auto &self = *pending->provider;
          const auto entry = self.players_.find(pending->instance);
          if (entry != self.players_.end() && entry->second.request == pending->request && proxy) {
            entry->second.proxy = proxy;
            g_signal_connect(proxy, "g-properties-changed", G_CALLBACK(+[](GDBusProxy *, GVariant *,
                const gchar *const *, gpointer data) { static_cast<MediaProvider *>(data)->refresh(); }), &self);
            g_signal_connect(proxy, "notify::g-name-owner", G_CALLBACK(+[](GObject *, GParamSpec *,
                gpointer data) { static_cast<MediaProvider *>(data)->refresh(); }), &self);
            self.refresh();
            return;
          }
        }
        g_clear_object(&proxy);
      }, new Pending{this, G_CANCELLABLE(g_object_ref(lifetime_)), name.instance, request});
}

void MediaProvider::disconnect(const PlayerctlPlayerName &name) {
  if (name.source != PLAYERCTL_SOURCE_DBUS_SESSION) return;
  auto entry = players_.find(name.instance);
  if (entry == players_.end()) return;
  if (entry->second.proxy) g_signal_handlers_disconnect_by_data(entry->second.proxy, this);
  GDBusProxy *proxy = entry->second.proxy;
  players_.erase(entry);
  refresh();
  g_clear_object(&proxy);
}

void MediaProvider::refresh() {
  Playback current;
  GDBusProxy *selected = nullptr;
  for (const auto &[instance, player] : players_) {
    if (!player.proxy) continue;
    g_autofree char *owner = g_dbus_proxy_get_name_owner(player.proxy);
    if (!owner) continue;
    auto playback = read_player(player.proxy, player.name);
    if (playback.priority > current.priority ||
        (playback.priority && playback.priority == current.priority && player.proxy == selected_)) {
      current = std::move(playback);
      selected = player.proxy;
    }
  }
  if (selected != selected_) ++playback_request_;
  else if (current.state.playing == state_.playing && current.state.title == state_.title)
    current.state.failed = state_.failed;
  selected_ = selected;
  if (current.state == state_) return;
  state_ = std::move(current.state);
  changed_(data_);
}

void MediaProvider::activate(MediaAction action) {
  const char *method = nullptr;
  switch (action) {
    case MediaAction::previous:
      if (state_.can_previous) method = "Previous";
      break;
    case MediaAction::playback:
      if (state_.can_playback) method = state_.playing ? "Pause" : "Play";
      break;
    case MediaAction::next:
      if (state_.can_next) method = "Next";
      break;
  }
  if (!selected_ || !method) return;
  g_autofree char *owner = g_dbus_proxy_get_name_owner(selected_);
  if (!owner) return;
  if (state_.failed) {
    state_.failed = false;
    changed_(data_);
  }
  g_dbus_connection_call(g_dbus_proxy_get_connection(selected_), owner, path, interface, method, nullptr,
      G_VARIANT_TYPE_UNIT, G_DBUS_CALL_FLAGS_NONE, 5000, lifetime_,
      [](GObject *source, GAsyncResult *result, gpointer data) {
        std::unique_ptr<Pending> pending(static_cast<Pending *>(data));
        g_autoptr(GVariant) reply = g_dbus_connection_call_finish(G_DBUS_CONNECTION(source), result, nullptr);
        if (!pending->alive() || reply) return;
        auto &self = *pending->provider;
        if (self.playback_request_ != pending->request) return;
        self.state_.failed = true;
        self.changed_(self.data_);
      }, new Pending{this, G_CANCELLABLE(g_object_ref(lifetime_)), {}, ++playback_request_});
}
}  // namespace plainroot::panel
