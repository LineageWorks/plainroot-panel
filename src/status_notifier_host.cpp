#include "status_notifier_host.hpp"

#include "tray_icon_lookup.hpp"

#include <unistd.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <set>
#include <string_view>
#include <utility>

namespace plainroot::panel {
namespace {

constexpr auto kDbus = "org.freedesktop.DBus";
constexpr auto kDbusPath = "/org/freedesktop/DBus";
constexpr auto kProperties = "org.freedesktop.DBus.Properties";
constexpr auto kWatcherPath = "/StatusNotifierWatcher";
constexpr auto kDefaultItemPath = "/StatusNotifierItem";
constexpr size_t kMaxItems = 128;

template<class Value>
bool read_property(sd_bus_message *message, const char *signature, Value *value) {
  if (sd_bus_message_verify_type(message, 'v', signature) <= 0)
    return sd_bus_message_skip(message, "v") > 0;
  return sd_bus_message_enter_container(message, 'v', signature) > 0 &&
         sd_bus_message_read(message, signature, value) > 0 &&
         sd_bus_message_exit_container(message) >= 0;
}

bool read_icon(sd_bus_message *message, std::shared_ptr<const TrayIcon> &icon) {
  constexpr auto signature = "a(iiay)";
  if (sd_bus_message_verify_type(message, 'v', signature) <= 0)
    return sd_bus_message_skip(message, "v") > 0;
  if (sd_bus_message_enter_container(message, 'v', signature) <= 0 ||
      sd_bus_message_enter_container(message, 'a', "(iiay)") <= 0)
    return false;

  int score = std::numeric_limits<int>::max();
  uint32_t best_width = 0;
  uint32_t best_height = 0;
  const uint8_t *best_pixels = nullptr;
  int entry;
  while ((entry = sd_bus_message_enter_container(message, 'r', "iiay")) > 0) {
    int32_t width, height;
    const void *bytes = nullptr;
    size_t length = 0;
    if (sd_bus_message_read(message, "ii", &width, &height) <= 0 ||
        sd_bus_message_read_array(message, 'y', &bytes, &length) <= 0 ||
        sd_bus_message_exit_container(message) < 0)
      return false;
    if (width <= 0 || height <= 0 || width > 512 || height > 512 ||
        length != static_cast<size_t>(width) * height * 4)
      continue;

    const int size = std::max(width, height);
    const int candidate = size >= 32 ? size - 32 : 2 * (32 - size);
    if (candidate >= score) continue;
    score = candidate;
    best_width = width;
    best_height = height;
    best_pixels = static_cast<const uint8_t *>(bytes);
  }
  if (entry != 0 || sd_bus_message_exit_container(message) < 0 ||
      sd_bus_message_exit_container(message) < 0)
    return false;
  if (best_pixels == nullptr) icon.reset();
  else {
    auto next = copy_tray_pixels(best_width, best_height, best_pixels,
                                 size_t(best_width) * 4, TrayPixelFormat::argb);
    if (!icon || *icon != next) icon = std::make_shared<TrayIcon>(std::move(next));
  }
  return true;
}

struct ItemProperties {
  TrayItem view;
  std::shared_ptr<const TrayIcon> normal;
  std::shared_ptr<const TrayIcon> attention;
  std::string attention_name;
  std::string status;
  std::string id;
};

bool read_item_properties(sd_bus_message *message, ItemProperties &item, bool &recognized) {
  if (sd_bus_message_enter_container(message, 'a', "{sv}") <= 0) return false;
  int entry;
  while ((entry = sd_bus_message_enter_container(message, 'e', "sv")) > 0) {
    const char *property = nullptr;
    if (sd_bus_message_read(message, "s", &property) <= 0) return false;
    const std::string_view key(property);
    std::string *text = nullptr;
    if (key == "Title") text = &item.view.title;
    else if (key == "Id") text = &item.id;
    else if (key == "Status") text = &item.status;
    else if (key == "IconName") text = &item.view.icon_name;
    else if (key == "IconThemePath") text = &item.view.icon_theme_path;
    else if (key == "AttentionIconName") text = &item.attention_name;
    else if (key == "Menu") text = &item.view.menu_path;

    bool valid;
    if (text != nullptr) {
      const char *value = nullptr;
      valid = read_property(message, key == "Menu" ? "o" : "s", &value);
      if (value != nullptr)
        *text = std::string_view(value).size() <= 4096 ? value : "";
      recognized = true;
    } else if (key == "IconPixmap" || key == "AttentionIconPixmap") {
      valid = read_icon(message, key == "IconPixmap" ? item.normal : item.attention);
      recognized = true;
    } else if (key == "ItemIsMenu") {
      int value = 0;
      valid = read_property(message, "b", &value);
      item.view.menu_only = value != 0;
      recognized = true;
    } else {
      valid = sd_bus_message_skip(message, "v") > 0;
    }
    if (!valid || sd_bus_message_exit_container(message) < 0) return false;
  }
  return entry == 0 && sd_bus_message_exit_container(message) >= 0;
}

template<class Instance, void (Instance::*Handler)(sd_bus_message *)>
int callback(sd_bus_message *message, void *data, sd_bus_error *) {
  try {
    (static_cast<Instance *>(data)->*Handler)(message);
  } catch (...) {
  }
  return 0;
}

}  // namespace

struct StatusNotifierHost::Item {
  Item(StatusNotifierHost &host, const Watcher &watcher,
       std::string address, std::string service, std::string path)
      : host(host), service(std::move(service)), path(std::move(path)),
        address(std::move(address)), interface(watcher.item_interface) {}

