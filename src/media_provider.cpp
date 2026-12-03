#include "media_provider.hpp"

#include <memory>
#include <string_view>
#include <utility>

namespace plainroot::panel {
namespace {
constexpr char path[] = "/org/mpris/MediaPlayer2";
constexpr char interface[] = "org.mpris.MediaPlayer2.Player";
constexpr std::string_view prefix = "org.mpris.MediaPlayer2.";
constexpr char bus_service[] = "org.freedesktop.DBus";
constexpr char bus_path[] = "/org/freedesktop/DBus";

const char *host_bus_address() {
  const char *host = g_getenv("PLAINROOT_HOST_URI_DBUS_SESSION_BUS_ADDRESS");
  const char *display = g_getenv("WAYLAND_DISPLAY");
  const char *runtime = g_getenv("XDG_RUNTIME_DIR");
  if (!host || !*host || !display || !*display || !runtime || !*runtime ||
      g_strcmp0(host, g_getenv("DBUS_SESSION_BUS_ADDRESS")) == 0 ||
      g_strcmp0(display, g_getenv("PLAINROOT_HOST_URI_WAYLAND_DISPLAY")) != 0 ||
      g_strcmp0(runtime, g_getenv("PLAINROOT_HOST_URI_XDG_RUNTIME_DIR")) != 0)
    return nullptr;
  return host;
}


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
  PlayerKey key;
  unsigned request;
  ~Pending() { g_object_unref(lifetime); }
  bool alive() const { return !g_cancellable_is_cancelled(lifetime); }
};

MediaProvider::~MediaProvider() {
  g_cancellable_cancel(lifetime_);
  for (auto &bus : buses_) {
    if (bus.subscription) g_dbus_connection_signal_unsubscribe(bus.connection, bus.subscription);
    g_clear_object(&bus.connection);
  }
  for (auto &[instance, player] : players_) {
    if (player.proxy) g_signal_handlers_disconnect_by_data(player.proxy, this);
    g_clear_object(&player.proxy);
  }
  g_clear_object(&lifetime_);
}

void MediaProvider::start() {
  g_bus_get(G_BUS_TYPE_SESSION, lifetime_, [](GObject *, GAsyncResult *result, gpointer data) {
    std::unique_ptr<Pending> pending(static_cast<Pending *>(data));
    auto *connection = g_bus_get_finish(result, nullptr);
    if (connection && pending->alive()) pending->provider->watch_bus(0, connection);
    else g_clear_object(&connection);
  }, new Pending{this, G_CANCELLABLE(g_object_ref(lifetime_)), {}, 0});
  if (const char *host = host_bus_address()) {
    constexpr auto flags = static_cast<GDBusConnectionFlags>(
        G_DBUS_CONNECTION_FLAGS_AUTHENTICATION_CLIENT | G_DBUS_CONNECTION_FLAGS_MESSAGE_BUS_CONNECTION);
    g_dbus_connection_new_for_address(host, flags, nullptr, lifetime_,
        [](GObject *, GAsyncResult *result, gpointer data) {
          std::unique_ptr<Pending> pending(static_cast<Pending *>(data));
          auto *connection = g_dbus_connection_new_for_address_finish(result, nullptr);
          if (connection && pending->alive()) pending->provider->watch_bus(1, connection);
          else g_clear_object(&connection);
        }, new Pending{this, G_CANCELLABLE(g_object_ref(lifetime_)), {}, 0});
  }
}

void MediaProvider::watch_bus(size_t index, GDBusConnection *connection) {
  auto &bus = buses_[index];
  bus.connection = connection;
  // Subscribe before listing so players that start during discovery are picked up.
  bus.subscription = g_dbus_connection_signal_subscribe(connection, bus_service, bus_service,
      "NameOwnerChanged", bus_path, "org.mpris.MediaPlayer2", G_DBUS_SIGNAL_FLAGS_MATCH_ARG0_NAMESPACE,
      [](GDBusConnection *, const gchar *, const gchar *, const gchar *, const gchar *, GVariant *parameters,
         gpointer data) {
        const auto &pending = *static_cast<Pending *>(data);
        if (!pending.alive()) return;
        const char *name, *old_owner, *new_owner;
        g_variant_get(parameters, "(&s&s&s)", &name, &old_owner, &new_owner);
        if (!*new_owner) pending.provider->disconnect({pending.key.first, name});
        else pending.provider->connect({pending.key.first, name});
      }, new Pending{this, G_CANCELLABLE(g_object_ref(lifetime_)), {index, {}}, 0},
      [](gpointer data) { delete static_cast<Pending *>(data); });
  g_dbus_connection_call(connection, bus_service, bus_path, bus_service, "ListNames", nullptr,
      G_VARIANT_TYPE("(as)"), G_DBUS_CALL_FLAGS_NONE, 5000, lifetime_,
      [](GObject *source, GAsyncResult *result, gpointer data) {
        std::unique_ptr<Pending> pending(static_cast<Pending *>(data));
        g_autoptr(GVariant) reply = g_dbus_connection_call_finish(G_DBUS_CONNECTION(source), result, nullptr);
        if (!reply || !pending->alive()) return;
        g_autoptr(GVariant) names = g_variant_get_child_value(reply, 0);
        GVariantIter iter;
        g_variant_iter_init(&iter, names);
        const char *name;
        while (g_variant_iter_next(&iter, "&s", &name))
          pending->provider->connect({pending->key.first, name});
      }, new Pending{this, G_CANCELLABLE(g_object_ref(lifetime_)), {index, {}}, 0});
}

void MediaProvider::connect(PlayerKey key) {
  if (!key.second.starts_with(prefix) || key.second.size() == prefix.size() || players_.contains(key)) return;
  const auto request = ++connection_request_;
  auto name = key.second.substr(prefix.size());
  if (const auto instance = name.find('.'); instance != std::string::npos) name.resize(instance);
  players_.emplace(key, Player{std::move(name), nullptr, request});
  constexpr auto flags = static_cast<GDBusProxyFlags>(
      G_DBUS_PROXY_FLAGS_DO_NOT_AUTO_START | G_DBUS_PROXY_FLAGS_GET_INVALIDATED_PROPERTIES);
  auto *pending = new Pending{this, G_CANCELLABLE(g_object_ref(lifetime_)), std::move(key), request};
  g_dbus_proxy_new(buses_[pending->key.first].connection, flags, nullptr, pending->key.second.c_str(),
      path, interface, lifetime_, [](GObject *, GAsyncResult *result, gpointer data) {
        std::unique_ptr<Pending> pending(static_cast<Pending *>(data));
        auto *proxy = g_dbus_proxy_new_finish(result, nullptr);
        if (pending->alive()) {
          auto &self = *pending->provider;
          const auto entry = self.players_.find(pending->key);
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
      }, pending);
}

void MediaProvider::disconnect(const PlayerKey &key) {
  auto entry = players_.find(key);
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
