#ifndef PLAINROOT_PANEL_NOTIFICATION_LIST_HPP
#define PLAINROOT_PANEL_NOTIFICATION_LIST_HPP

#include <plainroot/ui/widgets.h>

#include <span>
#include <string>

namespace plainroot::panel {

struct NotificationEntry {
  uint32_t id;
  std::string summary;
  std::string body;
  bool operator==(const NotificationEntry &) const = default;
};

class NotificationList {
 public:
  plainroot_ui_widget *build(plainroot_ui_context *context);
  bool update(std::span<const NotificationEntry> entries);

 private:
  plainroot_ui_context *context_ = nullptr;
  plainroot_ui_widget *root_ = nullptr;
  plainroot_ui_widget *empty_ = nullptr;
  plainroot_ui_widget *list_ = nullptr;
};

}  // namespace plainroot::panel

#endif