  ~Item() {
    sd_bus_slot_unref(match);
    sd_bus_slot_unref(request);
  }

  void start() {
    sd_bus_match_signal_async(host.bus_.get(), &match, service.c_str(),
        path.c_str(), nullptr, nullptr, callback<Item, &Item::changed>,
        nullptr, this);
    refresh();
  }

  void changed(sd_bus_message *message) {
    const auto *member = sd_bus_message_get_member(message);
    const auto *signal_interface = sd_bus_message_get_interface(message);
    if (member == nullptr || signal_interface == nullptr) return;
    const std::string_view name(member);
    if (std::string_view(signal_interface) == kProperties && name == "PropertiesChanged") {
      properties_changed(message);
      return;
    }
    if (std::string_view(signal_interface) != interface) return;
    if (name == "NewStatus" && ready && request == nullptr) {
      const char *status = nullptr;
      if (sd_bus_message_read(message, "s", &status) > 0 && std::string_view(status).size() <= 4096) {
        properties.status = status;
        publish_properties(message);
        return;
      }
    }
    if (name == "NewIcon" || name == "NewTitle" || name == "NewStatus" ||
        name == "NewAttentionIcon" || name == "NewMenu")
      refresh();
  }

  void properties_changed(sd_bus_message *message) {
    const char *changed_interface = nullptr;
    if (sd_bus_message_read(message, "s", &changed_interface) <= 0 ||
        std::string_view(changed_interface) != interface)
      return;
    if (!ready || request != nullptr) {
      refresh();
      return;
    }
    auto next = properties;
    bool recognized = false;
    if (!read_item_properties(message, next, recognized) ||
        sd_bus_message_enter_container(message, 'a', "s") <= 0 ||
        sd_bus_message_at_end(message, 0) <= 0) {
      refresh();
      return;
    }
    if (recognized) {
      properties = std::move(next);
      publish_properties(message);
    }
  }

  void refresh() {
    if (request != nullptr) {
      dirty = true;
      return;
    }
    dirty = false;
    request_properties();
  }

  void request_properties() {
    sd_bus_call_method_async(host.bus_.get(), &request, service.c_str(),
        path.c_str(), kProperties, "GetAll", callback<Item, &Item::received>,
        this, "s", interface);
  }

  void received(sd_bus_message *message) {
    request = sd_bus_slot_unref(request);
    ItemProperties next;
    bool recognized = false;
    if (sd_bus_message_is_method_error(message, nullptr) != 0 ||
        !read_item_properties(message, next, recognized) || !recognized) {
      if (!ready && !tried_alternate) {
        tried_alternate = true;
        interface = std::string_view(interface) == host.watchers_[0].item_interface
            ? host.watchers_[1].item_interface : host.watchers_[0].item_interface;
        request_properties();
      } else if (dirty) {
        refresh();
      }
      return;
    }
    if (properties.normal && next.normal && *properties.normal == *next.normal)
      next.normal = properties.normal;
    if (properties.attention && next.attention && *properties.attention == *next.attention)
      next.attention = properties.attention;
    properties = std::move(next);
    if (dirty) refresh();
    publish_properties(message);
  }

