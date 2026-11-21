#ifndef PLAINROOT_PANEL_WIDGET_SETTINGS_HPP
#define PLAINROOT_PANEL_WIDGET_SETTINGS_HPP

#include <plainroot/plugins/client.h>
#include <plainroot/toolkit/toolkit.h>

#include <memory>
#include <optional>

namespace plainroot::panel {

class WidgetSettings final {
 public:
  using EditorStarted = void (*)(void *);

  WidgetSettings();
  ~WidgetSettings();
  WidgetSettings(const WidgetSettings &) = delete;
  WidgetSettings &operator=(const WidgetSettings &) = delete;

  plainroot_ui_widget *build(plainroot_ui_context *context, EditorStarted started, void *data);
  void attach(plainroot_toolkit_window *window, plainroot_ui_widget *tabs);
  void detach();

 private:
  enum class Command { refresh, show, hide, start_edit, stop_edit };
  struct Task;
  struct Lifetime { WidgetSettings *owner; };

  void enqueue(Command command);
  void start(Command command);
  void finish(const Task &task);
  void update_view();

  std::shared_ptr<Lifetime> lifetime_;
  plainroot_toolkit_window *window_ = nullptr;
  plainroot_ui_widget *tabs_ = nullptr;
  plainroot_ui_widget *show_widgets_ = nullptr;
  plainroot_ui_widget *edit_mode_ = nullptr;
  plainroot_ui_widget *status_label_ = nullptr;
  EditorStarted editor_started_ = nullptr;
  void *callback_data_ = nullptr;
  unsigned poll_source_ = 0;
  std::optional<Command> queued_;
  std::optional<plainroot_plugins_edit_result_v1> status_;
  bool busy_ = false;
  bool syncing_ = false;
  bool changing_ = false;
  bool change_failed_ = false;
  bool widgets_visible_ = false;
  bool editing_ = false;
};

}  // namespace plainroot::panel

#endif
