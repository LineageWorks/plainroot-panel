#ifndef PLAINROOT_PANEL_NOTIFICATION_LIST_HPP
#define PLAINROOT_PANEL_NOTIFICATION_LIST_HPP

#include <plainroot/notifications/client.h>
#include <plainroot/toolkit/toolkit.h>
#include <plainroot/ui/widgets.h>

#include <memory>
#include <span>
#include <string>
#include <vector>

namespace plainroot::panel {

struct NotificationIcon {
  uint32_t width, height;
  std::vector<uint8_t> rgba;
};

struct NotificationEntry {
  uint32_t id;
  std::string summary;
  std::string body;
  plainroot_notification_urgency_v1 urgency;
  std::shared_ptr<const NotificationIcon> icon;
  std::string application;
  bool operator==(const NotificationEntry &) const = default;
};

class NotificationList {
 public:
  explicit NotificationList(plainroot_notification_history_watch *watch) : watch_(watch) {}
  plainroot_ui_widget *build(plainroot_ui_context *context);
  void attach(plainroot_toolkit_window *window) { window_ = window; }
  void detach();
  bool update(std::span<const NotificationEntry> entries, plainroot_ui_widget **next_focus = nullptr);

 private:
  struct DismissButton {
    plainroot_ui_widget *widget;
    uint32_t id;
  };
  struct Texture {
    std::shared_ptr<const NotificationIcon> icon;
    plainroot_render_image_id id;
  };

  plainroot_ui_widget *add_entry(plainroot_ui_widget *list, const NotificationEntry &entry,
                                std::vector<Texture> &textures);
  bool add_icon(plainroot_ui_widget *row, const std::shared_ptr<const NotificationIcon> &icon,
                std::vector<Texture> &textures);
  void retire_unused(std::span<const Texture> previous, std::span<const Texture> current);
  plainroot_notification_history_watch *watch_;
  plainroot_toolkit_window *window_ = nullptr;
  std::vector<DismissButton> buttons_;
  std::vector<Texture> textures_;
  std::vector<plainroot_render_image_id> retired_;
  unsigned cleanup_source_ = 0;
  plainroot_ui_context *context_ = nullptr;
  plainroot_ui_widget *root_ = nullptr;
  plainroot_ui_widget *empty_ = nullptr;
  plainroot_ui_widget *list_ = nullptr;
};

}  // namespace plainroot::panel

#endif
