#ifndef PLAINROOT_PANEL_TRAY_STRIP_HPP
#define PLAINROOT_PANEL_TRAY_STRIP_HPP

#include "status_notifier_host.hpp"
#include "panel_popup.hpp"

#include <plainroot/toolkit/toolkit.h>

namespace plainroot::panel {

class TrayStrip final {
 public:
  using RunAction = void (*)(void *, std::function<void()>);

  ~TrayStrip();
  void set_window(plainroot_toolkit_window *window,
                  plainroot_ui_context *context, plainroot_ui_widget *group,
                  PanelPopup *popup, StatusNotifierHost *host,
                  RunAction run_action, void *action_data);
  void set_position(int32_t x, int32_t y);
  void ready();
  void update(const std::vector<TrayItem> &items);
  void resize(uint32_t width);

 private:
  struct Control {
    TrayStrip *strip;
    TrayItem item;
    plainroot_ui_widget *widget = nullptr;
    plainroot_render_image_id texture = 0;
  };

  void refresh();
  void show_overflow(plainroot_ui_widget *anchor);
  void activate(const std::string &address, plainroot_ui_widget *anchor,
                bool context_menu = false);
  void show_app_menu(const TrayItem &item, plainroot_ui_widget *anchor,
                     int32_t x, int32_t y);
  void show_menu_items(bool valid, std::vector<TrayMenuItem> items);
  void run(std::function<void()> action);
  static uint32_t on_context_menu(void *data, plainroot_toolkit_window *,
                                  uint32_t keyboard, float x, float y);
  void update_icon(Control &control, const TrayItem &item);
  void retire(plainroot_render_image_id texture);
  void collect_retired_images();

  std::map<std::string, std::unique_ptr<Control>> controls_;
  std::vector<plainroot_render_image_id> retired_;
  std::vector<TrayItem> items_;
  std::vector<plainroot_ui_widget *> ordered_;
  plainroot_ui_widget *more_ = nullptr;
  size_t visible_count_ = 0;
  uint32_t width_ = 0;
  plainroot_toolkit_window *window_ = nullptr;
  plainroot_ui_context *context_ = nullptr;
  plainroot_ui_widget *group_ = nullptr;
  PanelPopup *popup_ = nullptr;
  StatusNotifierHost *host_ = nullptr;
  RunAction run_action_ = nullptr;
  void *action_data_ = nullptr;
  TrayMenu menu_;
  std::string menu_address_;
  std::vector<int32_t> menu_parents_;
  bool navigating_ = false;
  int32_t x_ = 0;
  int32_t y_ = 0;
  unsigned retire_source_ = 0;
  bool ready_ = false;
};

}  // namespace plainroot::panel

#endif