  void publish_properties(sd_bus_message *message) {
    auto next = properties.view;
    next.address = address;
    if (next.title.empty()) next.title = properties.id;
    next.icon = properties.normal;
    if (properties.status == "NeedsAttention") {
      if (properties.attention) next.icon = properties.attention;
      if (!properties.attention_name.empty()) {
        next.icon_name = properties.attention_name;
        next.icon = properties.attention;
      }
    }
    view = std::move(next);
    if (const char *sender = sd_bus_message_get_sender(message); sender != nullptr)
      owner = sender;
    ready = true;
    passive = properties.status == "Passive";
    host.publish();
  }

  StatusNotifierHost &host;
  std::string service;
  std::string path;
  std::string address;
  std::string owner;
  const char *interface;
  ItemProperties properties;
  TrayItem view;
  sd_bus_slot *match = nullptr;
  sd_bus_slot *request = nullptr;
  bool dirty = false;
  bool tried_alternate = false;
  bool ready = false;
  bool passive = false;
};

StatusNotifierHost::StatusNotifierHost(Updated callback, void *data)
    : watchers_{Watcher{this, "org.kde.StatusNotifierWatcher",
                   "org.kde.StatusNotifierItem", {}, {}},
                Watcher{this, "org.freedesktop.StatusNotifierWatcher",
                   "org.freedesktop.StatusNotifierItem", {}, {}}},
      callback_(callback), data_(data) {
  const auto pid = std::to_string(getpid());
  watchers_[0].host_name = "org.kde.StatusNotifierHost-" + pid;
  watchers_[1].host_name = "org.freedesktop.StatusNotifierHost-" + pid;
}

StatusNotifierHost::~StatusNotifierHost() {
  if (retry_source_ != 0) g_source_remove(retry_source_);
  clear();
}

void StatusNotifierHost::start() {
  if (bus_.get() == nullptr && retry_source_ == 0 && !connect())
    retry_connection();
}

void StatusNotifierHost::stop() {
  if (retry_source_ != 0) g_source_remove(retry_source_);
  retry_source_ = 0;
  clear();
  bus_.close();
  publish();
}

bool StatusNotifierHost::connect() {
  if (!bus_.open(DbusConnection::Bus::session, [](void *data) {
        auto &host = *static_cast<StatusNotifierHost *>(data);
        host.clear();
        host.retry_connection();
        try {
          host.publish();
        } catch (...) {
        }
      }, this))
    return false;
  auto *bus = bus_.get();
  sd_bus_set_method_call_timeout(bus, 2'000'000);
  bool success = sd_bus_match_signal_async(bus, &owner_match_, kDbus, kDbusPath,
      kDbus, "NameOwnerChanged", owner_changed, nullptr, this) >= 0;
  for (auto &watcher : watchers_) {
    if (!success) break;
    success = sd_bus_call_method_async(bus, &watcher.query, kDbus, kDbusPath,
        kDbus, "GetNameOwner", owner_reply, &watcher, "s", watcher.name) >= 0;
  }
  if (success) return true;
  clear();
  bus_.close();
  return false;
}

void StatusNotifierHost::clear() {
  items_.clear();
  order_.clear();
  owner_match_ = sd_bus_slot_unref(owner_match_);
  watcher_match_ = sd_bus_slot_unref(watcher_match_);
  list_request_ = sd_bus_slot_unref(list_request_);
  host_name_request_ = sd_bus_slot_unref(host_name_request_);
  for (auto &watcher : watchers_) {
    watcher.query = sd_bus_slot_unref(watcher.query);
    watcher.known = false;
    watcher.owner.clear();
  }
  active_ = nullptr;
  active_owner_.clear();
  list_dirty_ = false;
}

void StatusNotifierHost::retry_connection() {
  if (retry_source_ != 0) return;
  retry_source_ = g_timeout_add_seconds(2, [](gpointer data) -> gboolean {
    auto &host = *static_cast<StatusNotifierHost *>(data);
    if (!host.connect()) return G_SOURCE_CONTINUE;
    host.retry_source_ = 0;
    return G_SOURCE_REMOVE;
  }, this);
}

void StatusNotifierHost::select_watcher() {
  if (!std::ranges::all_of(watchers_, &Watcher::known)) return;
  const auto found = std::ranges::find_if(watchers_, [](const Watcher &watcher) {
    return !watcher.owner.empty();
  });
  auto *next = found == watchers_.end() ? nullptr : &*found;
  if (next == active_ && (next == nullptr || next->owner == active_owner_)) return;

  watcher_match_ = sd_bus_slot_unref(watcher_match_);
  list_request_ = sd_bus_slot_unref(list_request_);
  host_name_request_ = sd_bus_slot_unref(host_name_request_);
  const bool same_owner = next != nullptr && next->owner == active_owner_;
  active_ = next;
  active_owner_ = active_ != nullptr ? active_->owner : "";
  if (!same_owner) reconcile_items({});
  if (active_ == nullptr) return;
  auto *bus = bus_.get();
  sd_bus_match_signal_async(bus, &watcher_match_, active_owner_.c_str(),
      kWatcherPath, nullptr, nullptr, watcher_changed, nullptr, this);
  sd_bus_request_name_async(bus, &host_name_request_, active_->host_name.c_str(),
                           0, host_name_acquired, this);
  request_items();
}

void StatusNotifierHost::request_items() {
  if (active_ == nullptr) return;
  if (list_request_ != nullptr) {
    list_dirty_ = true;
    return;
  }
  list_dirty_ = false;
  sd_bus_call_method_async(bus_.get(), &list_request_, active_owner_.c_str(),
      kWatcherPath, kProperties, "Get", items_reply, this, "ss",
      active_->name, "RegisteredStatusNotifierItems");
}

void StatusNotifierHost::reconcile_items(std::vector<std::string> addresses) {
  std::vector<std::string> next;
  std::set<std::string> seen;
  for (const auto &address : addresses) {
    const auto slash = address.find('/');
    auto service = address.substr(0, slash);
    auto path = slash == std::string::npos ? kDefaultItemPath : address.substr(slash);
    if (sd_bus_service_name_is_valid(service.c_str()) <= 0 ||
        sd_bus_object_path_is_valid(path.c_str()) <= 0)
      continue;
    const auto key = service + path;
    if (!seen.insert(key).second) continue;
    next.push_back(key);
    if (!items_.contains(key)) {
      auto item = std::make_unique<Item>(*this, *active_, key,
                                       std::move(service), std::move(path));
      auto *entry = item.get();
      items_.emplace(key, std::move(item));
      entry->start();
    }
  }
  std::erase_if(items_, [&](const auto &entry) { return !seen.contains(entry.first); });
  order_ = std::move(next);
  publish();
}

void StatusNotifierHost::publish() {
  std::vector<TrayItem> visible;
  for (const auto &key : order_) {
    const auto &item = *items_.at(key);
    if (item.ready && !item.passive) visible.push_back(item.view);
  }
  if (visible == published_) return;
  published_ = std::move(visible);
  if (callback_ != nullptr) callback_(data_, published_);
}

std::optional<TrayMenuEndpoint> StatusNotifierHost::menu_endpoint(
    const std::string &address) const {
  const auto found = items_.find(address);
  if (found == items_.end()) return std::nullopt;
  const auto &item = *found->second;
  if (!item.ready || item.passive || item.owner.empty() ||
      item.view.menu_path.empty() || item.view.menu_path == "/" ||
      item.view.menu_path == "/NO_DBUSMENU")
    return std::nullopt;
  return TrayMenuEndpoint{item.owner, item.view.menu_path};
}

bool StatusNotifierHost::open_menu(const std::string &address, TrayMenu &menu,
                                    TrayMenu::Updated updated) {
  auto endpoint = menu_endpoint(address);
  return endpoint && menu.open(bus_.get(), std::move(*endpoint), std::move(updated));
}

void StatusNotifierHost::activate_menu_item(const std::string &address,
                                            const TrayMenuEndpoint &endpoint, int32_t id) {
  if (menu_endpoint(address) == endpoint)
    TrayMenu::activate(bus_.get(), endpoint, id);
}

void StatusNotifierHost::activate(const std::string &address, int32_t x, int32_t y,
                                  bool context_menu) {
  const auto found = items_.find(address);
  if (found == items_.end()) return;
  const auto &item = *found->second;
  if (!item.ready || item.passive) return;
  sd_bus_message *message = nullptr;
  if (sd_bus_message_new_method_call(bus_.get(), &message, item.service.c_str(),
          item.path.c_str(), item.interface,
          (context_menu || item.view.menu_only) ? "ContextMenu" : "Activate") >= 0 &&
      sd_bus_message_set_expect_reply(message, 0) >= 0 &&
      sd_bus_message_append(message, "ii", x, y) >= 0)
    sd_bus_send(bus_.get(), message, nullptr);
  sd_bus_message_unref(message);
}

int StatusNotifierHost::host_name_acquired(sd_bus_message *message, void *data,
                                           sd_bus_error *) {
  auto &host = *static_cast<StatusNotifierHost *>(data);
  host.host_name_request_ = sd_bus_slot_unref(host.host_name_request_);
  unsigned code = 0;
  if (host.active_ == nullptr || sd_bus_message_read(message, "u", &code) <= 0 ||
      (code != 1 && code != 4))
    return 0;
  sd_bus_call_method_async(host.bus_.get(), nullptr, host.active_owner_.c_str(),
      kWatcherPath, host.active_->name, "RegisterStatusNotifierHost",
      [](sd_bus_message *, void *, sd_bus_error *) { return 0; }, nullptr,
      "s", host.active_->host_name.c_str());
  return 0;
}

int StatusNotifierHost::owner_reply(sd_bus_message *message, void *data,
                                    sd_bus_error *) {
  auto &watcher = *static_cast<Watcher *>(data);
  watcher.query = sd_bus_slot_unref(watcher.query);
  try {
    const char *owner = nullptr;
    if (sd_bus_message_is_method_error(message, SD_BUS_ERROR_NAME_HAS_NO_OWNER) > 0)
      watcher.owner.clear();
    else if (sd_bus_message_read(message, "s", &owner) > 0 &&
             sd_bus_message_is_method_error(message, nullptr) == 0)
      watcher.owner = owner;
    else
      return 0;
    watcher.known = true;
    watcher.host->select_watcher();
  } catch (...) {
  }
  return 0;
}

int StatusNotifierHost::owner_changed(sd_bus_message *message, void *data,
                                      sd_bus_error *) {
  auto &host = *static_cast<StatusNotifierHost *>(data);
  const char *name, *old_owner, *new_owner;
  if (sd_bus_message_read(message, "sss", &name, &old_owner, &new_owner) <= 0)
    return 0;
  try {
    for (auto &watcher : host.watchers_) {
      if (std::string_view(name) != watcher.name) continue;
      watcher.owner = new_owner;
      watcher.known = true;
      watcher.query = sd_bus_slot_unref(watcher.query);
      host.select_watcher();
      return 0;
    }

    if (*old_owner != '\0') {
      const auto removed = std::erase_if(host.order_, [&](const std::string &key) {
        if (host.items_.at(key)->service != name) return false;
        host.items_.erase(key);
        return true;
      });
      if (removed > 0) host.publish();
    }
  } catch (...) {
  }
  return 0;
}

int StatusNotifierHost::watcher_changed(sd_bus_message *message, void *data,
                                        sd_bus_error *) {
  auto &host = *static_cast<StatusNotifierHost *>(data);
  const auto *interface = sd_bus_message_get_interface(message);
  const auto *member = sd_bus_message_get_member(message);
  if (host.active_ == nullptr || member == nullptr || interface == nullptr) return 0;
  const std::string_view name(member);
  if ((std::string_view(interface) == host.active_->name &&
       (name == "StatusNotifierItemRegistered" ||
        name == "StatusNotifierItemUnregistered")) ||
      (std::string_view(interface) == kProperties && name == "PropertiesChanged"))
    host.request_items();
  return 0;
}

int StatusNotifierHost::items_reply(sd_bus_message *message, void *data,
                                    sd_bus_error *) {
  auto &host = *static_cast<StatusNotifierHost *>(data);
  host.list_request_ = sd_bus_slot_unref(host.list_request_);
  try {
    std::vector<std::string> addresses;
    if (sd_bus_message_is_method_error(message, nullptr) == 0 &&
        sd_bus_message_enter_container(message, 'v', "as") > 0 &&
        sd_bus_message_enter_container(message, 'a', "s") > 0) {
      const char *address;
      while (addresses.size() < kMaxItems &&
             sd_bus_message_read(message, "s", &address) > 0)
        addresses.emplace_back(address);
      if (!host.list_dirty_) host.reconcile_items(std::move(addresses));
    }
    if (host.list_dirty_) host.request_items();
  } catch (...) {
  }
  return 0;
}

}  // namespace plainroot::panel
