#include "widget_settings.hpp"

#include <plainroot/i18n/i18n.h>
#include <plainroot/render/canvas.hpp>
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

int draw_preview(plainroot_plugins_widget_v1 type, const plainroot_ui_rect_v1 &bounds,
                 const plainroot_ui_theme_v1 &theme, plainroot_render_command_list_v2 *commands) {
  using namespace plainroot::render;
  const auto color = [&](uint32_t role) {
    const auto *c = theme.colors[role];
    return Color{c[0], c[1], c[2], c[3]};
  };
  Canvas2D canvas(commands, {bounds.x, bounds.y, bounds.width, bounds.height});
  const float x = bounds.x + (bounds.width - 60) / 2;
  const float y = bounds.y + (bounds.height - 32) / 2;
  const auto ink = color(PLAINROOT_UI_COLOR_ACCENT);
  canvas.fill_rect({x, y, 60, 32}, color(PLAINROOT_UI_COLOR_SURFACE), 8);
  switch (type) {
    case PLAINROOT_PLUGINS_WIDGET_CLOCK:
      canvas.stroke_arc({x + 20, y + 6, 20, 20}, {0, 1, 2}, ink);
      canvas.stroke_line({x + 30, y + 11}, {x + 30, y + 16}, ink, 2);
      canvas.stroke_line({x + 30, y + 16}, {x + 34, y + 18}, ink, 2);
      break;
    case PLAINROOT_PLUGINS_WIDGET_WEATHER:
      canvas.stroke_arc({x + 20, y + 6, 14, 14}, {0, 1, 2}, ink);
      canvas.fill_rect({x + 20, y + 16, 22, 8}, ink, 4);
      canvas.fill_ellipse({x + 27, y + 12, 11, 11}, ink);
      break;
    case PLAINROOT_PLUGINS_WIDGET_PLAYER:
      canvas.fill_convex_polygon(std::array<Point, 3>{{{x+24, y+7}, {x+39, y+16}, {x+24, y+25}}}, ink);
      break;
    case PLAINROOT_PLUGINS_WIDGET_VISUALIZER: {
      constexpr std::array<double, 7> heights{5, 11, 18, 13, 20, 9, 5};
      for (size_t i = 0; i < heights.size(); ++i)
        canvas.fill_rect({x + 11 + i * 6.0, y + 26 - heights[i], 4, heights[i]}, ink, 1);
      break;
    }
  }
  return canvas.finish();
}

}  // namespace

struct WidgetSettings::Task {
  std::shared_ptr<Lifetime> lifetime;
  Request request;
  std::string output;
  plainroot_plugins_edit_result_v1 change = PLAINROOT_PLUGINS_EDIT_OK;
  plainroot_plugins_edit_result_v1 status = PLAINROOT_PLUGINS_EDIT_FAILED;
  int visible = 0;
  int editing = 0;
  uint32_t types = 0;
};

WidgetSettings::WidgetSettings()
    : lifetime_(std::make_shared<Lifetime>(Lifetime{this})) {}

WidgetSettings::~WidgetSettings() {
  detach();
  lifetime_->owner = nullptr;
}

plainroot_ui_widget *WidgetSettings::build(plainroot_ui_context *context,
                                           EditorStarted started, void *data,
                                           const std::string &output) {
  output_ = output;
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
          static_cast<WidgetSettings *>(data)->enqueue({checked ? Command::show : Command::hide});
      }, this);
  edit_mode_ = plainroot_ui_switch_create_v1(context, edit_name.data(), edit_name.size(), 0, 0,
      [](void *data, plainroot_ui_widget *control) {
        uint32_t checked = 0;
        if (plainroot_ui_switch_get_checked_v1(control, &checked) == PLAINROOT_UI_RESULT_OK)
          static_cast<WidgetSettings *>(data)->enqueue({checked ? Command::start_edit : Command::stop_edit});
      }, this);
  status_label_ = plainroot_ui_label_create_v1(
      context, "", 0, PLAINROOT_UI_COLOR_ON_SURFACE_VARIANT_V3, 0);
  if (!add(padding, column) || !add(column, show_widgets_) || !add(column, edit_mode_) ||
      !add(column, status_label_) || plainroot_ui_label_set_typography_v1(
          status_label_, PLAINROOT_UI_LABEL_BODY_SMALL) != PLAINROOT_UI_RESULT_OK ||
      !build_previews(context, column))
    return nullptr;
  return padding;
}

