#ifndef PLAINROOT_PANEL_NOTIFICATION_LIST_HPP
#define PLAINROOT_PANEL_NOTIFICATION_LIST_HPP

#include <plainroot/notifications/client.h>
#include <plainroot/toolkit/toolkit.h>
#include <plainroot/ui/widgets.h>

#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace plainroot::panel {

struct NotificationIcon {
  uint32_t width, height;
  std::vector<uint8_t> rgba;
};

struct NotificationAction {
  std::string key;
  std::string label;
  bool operator==(const NotificationAction &) const = default;
};

struct NotificationEntry {
  uint32_t id;
  std::string summary;
  std::string body;
  plainroot_notification_urgency_v1 urgency;
  std::shared_ptr<const NotificationIcon> icon;
  std::string application;
  std::vector<NotificationAction> actions;
  bool action_icons;
  uint64_t timestamp;
  plainroot_notification_style_v1 style;
  bool unread;
  std::string category;
  std::string desktop_entry;
  bool operator==(const NotificationEntry &) const = default;
};

class NotificationList {
 public:
  NotificationList(plainroot_toolkit_application *app, plainroot_notification_history_watch *watch,
                   const std::vector<NotificationEntry> &entries)
      : application_(app), watch_(watch), entries_(entries) {}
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
  struct ActionButton {
    plainroot_ui_widget *widget;
    uint32_t id;
    std::string key;
  };
  struct ActionRequest {
    uint32_t id;
    std::string key;
    uint64_t request = 0;
    unsigned timeout = 0;
  };

  plainroot_ui_widget *add_entry(plainroot_ui_widget *list, const NotificationEntry &entry,
                                std::vector<Texture> &textures, std::vector<ActionButton> &actions);
  bool add_actions(plainroot_ui_widget *text, const NotificationEntry &entry,
                   std::vector<Texture> &textures, std::vector<ActionButton> &actions);
  void begin_action(const ActionButton &button);
  void finish_action(const char *token);
  bool add_icon(plainroot_ui_widget *row, const std::shared_ptr<const NotificationIcon> &icon,
                std::vector<Texture> &textures);
  void prepare_emphasis(const std::string &body);
  void retire_unused(std::span<const Texture> previous, std::span<const Texture> current);
  struct FontRequests {
    NotificationList &list;
    uint32_t styles = 0;
  };
  std::shared_ptr<FontRequests> font_requests_;
  plainroot_toolkit_application *application_;
  plainroot_notification_history_watch *watch_;
  const std::vector<NotificationEntry> &entries_;
  plainroot_toolkit_window *window_ = nullptr;
  std::vector<DismissButton> buttons_;
  std::vector<ActionButton> action_buttons_;
  std::optional<ActionRequest> action_request_;
  std::vector<Texture> textures_;
  std::vector<plainroot_render_image_id> retired_;
  unsigned cleanup_source_ = 0;
  plainroot_ui_context *context_ = nullptr;
  plainroot_ui_widget *root_ = nullptr;
  plainroot_ui_widget *empty_ = nullptr;
  plainroot_ui_widget *clear_ = nullptr;
  plainroot_ui_widget *mark_read_ = nullptr;
  int32_t filter_ = 0;
  plainroot_ui_widget *list_ = nullptr;
};

}  // namespace plainroot::panel

#endif
