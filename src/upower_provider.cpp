#include "upower_provider.hpp"

#include <cmath>
#include <cstring>
#include <string_view>

namespace plainroot::panel {
namespace {

constexpr auto kService = "org.freedesktop.UPower";
constexpr auto kRoot = "/org/freedesktop/UPower";
constexpr auto kDevice = "org.freedesktop.UPower.Device";
constexpr auto kProperties = "org.freedesktop.DBus.Properties";

template<class Callback>
bool visit_properties(sd_bus_message *message, Callback callback) {
  if (sd_bus_message_is_method_error(message, nullptr) != 0 ||
      sd_bus_message_enter_container(message, 'a', "{sv}") <= 0)
    return false;
  int entry = 0;
  while ((entry = sd_bus_message_enter_container(message, 'e', "sv")) > 0) {
    const char *key = nullptr;
    if (sd_bus_message_read(message, "s", &key) <= 0 ||
        !callback(std::string_view(key)) ||
        sd_bus_message_exit_container(message) < 0)
      return false;
  }
  return entry == 0 && sd_bus_message_exit_container(message) >= 0;
}

template<class Value>
bool read_property(sd_bus_message *message, const char *type, Value *value) {
  const char *contents = nullptr;
  if (sd_bus_message_peek_type(message, nullptr, &contents) <= 0) return false;
  if (contents == nullptr || std::strcmp(contents, type) != 0)
    return sd_bus_message_skip(message, "v") >= 0;

  Value next{};
  if (sd_bus_message_enter_container(message, 'v', type) <= 0 ||
      sd_bus_message_read(message, type, &next) <= 0 ||
      sd_bus_message_exit_container(message) < 0)
    return false;
  *value = next;
  return true;
}

}  // namespace

UPowerProvider::UPowerProvider(Updated callback, void *user_data)
    : callback_(callback), user_data_(user_data) {}

UPowerProvider::~UPowerProvider() {
  if (refresh_source_ != 0) g_source_remove(refresh_source_);
  if (retry_source_ != 0) g_source_remove(retry_source_);
  clear_request();
  for (auto *slot : matches_) sd_bus_slot_unref(slot);
}

void UPowerProvider::start() {
  if (bus_.get() == nullptr && retry_source_ == 0 && !connect())
    retry_connection();
}

bool UPowerProvider::connect() {
  if (!bus_.open(DbusConnection::Bus::system,
          [](void *data) {
            static_cast<UPowerProvider *>(data)->disconnect();
          }, this))
    return false;
  auto *connection = bus_.get();
  sd_bus_set_method_call_timeout(connection, 2'000'000);
  const bool installed =
      sd_bus_add_match_async(connection, &matches_[0],
          "type='signal',sender='org.freedesktop.DBus',"
          "path='/org/freedesktop/DBus',interface='org.freedesktop.DBus',"
          "member='NameOwnerChanged',arg0='org.freedesktop.UPower'",
          owner_changed, nullptr, this) >= 0 &&
      sd_bus_add_match_async(connection, &matches_[1],
          "type='signal',sender='org.freedesktop.UPower',"
          "path_namespace='/org/freedesktop/UPower',"
          "interface='org.freedesktop.DBus.Properties',member='PropertiesChanged'",
          properties_changed, nullptr, this) >= 0 &&
      sd_bus_match_signal_async(connection, &matches_[2], kService, kRoot, kService,
          "DeviceAdded", device_changed, nullptr, this) >= 0 &&
      sd_bus_match_signal_async(connection, &matches_[3], kService, kRoot, kService,
          "DeviceRemoved", device_changed, nullptr, this) >= 0;
  if (!installed) {
    for (auto &slot : matches_) slot = sd_bus_slot_unref(slot);
    bus_.close();
    return false;
  }
  schedule_refresh();
  return true;
}

void UPowerProvider::disconnect() {
  clear_request();
  for (auto &slot : matches_) slot = sd_bus_slot_unref(slot);
  device_path_.clear();
  publish({});
  retry_connection();
}

void UPowerProvider::retry_connection() {
  if (retry_source_ != 0) return;
  retry_source_ = g_timeout_add_seconds(2, [](gpointer data) -> gboolean {
    auto &provider = *static_cast<UPowerProvider *>(data);
    if (!provider.connect()) return G_SOURCE_CONTINUE;
    provider.retry_source_ = 0;
    return G_SOURCE_REMOVE;
  }, this);
}

void UPowerProvider::schedule_refresh() {
  dirty_ = true;
  if (refresh_source_ != 0 || request_ != nullptr || bus_.get() == nullptr)
    return;
  refresh_source_ = g_idle_add([](gpointer data) -> gboolean {
    auto &provider = *static_cast<UPowerProvider *>(data);
    provider.refresh_source_ = 0;
    provider.begin_refresh();
    return G_SOURCE_REMOVE;
  }, this);
}

void UPowerProvider::begin_refresh() {
  if (bus_.get() == nullptr) return;
  dirty_ = false;
  sample_ = {};
  auto *connection = bus_.get();
  if (sd_bus_call_method_async(connection, &request_, kService, kRoot,
          kService, "GetDisplayDevice", display_reply, this, "") < 0)
    finish_refresh(false);
}

void UPowerProvider::clear_request() {
  request_ = sd_bus_slot_unref(request_);
}

void UPowerProvider::finish_refresh(bool success) {
  clear_request();
  if (dirty_) {
    schedule_refresh();
    return;
  }
  if (!success || !sample_.present) {
    publish({});
    return;
  }
  if (!*sample_.present) {
    publish({sample_.on_battery == false ? PowerActivity::mains
                                        : PowerActivity::unavailable,
             std::nullopt, sample_.on_battery});
    return;
  }

  auto activity = PowerActivity::battery;
  switch (sample_.state) {
    case 1: activity = PowerActivity::charging; break;
    case 2: activity = PowerActivity::discharging; break;
    case 3: activity = PowerActivity::empty; break;
    case 4: activity = PowerActivity::charged; break;
    case 5: activity = PowerActivity::waiting_to_charge; break;
    case 6: activity = PowerActivity::discharging; break;
    default:
      if (sample_.on_battery == true) activity = PowerActivity::discharging;
      break;
  }
  auto percentage = sample_.percentage;
  if (sample_.state == 0 && percentage == 0) percentage.reset();
  publish({activity, percentage, sample_.on_battery});
}

void UPowerProvider::publish(PowerState state) {
  if (state == published_) return;
  published_ = state;
  try {
    if (callback_ != nullptr) callback_(user_data_, state);
  } catch (...) {
  }
}

int UPowerProvider::owner_changed(sd_bus_message *message, void *data, sd_bus_error *) {
  auto &provider = *static_cast<UPowerProvider *>(data);
  const char *name = nullptr, *old_owner = nullptr, *new_owner = nullptr;
  if (sd_bus_message_read(message, "sss", &name, &old_owner, &new_owner) <= 0)
    return 0;
  provider.clear_request();
  provider.device_path_.clear();
  provider.publish({});
  if (*new_owner != '\0') provider.schedule_refresh();
  return 0;
}

int UPowerProvider::properties_changed(sd_bus_message *message, void *data, sd_bus_error *) {
  auto &provider = *static_cast<UPowerProvider *>(data);
  const auto *path = sd_bus_message_get_path(message);
  const char *interface = nullptr;
  if (path == nullptr || sd_bus_message_read(message, "s", &interface) <= 0)
    return 0;
  const std::string_view object(path);
  if ((object == kRoot && std::string_view(interface) == kService) ||
      (object == provider.device_path_ && std::string_view(interface) == kDevice))
    provider.schedule_refresh();
  return 0;
}

int UPowerProvider::device_changed(sd_bus_message *, void *data, sd_bus_error *) {
  static_cast<UPowerProvider *>(data)->schedule_refresh();
  return 0;
}

int UPowerProvider::display_reply(sd_bus_message *message, void *data, sd_bus_error *) {
  auto &provider = *static_cast<UPowerProvider *>(data);
  provider.clear_request();
  const char *device = nullptr;
  if (sd_bus_message_is_method_error(message, nullptr) != 0 ||
      sd_bus_message_read(message, "o", &device) <= 0) {
    provider.finish_refresh(false);
    return 0;
  }
  try {
    provider.device_path_ = device;
  } catch (...) {
    provider.finish_refresh(false);
    return 0;
  }

  provider.reading_root_ = true;
  if (sd_bus_call_method_async(provider.bus_.get(), &provider.request_, kService,
          kRoot, kProperties, "GetAll", properties_reply, &provider, "s",
          kService) < 0)
    provider.finish_refresh(false);
  return 0;
}

int UPowerProvider::properties_reply(sd_bus_message *message, void *data, sd_bus_error *) {
  auto &provider = *static_cast<UPowerProvider *>(data);
  provider.clear_request();
  if (provider.reading_root_) {
    const bool parsed = visit_properties(message, [&](std::string_view key) {
      if (key != "OnBattery") return sd_bus_message_skip(message, "v") >= 0;
      int on_battery = -1;
      if (!read_property(message, "b", &on_battery)) return false;
      if (on_battery >= 0) provider.sample_.on_battery = on_battery != 0;
      return true;
    });
    provider.reading_root_ = false;
    if (!parsed ||
        sd_bus_call_method_async(provider.bus_.get(), &provider.request_, kService,
            provider.device_path_.c_str(), kProperties, "GetAll",
            properties_reply, &provider, "s", kDevice) < 0)
      provider.finish_refresh(false);
    return 0;
  }

  const bool parsed = visit_properties(message, [&](std::string_view key) {
    if (key == "IsPresent") {
      int present = -1;
      if (!read_property(message, "b", &present)) return false;
      if (present >= 0) provider.sample_.present = present != 0;
    } else if (key == "Percentage") {
      double percentage = -1;
      if (!read_property(message, "d", &percentage)) return false;
      if (std::isfinite(percentage) && percentage >= 0 && percentage <= 100)
        provider.sample_.percentage = percentage;
    } else if (key == "State") {
      if (!read_property(message, "u", &provider.sample_.state)) return false;
    } else {
      return sd_bus_message_skip(message, "v") >= 0;
    }
    return true;
  });
  provider.finish_refresh(parsed);
  return 0;
}

}  // namespace plainroot::panel
