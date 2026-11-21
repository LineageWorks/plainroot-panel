#include "widget_settings.hpp"

#include <plainroot/i18n/i18n.h>
#include <plainroot/ui/style.h>

#include <glib.h>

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

struct WidgetSettings::Task {
  std::shared_ptr<Lifetime> lifetime;
  Command command;
  plainroot_plugins_edit_result_v1 change = PLAINROOT_PLUGINS_EDIT_OK;
  plainroot_plugins_edit_result_v1 status = PLAINROOT_PLUGINS_EDIT_FAILED;
  int visible = 0;
  int editing = 0;
};

WidgetSettings::WidgetSettings()
    : lifetime_(std::make_shared<Lifetime>(Lifetime{this})) {}

WidgetSettings::~WidgetSettings() {
  detach();
  lifetime_->owner = nullptr;
}

plainroot_ui_widget *WidgetSettings::build(plainroot_ui_context *context,
                                           EditorStarted started, void *data) {
  editor_started_ = started;
  callback_data_ = data;
  auto *padding = plainroot_ui_padding_create_v1(context, 12, 8, 12, 8, 0);
  auto *column = plainroot_ui_box_create_v1(context, PLAINROOT_UI_AXIS_VERTICAL, 0, 0);
  const std::string_view widgets_name = _("Desktop widgets");
  const std::string_view edit_name = _("Edit mode");
  show_widgets_ = plainroot_ui_switch_create_v1(context, widgets_name.data(), widgets_name.size(), 0, 0,
      [](void *data, plainroot_ui_widget *control) {
        uint32_t checked = 0;
        if (plainroot_ui_switch_get_checked_v1(control, &checked) == PLAINROOT_UI_RESULT_OK)
          static_cast<WidgetSettings *>(data)->enqueue(checked ? Command::show : Command::hide);
      }, this);
  edit_mode_ = plainroot_ui_switch_create_v1(context, edit_name.data(), edit_name.size(), 0, 0,
      [](void *data, plainroot_ui_widget *control) {
        uint32_t checked = 0;
        if (plainroot_ui_switch_get_checked_v1(control, &checked) == PLAINROOT_UI_RESULT_OK)
          static_cast<WidgetSettings *>(data)->enqueue(checked ? Command::start_edit : Command::stop_edit);
      }, this);
  status_label_ = plainroot_ui_label_create_v1(
      context, "", 0, PLAINROOT_UI_COLOR_ON_SURFACE_VARIANT_V3, 0);
  if (!add(padding, column) || !add(column, show_widgets_) || !add(column, edit_mode_) ||
      !add(column, status_label_) || plainroot_ui_label_set_typography_v1(
          status_label_, PLAINROOT_UI_LABEL_BODY_SMALL) != PLAINROOT_UI_RESULT_OK)
    return nullptr;
  update_view();
  return padding;
}

void WidgetSettings::attach(plainroot_toolkit_window *window, plainroot_ui_widget *tabs) {
  window_ = window;
  tabs_ = tabs;
  status_.reset();
  change_failed_ = false;
  update_view();
  enqueue(Command::refresh);
  poll_source_ = g_timeout_add(750, [](void *data) -> gboolean {
    auto &settings = *static_cast<WidgetSettings *>(data);
    uint32_t active = 0;
    if (plainroot_ui_tabs_get_active_v1(settings.tabs_, &active) == PLAINROOT_UI_RESULT_OK && active == 1)
      settings.enqueue(Command::refresh);
    return G_SOURCE_CONTINUE;
  }, this);
}

void WidgetSettings::detach() {
  if (poll_source_ != 0) g_source_remove(std::exchange(poll_source_, 0));
  window_ = nullptr;
  tabs_ = nullptr;
}

void WidgetSettings::enqueue(Command command) {
  if (syncing_) return;
  if (command == Command::refresh) {
    if (!busy_) start(command);
    return;
  }
  if (changing_) {
    update_view();
    return;
  }
  changing_ = true;
  change_failed_ = false;
  update_view();
  if (busy_) queued_ = command;
  else start(command);
}

void WidgetSettings::start(Command command) {
  auto task = std::make_unique<Task>(Task{lifetime_, command});
  // The typed client waits for daemon replies. Keep those calls off the UI thread.
  auto *thread = g_thread_try_new("panel-widgets", [](void *data) -> gpointer {
    auto &task = *static_cast<Task *>(data);
    switch (task.command) {
      case Command::refresh:
        break;
      case Command::show:
      case Command::hide:
        task.change = plainroot_plugins_set_widgets_enabled_v1(task.command == Command::show);
        break;
      case Command::start_edit:
      case Command::stop_edit:
        task.change = plainroot_plugins_set_edit_mode_v1(task.command == Command::start_edit);
        break;
    }
    task.status = plainroot_plugins_get_widgets_enabled_v1(&task.visible);
    if (task.status == PLAINROOT_PLUGINS_EDIT_OK && task.visible)
      task.status = plainroot_plugins_get_edit_mode_v1(&task.editing);
    g_idle_add_full(G_PRIORITY_DEFAULT, [](void *data) -> gboolean {
      const auto &task = *static_cast<Task *>(data);
      if (task.lifetime->owner != nullptr) task.lifetime->owner->finish(task);
      return G_SOURCE_REMOVE;
    }, &task, [](void *data) { delete static_cast<Task *>(data); });
    return nullptr;
  }, task.get(), nullptr);
  if (thread == nullptr) {
    finish(*task);
    return;
  }
  busy_ = true;
  task.release();
  g_thread_unref(thread);
}

void WidgetSettings::finish(const Task &task) {
  busy_ = false;
  const bool visible = task.visible != 0;
  const bool editing = visible && task.editing != 0;
  const bool updated = status_ != task.status || widgets_visible_ != visible || editing_ != editing;
  status_ = task.status;
  widgets_visible_ = visible;
  editing_ = editing;
  if (task.command != Command::refresh) {
    changing_ = false;
    change_failed_ = task.change != PLAINROOT_PLUGINS_EDIT_OK ||
        (task.command == Command::start_edit && !editing_);
  }
  if (updated || task.command != Command::refresh) update_view();
  if (queued_) {
    const auto next = *std::exchange(queued_, std::nullopt);
    start(next);
  } else if (task.command == Command::start_edit && !change_failed_) {
    editor_started_(callback_data_);
  }
}

void WidgetSettings::update_view() {
  // Setting the checked value also invokes the switch callback.
  syncing_ = true;
  (void)plainroot_ui_switch_set_checked_v1(show_widgets_, widgets_visible_);
  (void)plainroot_ui_switch_set_checked_v1(edit_mode_, editing_);
  syncing_ = false;
  const bool ready = status_ == PLAINROOT_PLUGINS_EDIT_OK;
  (void)plainroot_ui_widget_set_enabled_v1(show_widgets_, ready);
  (void)plainroot_ui_widget_set_enabled_v1(edit_mode_, ready && widgets_visible_);

  std::string_view message;
  if (changing_) message = _("Updating widget settings…");
  else if (!status_) message = _("Loading widget settings…");
  else if (status_ == PLAINROOT_PLUGINS_EDIT_UNAVAILABLE) message = _("Widget service unavailable");
  else if (!ready || change_failed_) message = _("Could not update widget settings");
  (void)plainroot_ui_widget_set_text_v1(status_label_, message.data(), message.size());
  (void)plainroot_ui_widget_set_visible_v1(status_label_, !message.empty());
  if (window_ != nullptr) (void)plainroot_toolkit_window_request_redraw(window_);
}

}  // namespace plainroot::panel
