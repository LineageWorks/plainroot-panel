#include "notification_list.hpp"

#include <plainroot/i18n/i18n.h>
#include <plainroot/notifications/ui.h>
#include <plainroot/ui/style.h>

#include <glib.h>

#include <algorithm>
#include <string_view>
#include <utility>

namespace plainroot::panel {
namespace {

const char *_(const char *message) {
  return plainroot_i18n_gettext_v1("plainroot-panel", message);
}

bool add(plainroot_ui_widget *parent, plainroot_ui_widget *child) {
  return plainroot_ui_widget_add_child_v1(parent, child) == PLAINROOT_UI_RESULT_OK;
}

}  // namespace

bool NotificationList::add_icon(plainroot_ui_widget *row,
                                const std::shared_ptr<const NotificationIcon> &icon,
                                std::vector<Texture> &textures) {
  if (!icon) return true;
  const auto existing = std::ranges::find(textures_, icon, &Texture::icon);
  plainroot_render_image_id texture = 0;
  if (existing != textures_.end()) {
    texture = existing->id;
  } else {
    const plainroot_toolkit_image_data_v1 pixels{sizeof(pixels), icon->width, icon->height,
        size_t(icon->width) * 4, icon->rgba.data(), icon->rgba.size()};
    if (plainroot_toolkit_window_create_image_v1(window_, &pixels, &texture, nullptr, 0) !=
        PLAINROOT_TOOLKIT_RESULT_OK)
      return true;
  }
  textures.push_back({icon, texture});
  constexpr float icon_size = 32;
  return add(row, plainroot_ui_image_create_v1(context_, texture, icon->width, icon->height,
      icon_size, icon_size, PLAINROOT_UI_IMAGE_FIT_CONTAIN, nullptr, 0, 0));
}

void NotificationList::retire_unused(std::span<const Texture> previous,
                                     std::span<const Texture> current) {
  for (const auto &texture : previous)
    if (std::ranges::find(current, texture.id, &Texture::id) == current.end())
      retired_.push_back(texture.id);
  if (cleanup_source_ == 0 && !retired_.empty()) {
    cleanup_source_ = g_timeout_add(250, [](gpointer data) -> gboolean {
      auto &list = *static_cast<NotificationList *>(data);
      std::erase_if(list.retired_, [&list](plainroot_render_image_id texture) {
        return plainroot_toolkit_window_destroy_image_v1(list.window_, texture, nullptr, 0) ==
            PLAINROOT_TOOLKIT_RESULT_OK;
      });
      if (!list.retired_.empty()) return G_SOURCE_CONTINUE;
      list.cleanup_source_ = 0;
      return G_SOURCE_REMOVE;
    }, this);
  }
}

void NotificationList::detach() {
  if (cleanup_source_ != 0) g_source_remove(std::exchange(cleanup_source_, 0));
  if (list_ != nullptr) plainroot_ui_widget_destroy_subtree_v1(std::exchange(list_, nullptr));
  buttons_.clear();
  // Toolkit releases all images when it destroys the window.
  textures_.clear();
  retired_.clear();
  window_ = nullptr;
}

plainroot_ui_widget *NotificationList::add_entry(plainroot_ui_widget *list,
                                                const NotificationEntry &entry,
                                                std::vector<Texture> &textures) {
  auto *row = plainroot_ui_list_item_create_v1(context_, 0);
  const bool info = entry.urgency == PLAINROOT_NOTIFICATION_LOW;
  const std::string_view summary = entry.summary.empty() ? _("Notification") : std::string_view(entry.summary);
  const uint32_t on_info = PLAINROOT_UI_COLOR_ON_INFO_CONTAINER_V5;
  const uint32_t title_color = info ? on_info : uint32_t{PLAINROOT_UI_COLOR_ON_SURFACE_V3};
  auto *text = plainroot_ui_box_create_v1(context_, PLAINROOT_UI_AXIS_VERTICAL, 4, 1);
  auto *title = plainroot_ui_label_create_v1(context_, summary.data(), summary.size(),
      title_color, 0);
  if (!add(list, row) || !add_icon(row, entry.icon, textures) ||
      !add(row, text) || !add(text, title) ||
      plainroot_ui_label_set_typography_v1(title, PLAINROOT_UI_LABEL_TITLE_SMALL) != PLAINROOT_UI_RESULT_OK)
    return nullptr;

  const bool has_application = !entry.application.empty() && entry.application != summary;
  if (has_application) {
    auto *label = plainroot_ui_label_create_v1(context_, entry.application.data(),
        entry.application.size(), info ? on_info : uint32_t{PLAINROOT_UI_COLOR_ON_SURFACE_VARIANT_V3}, 0);
    if (!add(text, label) || plainroot_ui_label_set_typography_v1(label,
            PLAINROOT_UI_LABEL_LABEL_SMALL) != PLAINROOT_UI_RESULT_OK)
      return nullptr;
  }

  bool has_body = false;
  if (!entry.body.empty()) {
    const std::unique_ptr<plainroot_notification_body, decltype(&plainroot_notification_body_destroy)>
        body(plainroot_notification_body_create_v1(entry.body.data(), entry.body.size()),
             plainroot_notification_body_destroy);
    if (!body) return nullptr;
    has_body = plainroot_notification_body_has_content_v1(body.get()) != 0;
    if (has_body) {
      auto *widget = plainroot_ui_rich_text_create_v1(context_, 0, 0);
      struct Upload {
        plainroot_toolkit_window *window;
        std::vector<Texture> *textures;
      } upload{window_, &textures};
      plainroot_notification_body_view_v1 options{};
      options.struct_size = sizeof(options);
      options.text_color = info ? on_info : uint32_t{PLAINROOT_UI_COLOR_ON_SURFACE_VARIANT_V3};
      options.link_color = info ? on_info : uint32_t{PLAINROOT_UI_COLOR_PRIMARY_V3};
      options.link_activated = [](void *, const char *uri, uint32_t length) {
        if (plainroot_notification_body_open_link_v1(uri, length) != PLAINROOT_NOTIFICATIONS_OK)
          g_warning("Could not open notification link");
      };
      options.upload = [](void *data, size_t, const plainroot_toolkit_image_data_v1 *pixels) {
        auto &upload = *static_cast<Upload *>(data);
        plainroot_render_image_id image = 0;
        if (plainroot_toolkit_window_create_image_v1(upload.window, pixels, &image, nullptr, 0) ==
            PLAINROOT_TOOLKIT_RESULT_OK)
          upload.textures->push_back({nullptr, image});
        return image;
      };
      options.upload_data = &upload;
      if (!add(text, widget) || plainroot_notification_body_append_v1(body.get(), widget, &options) !=
              PLAINROOT_UI_RESULT_OK)
        return nullptr;
    }
  }
  const auto variant = has_body ? PLAINROOT_UI_LIST_ITEM_THREE_LINE
      : has_application ? PLAINROOT_UI_LIST_ITEM_TWO_LINE : PLAINROOT_UI_LIST_ITEM_ONE_LINE;
  if (plainroot_ui_list_item_set_variant_v1(row, variant) !=
      PLAINROOT_UI_RESULT_OK)
    return nullptr;

  const std::string_view dismiss = _("Dismiss notification");
  auto *close = plainroot_ui_icon_button_create_v1(context_, PLAINROOT_UI_ICON_CLOSE,
      dismiss.data(), dismiss.size(), 0, [](void *data, plainroot_ui_widget *widget) {
        auto &list = *static_cast<NotificationList *>(data);
        const auto button = std::ranges::find(list.buttons_, widget, &DismissButton::widget);
        if (button != list.buttons_.end())
          (void)plainroot_notification_history_dismiss_v1(list.watch_, button->id);
      }, this);
  if (!add(row, close) || plainroot_ui_widget_set_accessible_description_v1(
          close, summary.data(), summary.size()) != PLAINROOT_UI_RESULT_OK)
    return nullptr;
  constexpr std::string_view info_close = "notification-info-dismiss";
  if (info && (plainroot_ui_widget_set_surface_color_role_v1(row, PLAINROOT_UI_COLOR_INFO_CONTAINER_V5) !=
                  PLAINROOT_UI_RESULT_OK ||
              plainroot_ui_widget_set_style_classes_v1(close, info_close.data(), info_close.size()) !=
                  PLAINROOT_UI_RESULT_OK))
    return nullptr;
  return close;
}

plainroot_ui_widget *NotificationList::build(plainroot_ui_context *context) {
  context_ = context;
  list_ = nullptr;
  buttons_.clear();
  root_ = plainroot_ui_box_create_v1(context, PLAINROOT_UI_AXIS_VERTICAL, 0, 0);
  empty_ = plainroot_ui_alignment_create_v1(context,
      PLAINROOT_UI_ALIGN_CENTER, PLAINROOT_UI_ALIGN_CENTER, 0);
  const std::string_view caption = _("No notifications");
  auto *label = plainroot_ui_label_create_v1(context, caption.data(), caption.size(),
                                            PLAINROOT_UI_COLOR_ON_SURFACE_VARIANT_V3, 0);
  return add(root_, empty_) && add(empty_, label) &&
      plainroot_ui_widget_set_minimum_size_v1(empty_, 0, 128) == PLAINROOT_UI_RESULT_OK
      ? root_ : nullptr;
}

bool NotificationList::update(std::span<const NotificationEntry> entries,
                              plainroot_ui_widget **next_focus) {
  if (window_ == nullptr) return false;
  std::vector<DismissButton> buttons;
  std::vector<Texture> textures;
  buttons.reserve(entries.size());
  const auto texture_limit = entries.size() * (1 + PLAINROOT_NOTIFICATION_BODY_IMAGE_LIMIT_V1);
  textures.reserve(texture_limit);
  retired_.reserve(retired_.size() + std::max(texture_limit, textures_.size()));
  plainroot_ui_widget *next = nullptr;
  if (!entries.empty()) {
    next = plainroot_ui_list_create_v1(context_, 0);
    if (next == nullptr) return false;
    for (const auto &entry : entries) {
      auto *close = add_entry(next, entry, textures);
      if (close == nullptr) {
        plainroot_ui_widget_destroy_subtree_v1(next);
        retire_unused(textures, textures_);
        return false;
      }
      buttons.push_back({close, entry.id});
    }
    if (!add(root_, next)) {
      plainroot_ui_widget_destroy_subtree_v1(next);
      retire_unused(textures, textures_);
      return false;
    }
  }
  if (next_focus != nullptr) {
    const auto *pending_focus = std::exchange(*next_focus, nullptr);
    if (!buttons.empty()) {
      const auto focused = std::ranges::find_if(buttons_, [pending_focus](const DismissButton &button) {
        if (button.widget == pending_focus) return true;
        plainroot_ui_accessibility_info_v1 info{};
        info.struct_size = sizeof(info);
        return plainroot_ui_widget_accessibility_v1(button.widget, &info) == PLAINROOT_UI_RESULT_OK &&
            (info.state & PLAINROOT_UI_WIDGET_STATE_FOCUSED) != 0;
      });
      if (focused != buttons_.end()) {
        const auto match = std::ranges::find(buttons, focused->id, &DismissButton::id);
        const auto index = std::min(static_cast<size_t>(focused - buttons_.begin()), buttons.size() - 1);
        *next_focus = match != buttons.end() ? match->widget : buttons[index].widget;
      }
    }
  }
  if (list_ != nullptr) plainroot_ui_widget_destroy_subtree_v1(list_);
  list_ = next;
  buttons_ = std::move(buttons);
  retire_unused(textures_, textures);
  textures_ = std::move(textures);
  return plainroot_ui_widget_set_visible_v1(empty_, entries.empty()) == PLAINROOT_UI_RESULT_OK;
}

}  // namespace plainroot::panel
