#include "status_notifier_watcher.hpp"

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <string_view>
#include <utility>

namespace plainroot::panel {
namespace {

constexpr auto kWatcher = "/StatusNotifierWatcher";
constexpr auto kDbus = "org.freedesktop.DBus";
constexpr auto kDbusPath = "/org/freedesktop/DBus";
constexpr auto kDefaultItemPath = "/StatusNotifierItem";

}  // namespace

struct StatusNotifierWatcher::Pending {
  StatusNotifierWatcher *watcher;
  sd_bus_message *invocation = nullptr;
  sd_bus_slot *query = nullptr;
  Registration registration;
  bool item;
  ~Pending() {
    sd_bus_slot_unref(query);
    sd_bus_message_unref(invocation);
  }
};

StatusNotifierWatcher::StatusNotifierWatcher()
    : aliases_{Alias{this, "org.kde.StatusNotifierWatcher", {}},
               Alias{this, "org.freedesktop.StatusNotifierWatcher", {}}} {}

StatusNotifierWatcher::~StatusNotifierWatcher() {
  if (retry_source_ != 0) g_source_remove(retry_source_);
  clear_bus_state();
}

void StatusNotifierWatcher::start() {
  if (bus_.get() == nullptr && retry_source_ == 0 && !connect())
    retry_connection();
}

bool StatusNotifierWatcher::connect() {
  if (!bus_.open(DbusConnection::Bus::session, [](void *data) {
        static_cast<StatusNotifierWatcher *>(data)->disconnect();
      }, this))
    return false;
  auto *bus = bus_.get();
  sd_bus_set_method_call_timeout(bus, 2'000'000);
  static const sd_bus_vtable vtable[] = {
      SD_BUS_VTABLE_START(0),
      SD_BUS_METHOD("RegisterStatusNotifierItem", "s", "",
          [](sd_bus_message *msg, void *data, sd_bus_error *error) -> int {
            try {
              return static_cast<StatusNotifierWatcher *>(data)->register_client(msg, error, true);
            } catch (...) {
              return -ENOMEM;
            }
          }, SD_BUS_VTABLE_UNPRIVILEGED),
      SD_BUS_METHOD("RegisterStatusNotifierHost", "s", "",
          [](sd_bus_message *msg, void *data, sd_bus_error *error) -> int {
            try {
              return static_cast<StatusNotifierWatcher *>(data)->register_client(msg, error, false);
            } catch (...) {
              return -ENOMEM;
            }
          }, SD_BUS_VTABLE_UNPRIVILEGED),
      SD_BUS_PROPERTY("ProtocolVersion", "i",
          [](sd_bus *, const char *, const char *, const char *, sd_bus_message *reply,
              void *, sd_bus_error *) -> int {
            return sd_bus_message_append(reply, "i", 0);
          }, 0, SD_BUS_VTABLE_PROPERTY_CONST),
      SD_BUS_PROPERTY("RegisteredStatusNotifierItems", "as",
          [](sd_bus *, const char *, const char *, const char *, sd_bus_message *reply,
              void *data, sd_bus_error *) -> int {
            const auto &watcher = *static_cast<StatusNotifierWatcher *>(data);
            int result = sd_bus_message_open_container(reply, 'a', "s");
            if (result < 0) return result;
            for (const auto &item : watcher.items_) {
              result = sd_bus_message_append(reply, "s", item.address.c_str());
              if (result < 0) return result;
            }
            return sd_bus_message_close_container(reply);
          }, 0, SD_BUS_VTABLE_PROPERTY_EMITS_CHANGE),
      SD_BUS_PROPERTY("IsStatusNotifierHostRegistered", "b",
          [](sd_bus *, const char *, const char *, const char *, sd_bus_message *reply,
              void *data, sd_bus_error *) -> int {
            return sd_bus_message_append(reply, "b",
                !static_cast<StatusNotifierWatcher *>(data)->hosts_.empty());
          }, 0, SD_BUS_VTABLE_PROPERTY_EMITS_CHANGE),
      SD_BUS_SIGNAL("StatusNotifierItemRegistered", "s", 0),
      SD_BUS_SIGNAL("StatusNotifierItemUnregistered", "s", 0),
      SD_BUS_SIGNAL("StatusNotifierHostRegistered", "", 0),
      SD_BUS_SIGNAL("StatusNotifierHostUnregistered", "", 0),
      SD_BUS_VTABLE_END,
  };
  bool success = sd_bus_match_signal_async(bus, &owner_match_, kDbus, kDbusPath,
      kDbus, "NameOwnerChanged", owner_changed, nullptr, this) >= 0;
  for (auto &alias : aliases_) {
    if (!success) break;
    success = sd_bus_add_object_vtable(bus, &alias.object, kWatcher, alias.name,
                                     vtable, this) >= 0 &&
              sd_bus_call_method_async(bus, &alias.probe, kDbus, kDbusPath,
                  kDbus, "GetNameOwner", owner_reply, &alias, "s", alias.name) >= 0;
  }
  if (success) return true;
  clear_bus_state();
  bus_.close();
  return false;
}

void StatusNotifierWatcher::clear_bus_state() {
  pending_.clear();
  items_.clear();
  hosts_.clear();
  owner_match_ = sd_bus_slot_unref(owner_match_);
  for (auto &alias : aliases_) {
    alias.probe = sd_bus_slot_unref(alias.probe);
    alias.object = sd_bus_slot_unref(alias.object);
    alias.owner.clear();
    alias.known = false;
  }
  unique_name_.clear();
  claim_attempted_ = false;
  suspended_ = false;
}

void StatusNotifierWatcher::disconnect() {
  clear_bus_state();
  retry_connection();
}

void StatusNotifierWatcher::retry_connection() {
  if (retry_source_ != 0) return;
  retry_source_ = g_timeout_add_seconds(2, [](gpointer data) -> gboolean {
    auto &watcher = *static_cast<StatusNotifierWatcher *>(data);
    if (!watcher.connect()) return G_SOURCE_CONTINUE;
    watcher.retry_source_ = 0;
    return G_SOURCE_REMOVE;
  }, this);
}

bool StatusNotifierWatcher::active() const {
  return !suspended_ && !unique_name_.empty() &&
      std::ranges::any_of(aliases_, [this](const Alias &alias) {
        return alias.owner == unique_name_;
      });
}

void StatusNotifierWatcher::reconcile_names() {
  if (!std::ranges::all_of(aliases_, &Alias::known)) return;
  auto *bus = bus_.get();
  if (unique_name_.empty()) {
    const char *name = nullptr;
    if (sd_bus_get_unique_name(bus, &name) < 0 || name == nullptr) return;
    unique_name_ = name;
  }
  suspended_ = std::ranges::any_of(aliases_, [this](const Alias &alias) {
    return !alias.owner.empty() && alias.owner != unique_name_;
  });
  if (suspended_) {
    for (auto &alias : aliases_)
      if (alias.owner == unique_name_)
        sd_bus_release_name_async(bus, nullptr, alias.name, nullptr, nullptr);
    items_.clear();
    hosts_.clear();
    claim_attempted_ = false;
    return;
  }
  if (active() || claim_attempted_) return;
  claim_attempted_ = true;
  for (const auto &alias : aliases_)
    sd_bus_request_name_async(bus, nullptr, alias.name, 0, nullptr, nullptr);
}

int StatusNotifierWatcher::owner_reply(sd_bus_message *message, void *data,
                                      sd_bus_error *) {
  auto &alias = *static_cast<Alias *>(data);
  alias.probe = sd_bus_slot_unref(alias.probe);
  try {
    const char *name = nullptr;
    if (sd_bus_message_is_method_error(message, SD_BUS_ERROR_NAME_HAS_NO_OWNER) > 0)
      alias.owner.clear();
    else if (sd_bus_message_is_method_error(message, nullptr) != 0 ||
             sd_bus_message_read(message, "s", &name) <= 0)
      return 0;
    else
      alias.owner = name;
    alias.known = true;
    alias.watcher->reconcile_names();
  } catch (...) {
  }
  return 0;
}

int StatusNotifierWatcher::owner_changed(sd_bus_message *message, void *data,
                                         sd_bus_error *) {
  auto &watcher = *static_cast<StatusNotifierWatcher *>(data);
  const char *name = nullptr, *old_owner = nullptr, *new_owner = nullptr;
  if (sd_bus_message_read(message, "sss", &name, &old_owner, &new_owner) <= 0)
    return 0;
  try {
    if (*old_owner != '\0') watcher.remove_registrations(name, old_owner);
    for (auto &alias : watcher.aliases_) {
      if (std::string_view(name) != alias.name) continue;
      alias.owner = new_owner;
      alias.known = true;
      alias.probe = sd_bus_slot_unref(alias.probe);
      if (*old_owner != '\0' && *new_owner == '\0')
        watcher.claim_attempted_ = false;
      watcher.reconcile_names();
      break;
    }
  } catch (...) {
  }
  return 0;
}

int StatusNotifierWatcher::register_client(sd_bus_message *message, sd_bus_error *error,
                                          bool item) {
  if (!active())
    return sd_bus_error_set_const(error, SD_BUS_ERROR_NOT_SUPPORTED,
                                  "Another watcher owns the tray.");
  const char *argument = nullptr;
  const char *sender = sd_bus_message_get_sender(message);
  if (sender == nullptr || sd_bus_message_read(message, "s", &argument) <= 0)
    return -EINVAL;
  const std::string_view value(argument);
  Registration registration;
  registration.owner = sender;
  if (item && value.starts_with('/')) {
    registration.service = sender;
    registration.path = value;
  } else {
    const auto slash = value.find('/');
    registration.service = value.substr(0, slash);
    if (item)
      registration.path = slash == std::string_view::npos
          ? kDefaultItemPath : value.substr(slash);
    else if (slash != std::string_view::npos)
      return -EINVAL;
  }
  if (sd_bus_service_name_is_valid(registration.service.c_str()) <= 0 ||
      (item && sd_bus_object_path_is_valid(registration.path.c_str()) <= 0))
    return -EINVAL;
  registration.address = registration.service + registration.path;
  if (registration.service == sender)
    return add_client(message, std::move(registration), item);
  if (registration.service.starts_with(':'))
    return sd_bus_error_set_const(error, SD_BUS_ERROR_ACCESS_DENIED,
                                  "Registration must belong to its caller.");

  auto pending = std::make_unique<Pending>();
  pending->watcher = this;
  pending->invocation = sd_bus_message_ref(message);
  pending->registration = std::move(registration);
  pending->item = item;
  auto &entry = pending_.emplace_back(std::move(pending));
  const auto result = sd_bus_call_method_async(bus_.get(), &entry->query,
      kDbus, kDbusPath, kDbus, "GetNameOwner", registration_reply, entry.get(),
      "s", entry->registration.service.c_str());
  if (result < 0) {
    pending_.pop_back();
    return result;
  }
  return 1;
}

int StatusNotifierWatcher::registration_reply(sd_bus_message *message, void *data,
                                              sd_bus_error *) {
  auto *key = static_cast<Pending *>(data);
  auto &watcher = *key->watcher;
  const auto found = std::ranges::find_if(watcher.pending_,
      [key](const auto &pending) { return pending.get() == key; });
  if (found == watcher.pending_.end()) return 0;
  auto pending = std::move(*found);
  watcher.pending_.erase(found);
  const char *owner = nullptr;
  if (!watcher.active() ||
      sd_bus_message_is_method_error(message, nullptr) != 0 ||
      sd_bus_message_read(message, "s", &owner) <= 0 ||
      pending->registration.owner != owner) {
    sd_bus_reply_method_errorf(pending->invocation, SD_BUS_ERROR_ACCESS_DENIED,
                               "Registration must belong to its caller.");
    return 0;
  }
  try {
    watcher.add_client(pending->invocation, std::move(pending->registration),
                       pending->item);
  } catch (...) {
    sd_bus_reply_method_errno(pending->invocation, ENOMEM, nullptr);
  }
  return 0;
}

int StatusNotifierWatcher::add_client(sd_bus_message *message,
                                     Registration registration, bool item) {
  auto &entries = item ? items_ : hosts_;
  if (std::ranges::none_of(entries, [&](const Registration &existing) {
        return existing.owner == registration.owner && existing.path == registration.path;
      })) {
    entries.push_back(std::move(registration));
    announce(item, true, entries.back().address.c_str());
  }
  return sd_bus_reply_method_return(message, "");
}

void StatusNotifierWatcher::remove_registrations(const char *name, const char *previous_owner) {
  const auto remove = [&](auto &entries, bool item) {
    for (auto it = entries.begin(); it != entries.end();) {
      if (it->owner != previous_owner ||
          (it->service != name && it->owner != name)) {
        ++it;
        continue;
      }
      const auto address = std::move(it->address);
      it = entries.erase(it);
      announce(item, false, address.c_str());
    }
  };
  remove(items_, true);
  remove(hosts_, false);
}

void StatusNotifierWatcher::announce(bool item, bool added, const char *address) {
  const auto *property = item ? "RegisteredStatusNotifierItems"
                              : "IsStatusNotifierHostRegistered";
  for (const auto &alias : aliases_) {
    if (unique_name_.empty() || alias.owner != unique_name_) continue;
    sd_bus_emit_properties_changed(bus_.get(), kWatcher, alias.name, property, nullptr);
    if (item)
      sd_bus_emit_signal(bus_.get(), kWatcher, alias.name,
          added ? "StatusNotifierItemRegistered" : "StatusNotifierItemUnregistered",
          "s", address);
    else
      sd_bus_emit_signal(bus_.get(), kWatcher, alias.name,
          added ? "StatusNotifierHostRegistered" : "StatusNotifierHostUnregistered", "");
  }
}

}  // namespace plainroot::panel