bool WidgetSettings::build_previews(plainroot_ui_context *context, plainroot_ui_widget *column) {
  auto *inset = plainroot_ui_padding_create_v1(context, 0, 8, 0, 0, 0);
  preview_list_ = plainroot_ui_box_create_v1(context, PLAINROOT_UI_AXIS_VERTICAL, 4, 0);
  const std::string_view title = _("Available widgets");
  auto *heading = plainroot_ui_label_create_v1(context, title.data(), title.size(),
                                               PLAINROOT_UI_COLOR_ON_SURFACE_V3, 0);
  const std::string_view empty = _("No widgets available");
  empty_list_ = plainroot_ui_label_create_v1(context, empty.data(), empty.size(),
                                            PLAINROOT_UI_COLOR_ON_SURFACE_VARIANT_V3, 0);
  if (!add(column, inset) || !add(inset, preview_list_) || !add(preview_list_, heading) ||
      !add(preview_list_, empty_list_) || plainroot_ui_label_set_typography_v1(
          heading, PLAINROOT_UI_LABEL_TITLE_SMALL) != PLAINROOT_UI_RESULT_OK)
    return false;
  const std::array<std::string_view, 4> names{_("Clock"), _("Weather"), _("Sound visualizer"), _("Player")};
  for (size_t i = 0; i < previews_.size(); ++i) {
    auto &item = previews_[i];
    item.row = plainroot_ui_overlay_create_v1(context, 0);
    auto *padding = plainroot_ui_padding_create_v1(context, 8, 0, 8, 0, 0);
    auto *row = plainroot_ui_box_create_v1(context, PLAINROOT_UI_AXIS_HORIZONTAL, 12, 0);
    auto *thumbnail = plainroot_ui_box_create_v1(context, PLAINROOT_UI_AXIS_VERTICAL, 0, 0);
    auto *alignment = plainroot_ui_alignment_create_v1(
        context, PLAINROOT_UI_ALIGN_START, PLAINROOT_UI_ALIGN_CENTER, 1);
    const auto name = names[i];
    auto *label = plainroot_ui_label_create_v1(context, name.data(), name.size(),
                                              PLAINROOT_UI_COLOR_ON_SURFACE_V3, 0);
    item.button = plainroot_ui_button_create_v1(context, "", 0, 0, [](void *data, plainroot_ui_widget *) {
      const auto &item = *static_cast<Preview *>(data);
      item.owner->enqueue({Command::add_widget, item.type});
    }, &item);
    if (!add(preview_list_, item.row) || !add(item.row, padding) || !add(padding, row) ||
        !add(row, thumbnail) || !add(row, alignment) || !add(alignment, label) ||
        !add(item.row, item.button) ||
        plainroot_ui_widget_set_minimum_size_v1(thumbnail, 60, 32) != PLAINROOT_UI_RESULT_OK ||
        plainroot_ui_widget_set_minimum_size_v1(item.button, 0, 56) != PLAINROOT_UI_RESULT_OK ||
        plainroot_ui_button_set_style_v1(item.button, PLAINROOT_UI_BUTTON_STYLE_TEXT) != PLAINROOT_UI_RESULT_OK ||
        plainroot_ui_widget_set_accessible_name_v1(item.button, name.data(), name.size()) != PLAINROOT_UI_RESULT_OK ||
        plainroot_ui_widget_set_render_callback_v1(thumbnail, [](void *data,
            const plainroot_ui_rect_v1 *bounds, const plainroot_ui_theme_v1 *theme,
            plainroot_render_command_list_v2 *commands) {
          return draw_preview(static_cast<Preview *>(data)->type, *bounds, *theme, commands);
        }, &item) != PLAINROOT_UI_RESULT_OK)
      return false;
  }
  return true;
}

