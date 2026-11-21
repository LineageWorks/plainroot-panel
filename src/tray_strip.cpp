#include "tray_strip.hpp"

#include <plainroot/i18n/i18n.h>

#include <algorithm>
#include <cmath>
#include <set>
#include <string_view>

namespace plainroot::panel {
namespace {

const char *_(const char *source) {
  return plainroot_i18n_gettext_v1("plainroot-panel", source);
}

} // namespace

TrayStrip::~TrayStrip() {
  if (retire_source_ != 0) g_source_remove(retire_source_);
}

void TrayStrip::set_window(plainroot_toolkit_window *window,
                            plainroot_ui_context *context,
                            plainroot_ui_widget *group, PanelPopup *popup,
                            StatusNotifierHost *host, RunAction run_action, void *action_data) {
  window_ = window;
  context_ = context;
  group_ = group;
  popup_ = popup;
  host_ = host;
  run_action_ = run_action;
  action_data_ = action_data;
  (void)plainroot_toolkit_window_set_context_menu_callback_v1(
      window_, on_context_menu, this);
}

void TrayStrip::set_position(int32_t x, int32_t y) {
  x_ = x;
  y_ = y;
}

void TrayStrip::ready() {
  ready_ = true;
  for (const auto &[address, control] : controls_)
    update_icon(*control, control->item);
}

void TrayStrip::update(const std::vector<TrayItem> &items) {
  if (items_ == items) return;
  if (popup_->is_open(PanelPopup::Kind::tray)) {
    const auto old_item = std::ranges::find(items_, menu_address_, &TrayItem::address);
    const auto new_item = std::ranges::find(items, menu_address_, &TrayItem::address);
    if (old_item == items_.end() || new_item == items.end() ||
        old_item->menu_path != new_item->menu_path)
      popup_->close();
  }
  items_ = items;
  refresh();
}

void TrayStrip::resize(uint32_t width) {
  if (width_ == width) return;
  width_ = width;
  refresh();
}

void TrayStrip::refresh() {
  const size_t capacity = width_ < 420 ? 1 : width_ < 600 ? 2 : width_ < 1000 ? 3 : 6;
  const bool overflow = items_.size() > capacity;
  const size_t end = overflow ? capacity - 1 : items_.size();
  if (visible_count_ != end && popup_->is_open(PanelPopup::Kind::tray))
    popup_->close();
  visible_count_ = end;
  std::set<std::string_view> visible;
  for (size_t i = 0; i < end; ++i) visible.insert(items_[i].address);
  std::vector<plainroot_ui_widget *> order;
  std::erase_if(controls_, [&](const auto &entry) {
    if (visible.contains(entry.first)) return false;
    if (popup_->anchor() == entry.second->widget) popup_->close();
    std::erase(ordered_, entry.second->widget);
    plainroot_ui_widget_destroy_subtree_v1(entry.second->widget);
    retire(entry.second->texture);
    return true;
  });

  for (size_t i = 0; i < end; ++i) {
    const auto &item = items_[i];
    const std::string_view title = item.title.empty()
        ? plainroot_i18n_gettext_v1("plainroot-panel", "Tray application")
        : item.title.c_str();
    auto found = controls_.find(item.address);
    if (found == controls_.end()) {
      auto entry = std::make_unique<Control>();
      entry->strip = this;
      entry->item.address = item.address;
      entry->widget = plainroot_ui_icon_button_create_v1(
          context_, PLAINROOT_UI_ICON_INFO, title.data(),
          static_cast<uint32_t>(title.size()), 0,
          [](void *data, plainroot_ui_widget *widget) {
            const auto &control = *static_cast<Control *>(data);
            try { control.strip->activate(control.item.address, widget); } catch (...) {}
          }, entry.get());
      if (entry->widget == nullptr) continue;
      if (plainroot_ui_widget_add_child_v1(group_, entry->widget) !=
          PLAINROOT_UI_RESULT_OK) {
        plainroot_ui_widget_destroy_subtree_v1(entry->widget);
        continue;
      }
      ordered_.push_back(entry->widget);
      found = controls_.emplace(item.address, std::move(entry)).first;
    }

    auto &control = *found->second;
    if (control.item.title != item.title)
      plainroot_ui_widget_set_accessible_name_v1(
          control.widget, title.data(), static_cast<uint32_t>(title.size()));
    if (control.item.icon != item.icon) update_icon(control, item);
    control.item = item;
    order.push_back(control.widget);
  }

  if (overflow) {
    if (more_ == nullptr) {
      const std::string_view name = plainroot_i18n_gettext_v1(
          "plainroot-panel", "More tray applications");
      more_ = plainroot_ui_icon_button_create_v1(
          context_, PLAINROOT_UI_ICON_MORE, name.data(),
          static_cast<uint32_t>(name.size()), 0,
          [](void *data, plainroot_ui_widget *anchor) {
            try {
              static_cast<TrayStrip *>(data)->show_overflow(anchor);
            } catch (...) {
            }
          }, this);
      if (more_ != nullptr) {
        if (plainroot_ui_widget_add_child_v1(group_, more_) == PLAINROOT_UI_RESULT_OK)
          ordered_.push_back(more_);
        else {
          plainroot_ui_widget_destroy_subtree_v1(more_);
          more_ = nullptr;
        }
      }
    }
    if (more_ != nullptr) order.push_back(more_);
  } else if (more_ != nullptr) {
    if (popup_->anchor() == more_) popup_->close();
    std::erase(ordered_, more_);
    plainroot_ui_widget_destroy_subtree_v1(more_);
    more_ = nullptr;
  }

  if (ordered_ != order) {
    for (auto *widget : ordered_) plainroot_ui_widget_remove_child_v1(group_, widget);
    for (auto *widget : order) plainroot_ui_widget_add_child_v1(group_, widget);
    ordered_ = std::move(order);
  }
  plainroot_ui_widget_set_visible_v1(group_, !ordered_.empty());
  plainroot_toolkit_window_request_redraw(window_);
}

void TrayStrip::show_overflow(plainroot_ui_widget *anchor) {
  std::vector<PanelPopup::Entry> entries;
  std::vector<std::string> addresses;
  for (size_t i = visible_count_; i < items_.size(); ++i) {
    const auto &item = items_[i];
    entries.push_back({.label = item.title.empty()
        ? plainroot_i18n_gettext_v1("plainroot-panel", "Tray application")
        : item.title, .keep_open = true});
    addresses.push_back(item.address);
  }
  const auto select = [this, anchor, addresses](size_t index) {
    activate(addresses.at(index), anchor);
  };
  popup_->show(PanelPopup::Kind::tray, window_, anchor, std::move(entries),
      select, false, [this, anchor, addresses = std::move(addresses)](size_t index) {
        activate(addresses.at(index), anchor, true);
      });
}

uint32_t TrayStrip::on_context_menu(void *data, plainroot_toolkit_window *,
                                   uint32_t keyboard, float x, float y) {
  auto &strip = *static_cast<TrayStrip *>(data);
  try {
    for (const auto &[address, control] : strip.controls_) {
      plainroot_ui_accessibility_info_v1 info{};
      info.struct_size = sizeof(info);
      plainroot_ui_rect_v1 bounds{sizeof(bounds), 0, 0, 0, 0};
      const bool matches = keyboard
          ? plainroot_ui_widget_accessibility_v1(control->widget, &info) == PLAINROOT_UI_RESULT_OK &&
                (info.state & PLAINROOT_UI_WIDGET_STATE_FOCUSED) != 0
          : plainroot_ui_widget_bounds_v1(control->widget, &bounds) == PLAINROOT_UI_RESULT_OK &&
                x >= bounds.x && x < bounds.x + bounds.width &&
                y >= bounds.y && y < bounds.y + bounds.height;
      if (!matches) continue;
      strip.activate(address, control->widget, true);
      return 1;
    }
  } catch (...) {
  }
  return 0;
}

void TrayStrip::activate(const std::string &address, plainroot_ui_widget *anchor,
                         bool context_menu) {
  const auto item = std::ranges::find(items_, address, &TrayItem::address);
  if (item == items_.end()) return;
  plainroot_ui_rect_v1 bounds{sizeof(bounds), 0, 0, 0, 0};
  if (plainroot_ui_widget_bounds_v1(anchor, &bounds) != PLAINROOT_UI_RESULT_OK) return;
  const auto x = x_ + std::lround(bounds.x + bounds.width / 2);
  const auto y = y_ + std::lround(bounds.y + bounds.height);
  if ((context_menu || item->menu_only) && !item->menu_path.empty() &&
      item->menu_path != "/" && item->menu_path != "/NO_DBUSMENU") {
    show_app_menu(*item, anchor, x, y);
    return;
  }
  if (popup_->is_open(PanelPopup::Kind::tray)) popup_->close();
  run([host = host_, address, x, y, context_menu] {
    host->activate(address, x, y, context_menu);
  });
}

void TrayStrip::show_app_menu(const TrayItem &item, plainroot_ui_widget *anchor,
                              int32_t x, int32_t y) {
  std::vector<PanelPopup::Entry> entries{
      {.label = _("Loading menu…"), .enabled = false}, {_("Close")}};
  const bool shown = popup_->is_open(PanelPopup::Kind::tray)
      ? popup_->replace(std::move(entries), [](size_t) {})
      : popup_->show(PanelPopup::Kind::tray, window_, anchor, std::move(entries), [](size_t) {});
  if (!shown) return;
  menu_address_ = item.address;
  menu_parents_ = {0};
  popup_->set_dismissed([this] {
    menu_.close();
    menu_address_.clear();
    menu_parents_.clear();
  });
  if (!host_->open_menu(item.address, menu_,
        [this](bool valid, std::vector<TrayMenuItem> items) {
          show_menu_items(valid, std::move(items));
        })) {
    const auto address = item.address;
    popup_->close();
    run([host = host_, address, x, y] { host->activate(address, x, y, true); });
  }
}

void TrayStrip::show_menu_items(bool valid, std::vector<TrayMenuItem> items) {
  navigating_ = false;
  if (!valid) items.clear();
  std::vector<PanelPopup::Entry> entries;
  if (menu_parents_.size() > 1)
    entries.push_back({.label = _("Back"), .keep_open = true});
  if (!valid || items.empty())
    entries.push_back({.label = valid ? _("No actions") : _("Menu unavailable"),
                       .enabled = false});
  bool can_select = menu_parents_.size() > 1;
  for (const auto &item : items) {
    if (item.enabled && !item.separator) can_select = true;
    std::string title = item.label;
    if (item.submenu) title.append(" …");
    entries.push_back({.label = std::move(title), .checked = item.checked,
        .radio = item.toggle == TrayMenuItem::Toggle::radio, .enabled = item.enabled,
        .separator = item.separator, .keep_open = true,
        .checkmark = item.toggle == TrayMenuItem::Toggle::check});
  }
  if (!can_select) entries.push_back({_("Close")});
  const bool has_back = menu_parents_.size() > 1;
  const auto address = menu_address_;
  popup_->replace(std::move(entries),
      [this, address, items = std::move(items), has_back](size_t index) {
        if (navigating_) return;
        if (has_back && index == 0) {
          navigating_ = true;
          menu_parents_.pop_back();
          menu_.show(menu_parents_.back());
          return;
        }
        index -= has_back ? 1 : 0;
        if (index >= items.size()) return;
        const auto &item = items[index];
        if (item.submenu) {
          if (std::ranges::find(menu_parents_, item.id) != menu_parents_.end()) return;
          navigating_ = true;
          menu_parents_.push_back(item.id);
          menu_.show(item.id);
          return;
        }
        const auto endpoint = menu_.endpoint();
        popup_->close();
        run([host = host_, address, endpoint, id = item.id] {
          host->activate_menu_item(address, endpoint, id);
        });
      });
}

void TrayStrip::run(std::function<void()> action) {
  run_action_(action_data_, std::move(action));
}

void TrayStrip::update_icon(Control &control, const TrayItem &item) {
  if (!ready_) return;
  if (!item.icon) {
    plainroot_ui_icon_button_set_image_v1(control.widget, 0, 0, 0);
    retire(control.texture);
    control.texture = 0;
    return;
  }
  const auto &icon = *item.icon;
  const plainroot_toolkit_image_data_v1 pixels{sizeof(pixels), icon.width,
      icon.height, size_t(icon.width) * 4, icon.rgba.data(), icon.rgba.size()};
  const auto result = control.texture == 0
      ? plainroot_toolkit_window_create_image_v1(
            window_, &pixels, &control.texture, nullptr, 0)
      : plainroot_toolkit_window_update_image_v1(
            window_, control.texture, &pixels, nullptr, 0);
  if (result == PLAINROOT_TOOLKIT_RESULT_OK)
    plainroot_ui_icon_button_set_image_v1(
        control.widget, control.texture, icon.width, icon.height);
}

void TrayStrip::retire(plainroot_render_image_id texture) {
  if (texture == 0) return;
  retired_.push_back(texture);
  if (retire_source_ == 0)
    retire_source_ = g_timeout_add(250, [](gpointer data) -> gboolean {
      auto &strip = *static_cast<TrayStrip *>(data);
      strip.collect_retired_images();
      if (!strip.retired_.empty()) return G_SOURCE_CONTINUE;
      strip.retire_source_ = 0;
      return G_SOURCE_REMOVE;
    }, this);
}

void TrayStrip::collect_retired_images() {
  std::erase_if(retired_, [this](plainroot_render_image_id image) {
    return plainroot_toolkit_window_destroy_image_v1(
        window_, image, nullptr, 0) == PLAINROOT_TOOLKIT_RESULT_OK;
  });
}

}  // namespace plainroot::panel
