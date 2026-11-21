#include "tray_strip.hpp"

#include <plainroot/i18n/i18n.h>

#include <algorithm>
#include <cmath>
#include <set>
#include <string_view>

namespace plainroot::panel {

TrayStrip::~TrayStrip() {
  if (retire_source_ != 0) g_source_remove(retire_source_);
}

void TrayStrip::set_window(plainroot_toolkit_window *window,
                            plainroot_ui_context *context,
                            plainroot_ui_widget *group, StatusNotifierHost *host,
                            PanelPopup *popup) {
  window_ = window;
  context_ = context;
  group_ = group;
  host_ = host;
  popup_ = popup;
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
  if (popup_ != nullptr && popup_->is_open(PanelPopup::Kind::tray)) popup_->close();
  items_ = items;
  refresh();
}

void TrayStrip::resize(uint32_t width) {
  if (width_ == width) return;
  width_ = width;
  refresh();
}

void TrayStrip::refresh() {
  const size_t capacity = width_ < 600 ? 2 : (width_ < 1000 ? 3 : 6);
  const bool overflow = items_.size() > capacity;
  const size_t page_size = overflow ? capacity - 1 : capacity;
  const size_t page_count = std::max(size_t{1}, (items_.size() + page_size - 1) / page_size);
  fallback_page_ %= page_count;
  const size_t start = popup_ == nullptr ? fallback_page_ * page_size : 0;
  const size_t end = std::min(items_.size(), start + page_size);
  if (popup_ != nullptr && visible_count_ != end &&
      popup_->is_open(PanelPopup::Kind::tray))
    popup_->close();
  visible_count_ = end;
  std::set<std::string_view> visible;
  for (size_t i = start; i < end; ++i) visible.insert(items_[i].address);
  std::vector<plainroot_ui_widget *> order;
  std::erase_if(controls_, [&](const auto &entry) {
    if (visible.contains(entry.first)) return false;
    std::erase(ordered_, entry.second->widget);
    plainroot_ui_widget_destroy_subtree_v1(entry.second->widget);
    retire(entry.second->texture);
    return true;
  });

  for (size_t i = start; i < end; ++i) {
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
            auto &strip = *control.strip;
            plainroot_ui_rect_v1 bounds{};
            bounds.struct_size = sizeof(bounds);
            plainroot_ui_widget_bounds_v1(widget, &bounds);
            strip.host_->activate(control.item.address,
                strip.x_ + std::lround(bounds.x + bounds.width / 2),
                strip.y_ + std::lround(bounds.y + bounds.height));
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
              auto &strip = *static_cast<TrayStrip *>(data);
              if (strip.popup_ != nullptr) {
                strip.show_overflow(anchor);
              } else {
                ++strip.fallback_page_;
                strip.refresh();
              }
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
    if (popup_ != nullptr && popup_->is_open(PanelPopup::Kind::tray)) popup_->close();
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
    entries.push_back({item.title.empty()
        ? plainroot_i18n_gettext_v1("plainroot-panel", "Tray application")
        : item.title});
    addresses.push_back(item.address);
  }
  plainroot_ui_rect_v1 bounds{};
  bounds.struct_size = sizeof(bounds);
  if (plainroot_ui_widget_bounds_v1(anchor, &bounds) != PLAINROOT_UI_RESULT_OK)
    return;
  const int x = x_ + std::lround(bounds.x + bounds.width / 2);
  const int y = y_ + std::lround(bounds.y + bounds.height);
  popup_->show(PanelPopup::Kind::tray, window_, anchor, std::move(entries),
      [this, x, y, addresses = std::move(addresses)](size_t index) {
        host_->activate(addresses.at(index), x, y);
      });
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
