#include "notification_list.hpp"

#include <plainroot/i18n/i18n.h>
#include <plainroot/ui/content.h>

#include <string_view>

namespace plainroot::panel {
namespace {

const char *_(const char *message) {
  return plainroot_i18n_gettext_v1("plainroot-panel", message);
}

bool add(plainroot_ui_widget *parent, plainroot_ui_widget *child) {
  return plainroot_ui_widget_add_child_v1(parent, child) == PLAINROOT_UI_RESULT_OK;
}

bool add_entry(plainroot_ui_context *context, plainroot_ui_widget *list,
               const NotificationEntry &entry) {
  auto *row = plainroot_ui_list_item_create_v1(context, 0);
  const bool has_body = !entry.body.empty();
  const auto variant = has_body ? PLAINROOT_UI_LIST_ITEM_TWO_LINE : PLAINROOT_UI_LIST_ITEM_ONE_LINE;
  const std::string_view summary = entry.summary.empty() ? _("Notification") : std::string_view(entry.summary);
  auto *text = plainroot_ui_box_create_v1(context, PLAINROOT_UI_AXIS_VERTICAL, 4, 1);
  auto *title = plainroot_ui_label_create_v1(context, summary.data(), summary.size(),
                                             PLAINROOT_UI_COLOR_ON_SURFACE_V3, 0);
  if (!add(list, row) || !add(row, text) || !add(text, title) ||
      plainroot_ui_list_item_set_variant_v1(row, variant) != PLAINROOT_UI_RESULT_OK ||
      plainroot_ui_label_set_typography_v1(title, PLAINROOT_UI_LABEL_TITLE_SMALL) != PLAINROOT_UI_RESULT_OK)
    return false;
  if (!has_body) return true;

  auto *body = plainroot_ui_rich_text_create_v1(context, 0, 0);
  return add(text, body) && plainroot_ui_rich_text_append_v1(body, entry.body.data(),
      entry.body.size(), PLAINROOT_UI_COLOR_ON_SURFACE_VARIANT_V3, 0, nullptr, 0,
      nullptr, nullptr) == PLAINROOT_UI_RESULT_OK;
}

}  // namespace

plainroot_ui_widget *NotificationList::build(plainroot_ui_context *context) {
  context_ = context;
  list_ = nullptr;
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

bool NotificationList::update(std::span<const NotificationEntry> entries) {
  plainroot_ui_widget *next = nullptr;
  if (!entries.empty()) {
    next = plainroot_ui_list_create_v1(context_, 0);
    if (next == nullptr) return false;
    for (const auto &entry : entries) {
      if (!add_entry(context_, next, entry)) {
        plainroot_ui_widget_destroy_subtree_v1(next);
        return false;
      }
    }
    if (!add(root_, next)) {
      plainroot_ui_widget_destroy_subtree_v1(next);
      return false;
    }
  }
  if (list_ != nullptr) plainroot_ui_widget_destroy_subtree_v1(list_);
  list_ = next;
  return plainroot_ui_widget_set_visible_v1(empty_, entries.empty()) == PLAINROOT_UI_RESULT_OK;
}

}  // namespace plainroot::panel
