#ifndef PLAINROOT_PANEL_WIDGET_SETTINGS_HPP
#define PLAINROOT_PANEL_WIDGET_SETTINGS_HPP

#include <plainroot/plugins/client.h>
#include <plainroot/toolkit/toolkit.h>

#include <array>
#include <memory>
#include <optional>
#include <string>

namespace plainroot::panel {

class WidgetSettings final {
 public:
  using EditorStarted = void (*)(void *);

  WidgetSettings();
  ~WidgetSettings();
  WidgetSettings(const WidgetSettings &) = delete;
  WidgetSettings &operator=(const WidgetSettings &) = delete;

  plainroot_ui_widget *build(plainroot_ui_context *context, EditorStarted started, void *data,
                            const std::string &output);
  void attach(plainroot_toolkit_window *window, plainroot_ui_widget *tabs);
  void detach();
  void stop_editing();

 private:
  enum class Command { refresh, show, hide, start_edit, stop_edit, add_widget };
  struct Request {
    Command command;
    plainroot_plugins_widget_v1 type{};
  };
  struct Preview {
    WidgetSettings *owner;
    plainroot_plugins_widget_v1 type;
    plainroot_ui_widget *row = nullptr;
    plainroot_ui_widget *button = nullptr;
  };
  struct Task;
  struct Lifetime { WidgetSettings *owner; };

  bool build_previews(plainroot_ui_context *context, plainroot_ui_widget *column);
  void enqueue(Request request);
  void start(Request request);
  void finish(const Task &task);
  void update_view();

  std::shared_ptr<Lifetime> lifetime_;
  plainroot_toolkit_window *window_ = nullptr;
  plainroot_ui_widget *tabs_ = nullptr;
  plainroot_ui_widget *show_widgets_ = nullptr;
  plainroot_ui_widget *edit_mode_ = nullptr;
  plainroot_ui_widget *status_label_ = nullptr;
  plainroot_ui_widget *preview_list_ = nullptr;
  plainroot_ui_widget *empty_list_ = nullptr;
  std::array<Preview, 4> previews_{{
      {this, PLAINROOT_PLUGINS_WIDGET_CLOCK}, {this, PLAINROOT_PLUGINS_WIDGET_WEATHER},
      {this, PLAINROOT_PLUGINS_WIDGET_VISUALIZER}, {this, PLAINROOT_PLUGINS_WIDGET_PLAYER}}};
  std::string output_;
  EditorStarted editor_started_ = nullptr;
  void *callback_data_ = nullptr;
  unsigned poll_source_ = 0;
  std::optional<Request> queued_;
  std::optional<plainroot_plugins_edit_result_v1> status_;
  bool busy_ = false;
  bool syncing_ = false;
  bool changing_ = false;
  bool change_failed_ = false;
  bool widgets_visible_ = false;
  bool editing_ = false;
  uint32_t types_ = 0;
};

}  // namespace plainroot::panel

#endif
