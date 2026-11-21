#include "tray_menu.hpp"

#include <glib.h>

#include <array>
#include <cstring>
#include <set>
#include <string_view>
#include <utility>

namespace plainroot::panel {
namespace {

constexpr auto kMenu = "com.canonical.dbusmenu";
constexpr size_t kMaximumItems = 128;
constexpr size_t kMaximumLabelBytes = 4096;
constexpr uint64_t kRequestTimeout = 1500000;

std::string plain_label(std::string_view label) {
  std::string text;
  text.reserve(label.size());
  for (size_t i = 0; i < label.size(); ++i) {
    if (label[i] == '_' && i + 1 < label.size()) ++i;
    text.push_back(label[i] == '\n' || label[i] == '\r' ? ' ' : label[i]);
  }
  return text;
}

template<class T>
bool property(sd_bus_message *message, const char *type, T *value) {
  return sd_bus_message_enter_container(message, 'v', type) > 0 &&
         sd_bus_message_read(message, type, value) > 0 &&
         sd_bus_message_exit_container(message) >= 0;
}

bool read_properties(sd_bus_message *message, TrayMenuItem &item, bool &visible) {
  if (sd_bus_message_enter_container(message, 'a', "{sv}") <= 0) return false;
  int next;
  while ((next = sd_bus_message_enter_container(message, 'e', "sv")) > 0) {
    const char *key = nullptr;
    if (sd_bus_message_read(message, "s", &key) <= 0) return false;
    const std::string_view name(key);
    if (name == "enabled" || name == "visible") {
      int value;
      if (!property(message, "b", &value)) return false;
      (name == "visible" ? visible : item.enabled) = value != 0;
    } else if (name == "toggle-state") {
      int32_t state;
      if (!property(message, "i", &state)) return false;
      item.checked = state == 1;
    } else if (name == "label" || name == "type" || name == "children-display" ||
               name == "toggle-type") {
      const char *value = nullptr;
      if (!property(message, "s", &value)) return false;
      const std::string_view text(value);
      if (name == "label" && text.size() <= kMaximumLabelBytes)
        item.label = plain_label(text);
      else if (name == "type")
        item.separator = text == "separator";
      else if (name == "children-display")
        item.submenu = text == "submenu";
      else if (name == "toggle-type")
        item.toggle = text == "radio" ? TrayMenuItem::Toggle::radio
            : text == "checkmark" ? TrayMenuItem::Toggle::check : TrayMenuItem::Toggle::none;
    } else if (sd_bus_message_skip(message, "v") <= 0) {
      return false;
    }
    if (sd_bus_message_exit_container(message) < 0) return false;
  }
  return next == 0 && sd_bus_message_exit_container(message) >= 0;
}

bool read_layout(sd_bus_message *message, int32_t parent, std::vector<TrayMenuItem> &items) {
  constexpr auto kNode = "ia{sv}av";
  int32_t root;
  if (sd_bus_message_is_method_error(message, nullptr) != 0 ||
      sd_bus_message_skip(message, "u") <= 0 ||
      sd_bus_message_enter_container(message, 'r', kNode) <= 0 ||
      sd_bus_message_read(message, "i", &root) <= 0 || root != parent ||
      sd_bus_message_skip(message, "a{sv}") <= 0 ||
      sd_bus_message_enter_container(message, 'a', "v") <= 0)
    return false;

  int next = 0;
  std::set<int32_t> ids{parent};
  for (size_t index = 0; index < kMaximumItems &&
       (next = sd_bus_message_enter_container(message, 'v', "(ia{sv}av)")) > 0; ++index) {
    TrayMenuItem item;
    bool visible = true;
    if (sd_bus_message_enter_container(message, 'r', kNode) <= 0 ||
        sd_bus_message_read(message, "i", &item.id) <= 0 ||
        !read_properties(message, item, visible) ||
        sd_bus_message_enter_container(message, 'a', "v") <= 0)
      return false;
    int child;
    while ((child = sd_bus_message_skip(message, "v")) > 0) item.submenu = true;
    if (child < 0 || sd_bus_message_exit_container(message) < 0 ||
        sd_bus_message_exit_container(message) < 0 ||
        sd_bus_message_exit_container(message) < 0)
      return false;
    if (!ids.insert(item.id).second || !visible) continue;
    if ((item.separator && !items.empty() && !items.back().separator) ||
        (!item.separator && !item.label.empty()))
      items.push_back(std::move(item));
  }
  if (!items.empty() && items.back().separator) items.pop_back();
  return next >= 0;
}

void event(sd_bus *bus, const TrayMenuEndpoint &endpoint, int32_t id, const char *name) {
  if (bus == nullptr) return;
  sd_bus_message *message = nullptr;
  if (sd_bus_message_new_method_call(bus, &message, endpoint.owner.c_str(),
          endpoint.path.c_str(), kMenu, "Event") >= 0 &&
      sd_bus_message_set_expect_reply(message, 0) >= 0 &&
      sd_bus_message_append(message, "isvu", id, name, "i", 0,
          static_cast<uint32_t>(g_get_monotonic_time() / 1000)) >= 0)
    sd_bus_send(bus, message, nullptr);
  sd_bus_message_unref(message);
}

}  // namespace

TrayMenu::~TrayMenu() { close(); }

bool TrayMenu::open(sd_bus *bus, TrayMenuEndpoint endpoint, Updated updated) {
  close();
  if (bus == nullptr || endpoint.owner.empty()) return false;
  if (sd_bus_match_signal_async(bus, &signals_, endpoint.owner.c_str(),
          endpoint.path.c_str(), kMenu, nullptr,
          [](sd_bus_message *message, void *data, sd_bus_error *) {
            const auto *member = sd_bus_message_get_member(message);
            if (member != nullptr && (std::strcmp(member, "LayoutUpdated") == 0 ||
                                      std::strcmp(member, "ItemsPropertiesUpdated") == 0)) {
              try { static_cast<TrayMenu *>(data)->changed(); } catch (...) {}
            }
            return 0;
          }, nullptr, this) < 0)
    return false;
  bus_ = sd_bus_ref(bus);
  endpoint_ = std::move(endpoint);
  updated_ = std::move(updated);
  show(0);
  return true;
}

void TrayMenu::show(int32_t parent) {
  if (bus_ == nullptr) return;
  if (parent != parent_) event(bus_, endpoint_, parent_, "closed");
  reply_ = sd_bus_slot_unref(reply_);
  parent_ = parent;
  event(bus_, endpoint_, parent_, "opened");
  request(true);
}

void TrayMenu::close() {
  if (bus_ != nullptr) event(bus_, endpoint_, parent_, "closed");
  reply_ = sd_bus_slot_unref(reply_);
  signals_ = sd_bus_slot_unref(signals_);
  bus_ = sd_bus_unref(bus_);
  updated_ = {};
  parent_ = 0;
  dirty_ = false;
}

void TrayMenu::activate(sd_bus *bus, const TrayMenuEndpoint &endpoint, int32_t item) {
  event(bus, endpoint, item, "clicked");
}

void TrayMenu::request(bool about_to_show) {
  constexpr std::array properties{"label", "type", "visible", "enabled",
                                  "toggle-type", "toggle-state", "children-display"};
  about_to_show_ = about_to_show;
  dirty_ = false;
  sd_bus_message *message = nullptr;
  int result = sd_bus_message_new_method_call(bus_, &message, endpoint_.owner.c_str(),
      endpoint_.path.c_str(), kMenu, about_to_show ? "AboutToShow" : "GetLayout");
  if (result >= 0) result = sd_bus_message_append(message, "i", parent_);
  if (result >= 0 && !about_to_show) {
    result = sd_bus_message_append(message, "i", 1);
    if (result >= 0) result = sd_bus_message_open_container(message, 'a', "s");
    for (const auto *name : properties) {
      if (result < 0) break;
      result = sd_bus_message_append(message, "s", name);
    }
    if (result >= 0) result = sd_bus_message_close_container(message);
  }
  if (result >= 0)
    result = sd_bus_call_async(bus_, &reply_, message,
        [](sd_bus_message *reply, void *data, sd_bus_error *) {
          try { static_cast<TrayMenu *>(data)->received(reply); } catch (...) {}
          return 0;
        }, this, kRequestTimeout);
  sd_bus_message_unref(message);
  if (result < 0) {
    if (about_to_show) {
      request(false);
    } else {
      auto notify = updated_;
      notify(false, {});
    }
  }
}

void TrayMenu::received(sd_bus_message *message) {
  reply_ = sd_bus_slot_unref(reply_);
  if (about_to_show_ || dirty_) {
    request(false);
    return;
  }
  std::vector<TrayMenuItem> items;
  const bool valid = read_layout(message, parent_, items);
  auto notify = updated_;
  notify(valid, std::move(items));
}

void TrayMenu::changed() {
  if (reply_ == nullptr)
    request(false);
  else if (!about_to_show_)
    dirty_ = true;
}

} // namespace plainroot::panel
