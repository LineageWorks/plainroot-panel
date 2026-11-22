#ifndef PLAINROOT_PANEL_NOTIFICATION_LIST_HPP
#define PLAINROOT_PANEL_NOTIFICATION_LIST_HPP

#include <plainroot/notifications/client.h>
#include <plainroot/ui/widgets.h>

#include <span>
#include <string>
#include <vector>

namespace plainroot::panel {

struct NotificationEntry {
  uint32_t id;
  std::string summary;
  std::string body;
  plainroot_notification_urgency_v1 urgency;
  bool operator==(const NotificationEntry &) const = default;
};

class NotificationList {
 public:
  explicit NotificationList(plainroot_notification_history_watch *watch) : watch_(watch) {}
  plainroot_ui_widget *build(plainroot_ui_context *context);
  bool update(std::span<const NotificationEntry> entries, plainroot_ui_widget **next_focus = nullptr);

 private:
  struct DismissButton {
    plainroot_ui_widget *widget;
    uint32_t id;
  };

  plainroot_ui_widget *add_entry(plainroot_ui_widget *list, const NotificationEntry &entry);
  plainroot_notification_history_watch *watch_;
  std::vector<DismissButton> buttons_;
  plainroot_ui_context *context_ = nullptr;
  plainroot_ui_widget *root_ = nullptr;
  plainroot_ui_widget *empty_ = nullptr;
  plainroot_ui_widget *list_ = nullptr;
};

}  // namespace plainroot::panel

#endif