void WidgetSettings::attach(plainroot_toolkit_window *window, plainroot_ui_widget *tabs) {
  window_ = window;
  tabs_ = tabs;
  status_.reset();
  change_failed_ = false;
  update_view();
  enqueue({Command::refresh});
  poll_source_ = g_timeout_add(750, [](void *data) -> gboolean {
    auto &settings = *static_cast<WidgetSettings *>(data);
    uint32_t active = 0;
    if (plainroot_ui_tabs_get_active_v1(settings.tabs_, &active) == PLAINROOT_UI_RESULT_OK && active == 1)
      settings.enqueue({Command::refresh});
    return G_SOURCE_CONTINUE;
  }, this);
}

void WidgetSettings::detach() {
  if (poll_source_ != 0) g_source_remove(std::exchange(poll_source_, 0));
  window_ = nullptr;
  tabs_ = nullptr;
}

void WidgetSettings::stop_editing() {
  if (changing_) queued_ = Request{Command::stop_edit};
  else enqueue({Command::stop_edit});
}

void WidgetSettings::enqueue(Request request) {
  if (syncing_) return;
  if (request.command == Command::refresh) {
    if (!busy_) start(request);
    return;
  }
  if (changing_) {
    update_view();
    return;
  }
  changing_ = true;
  change_failed_ = false;
  update_view();
  if (busy_) queued_ = request;
  else start(request);
}

void WidgetSettings::start(Request request) {
  auto task = std::make_unique<Task>(Task{lifetime_, request, output_});
  // The typed client waits for daemon replies. Keep those calls off the UI thread.
  auto *thread = g_thread_try_new("panel-widgets", [](void *data) -> gpointer {
    auto &task = *static_cast<Task *>(data);
    switch (task.request.command) {
      case Command::refresh:
        break;
      case Command::show:
      case Command::hide:
        task.change = plainroot_plugins_set_widgets_enabled_v1(task.request.command == Command::show);
        break;
      case Command::start_edit:
      case Command::stop_edit:
        task.change = plainroot_plugins_set_edit_mode_v1(task.request.command == Command::start_edit);
        break;
      case Command::add_widget:
        task.change = plainroot_plugins_add_widget_v1(task.request.type, task.output.c_str());
        break;
    }
    task.status = plainroot_plugins_get_widgets_enabled_v1(&task.visible);
    if (task.status == PLAINROOT_PLUGINS_EDIT_OK && task.visible)
      task.status = plainroot_plugins_get_edit_mode_v1(&task.editing);
    if (task.status == PLAINROOT_PLUGINS_EDIT_OK)
      (void)plainroot_plugins_get_widget_types_v1(&task.types);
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
  const bool opens_editor = task.request.command == Command::start_edit ||
      task.request.command == Command::add_widget;
  const bool updated = status_ != task.status || widgets_visible_ != visible ||
      editing_ != editing || types_ != task.types;
  types_ = task.types;
  status_ = task.status;
  widgets_visible_ = visible;
  editing_ = editing;
  if (task.request.command != Command::refresh) {
    changing_ = false;
    change_failed_ = task.change != PLAINROOT_PLUGINS_EDIT_OK ||
        (opens_editor && !editing_);
  }
  if (updated || task.request.command != Command::refresh) update_view();
  if (queued_) {
    const auto next = *std::exchange(queued_, std::nullopt);
    changing_ = true;
    start(next);
  } else if (opens_editor && !change_failed_ && window_ != nullptr) {
    editor_started_(callback_data_);
  }
}

void WidgetSettings::update_view() {
  if (window_ == nullptr) return;
  // Setting the checked value also invokes the switch callback.
  syncing_ = true;
  (void)plainroot_ui_switch_set_checked_v1(show_widgets_, widgets_visible_);
  (void)plainroot_ui_switch_set_checked_v1(edit_mode_, editing_);
  syncing_ = false;
  const bool ready = status_ == PLAINROOT_PLUGINS_EDIT_OK;
  (void)plainroot_ui_widget_set_enabled_v1(show_widgets_, ready);
  (void)plainroot_ui_widget_set_enabled_v1(edit_mode_, ready && widgets_visible_);

  (void)plainroot_ui_widget_set_visible_v1(preview_list_, ready);
  (void)plainroot_ui_widget_set_visible_v1(empty_list_, types_ == 0);
  for (const auto &item : previews_) {
    (void)plainroot_ui_widget_set_visible_v1(item.row, (types_ & item.type) != 0);
    (void)plainroot_ui_widget_set_enabled_v1(item.button, ready && !changing_);
  }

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
