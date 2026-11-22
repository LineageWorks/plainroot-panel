#include "notification_list.hpp"

#include <plainroot/i18n/i18n.h>
#include <plainroot/ui/content.h>
#include <plainroot/ui/style.h>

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

plainroot_ui_widget *NotificationList::add_entry(plainroot_ui_widget *list,
                                                const NotificationEntry &entry) {
  auto *row = plainroot_ui_list_item_create_v1(context_, 0);
  const bool has_body = !entry.body.empty();
  const bool info = entry.urgency == PLAINROOT_NOTIFICATION_LOW;
  const auto variant = has_body ? PLAINROOT_UI_LIST_ITEM_THREE_LINE : PLAINROOT_UI_LIST_ITEM_ONE_LINE;
  const std::string_view summary = entry.summary.empty() ? _("Notification") : std::string_view(entry.summary);
  const uint32_t on_info = PLAINROOT_UI_COLOR_ON_INFO_CONTAINER_V5;
  const uint32_t title_color = info ? on_info : uint32_t{PLAINROOT_UI_COLOR_ON_SURFACE_V3};
  auto *text = plainroot_ui_box_create_v1(context_, PLAINROOT_UI_AXIS_VERTICAL, 4, 1);
  auto *title = plainroot_ui_label_create_v1(context_, summary.data(), summary.size(),
      title_color, 0);
  if (!add(list, row) || !add(row, text) || !add(text, title) ||
      plainroot_ui_list_item_set_variant_v1(row, variant) != PLAINROOT_UI_RESULT_OK ||
      plainroot_ui_label_set_typography_v1(title, PLAINROOT_UI_LABEL_TITLE_SMALL) != PLAINROOT_UI_RESULT_OK)
    return nullptr;

  if (has_body) {
    auto *body = plainroot_ui_rich_text_create_v1(context_, 0, 0);
    const uint32_t body_color = info ? on_info : uint32_t{PLAINROOT_UI_COLOR_ON_SURFACE_VARIANT_V3};
    if (!add(text, body) || plainroot_ui_rich_text_append_v1(body, entry.body.data(),
            entry.body.size(), body_color,
            0, nullptr, 0, nullptr, nullptr) != PLAINROOT_UI_RESULT_OK)
      return nullptr;
  }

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
  std::vector<DismissButton> buttons;
  buttons.reserve(entries.size());
  plainroot_ui_widget *next = nullptr;
  if (!entries.empty()) {
    next = plainroot_ui_list_create_v1(context_, 0);
    if (next == nullptr) return false;
    for (const auto &entry : entries) {
      auto *close = add_entry(next, entry);
      if (close == nullptr) {
        plainroot_ui_widget_destroy_subtree_v1(next);
        return false;
      }
      buttons.push_back({close, entry.id});
    }
    if (!add(root_, next)) {
      plainroot_ui_widget_destroy_subtree_v1(next);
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
  return plainroot_ui_widget_set_visible_v1(empty_, entries.empty()) == PLAINROOT_UI_RESULT_OK;
}

}  // namespace plainroot::panel
