#include "notification_list.hpp"
#include "status_bar_view.hpp"
#include "tray_icon_lookup.hpp"

#include <plainroot/i18n/i18n.h>
#include <plainroot/notifications/ui.h>
#include <plainroot/ui/style.h>

#include <glib.h>

#include <algorithm>
#include <array>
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

bool NotificationList::add_icon(plainroot_ui_widget *row,
                                const std::shared_ptr<const NotificationIcon> &icon,
                                std::vector<Texture> &textures) {
  if (!icon) return true;
  const auto existing = std::ranges::find(textures_, icon, &Texture::icon);
  plainroot_render_image_id texture = 0;
  if (existing != textures_.end()) {
    texture = existing->id;
  } else {
    const plainroot_toolkit_image_data_v1 pixels{sizeof(pixels), icon->width, icon->height,
        size_t(icon->width) * 4, icon->rgba.data(), icon->rgba.size()};
    if (plainroot_toolkit_window_create_image_v1(window_, &pixels, &texture, nullptr, 0) !=
        PLAINROOT_TOOLKIT_RESULT_OK)
      return true;
  }
  textures.push_back({icon, texture});
  constexpr float icon_size = 32;
  return add(row, plainroot_ui_image_create_v1(context_, texture, icon->width, icon->height,
      icon_size, icon_size, PLAINROOT_UI_IMAGE_FIT_CONTAIN, nullptr, 0, 0));
}

void NotificationList::retire_unused(std::span<const Texture> previous,
                                     std::span<const Texture> current) {
  for (const auto &texture : previous)
    if (std::ranges::find(current, texture.id, &Texture::id) == current.end())
      retired_.push_back(texture.id);
  if (cleanup_source_ == 0 && !retired_.empty()) {
    cleanup_source_ = g_timeout_add(250, [](gpointer data) -> gboolean {
      auto &list = *static_cast<NotificationList *>(data);
      std::erase_if(list.retired_, [&list](plainroot_render_image_id texture) {
        return plainroot_toolkit_window_destroy_image_v1(list.window_, texture, nullptr, 0) ==
            PLAINROOT_TOOLKIT_RESULT_OK;
      });
      if (!list.retired_.empty()) return G_SOURCE_CONTINUE;
      list.cleanup_source_ = 0;
      return G_SOURCE_REMOVE;
    }, this);
  }
}

void NotificationList::detach() {
  finish_action(nullptr);
  if (cleanup_source_ != 0) g_source_remove(std::exchange(cleanup_source_, 0));
  if (list_ != nullptr) plainroot_ui_widget_destroy_subtree_v1(std::exchange(list_, nullptr));
  buttons_.clear();
  action_buttons_.clear();
  // Toolkit releases all images when it destroys the window.
  textures_.clear();
  retired_.clear();
  window_ = nullptr;
}

void NotificationList::begin_action(const ActionButton &button) {
  finish_action(nullptr);
  try {
    action_request_.emplace(ActionRequest{button.id, button.key});
  } catch (const std::bad_alloc &) {
    return;
  }
  auto &pending = *action_request_;
  pending.request = plainroot_toolkit_window_request_activation_token_v1(window_,
      [](void *data, const char *token) {
        auto &list = *static_cast<NotificationList *>(data);
        list.action_request_->request = 0;
        list.finish_action(token);
      }, this);
  if (pending.request == 0) {
    finish_action(nullptr);
    return;
  }
  pending.timeout = g_timeout_add(250, [](gpointer data) -> gboolean {
    auto &list = *static_cast<NotificationList *>(data);
    list.action_request_->timeout = 0;
    list.finish_action(nullptr);
    return G_SOURCE_REMOVE;
  }, this);
}

void NotificationList::finish_action(const char *token) {
  if (!action_request_) return;
  const auto pending = std::move(*action_request_);
  action_request_.reset();
  if (pending.timeout != 0) g_source_remove(pending.timeout);
  if (pending.request != 0)
    plainroot_toolkit_application_cancel_activation_token_v1(application_, pending.request);
  (void)plainroot_notification_history_invoke_v1(watch_, pending.id, pending.key.c_str(), token);
}

bool NotificationList::add_actions(plainroot_ui_widget *text, const NotificationEntry &entry,
                                   std::vector<Texture> &textures,
                                   std::vector<ActionButton> &buttons) {
  if (entry.actions.empty()) return true;
  auto *group = plainroot_ui_wrap_create_v1(context_, 8, 4, 0);
  if (!add(text, group)) return false;
  for (const auto &action : entry.actions) {
    const std::string_view label = action.label.empty()
        ? std::string_view(entry.summary.empty() ? _("Notification") : entry.summary.c_str())
        : std::string_view(action.label);
    const auto clicked = [](void *data, plainroot_ui_widget *widget) {
      auto &list = *static_cast<NotificationList *>(data);
      const auto button = std::ranges::find(list.action_buttons_, widget, &ActionButton::widget);
      if (button != list.action_buttons_.end()) list.begin_action(*button);
    };
    plainroot_ui_widget *button = nullptr;
    if (entry.action_icons && action.key != "default" &&
        action.key.find_first_of("/\\:") == std::string::npos) {
      TrayItem item;
      item.icon_name = action.key;
      if (auto icon = load_tray_icon(item)) {
        const plainroot_toolkit_image_data_v1 pixels{sizeof(pixels), icon->width, icon->height,
            size_t(icon->width) * 4, icon->rgba.data(), icon->rgba.size()};
        plainroot_render_image_id id = 0;
        if (plainroot_toolkit_window_create_image_v1(window_, &pixels, &id, nullptr, 0) ==
            PLAINROOT_TOOLKIT_RESULT_OK) {
          textures.push_back({nullptr, id});
          button = plainroot_ui_icon_button_create_v1(context_, PLAINROOT_UI_ICON_ARROW_FORWARD,
              label.data(), label.size(), 0, clicked, this);
          if (plainroot_ui_icon_button_set_image_v1(button, id, icon->width, icon->height) !=
              PLAINROOT_UI_RESULT_OK) return false;
        }
      }
    }
    if (button == nullptr) {
      button = plainroot_ui_button_create_v1(context_, label.data(), label.size(), 0, clicked, this);
      if (plainroot_ui_button_set_style_v1(button, PLAINROOT_UI_BUTTON_STYLE_TEXT) !=
          PLAINROOT_UI_RESULT_OK) return false;
    }
    if (!add(group, button)) return false;
    if (entry.style != PLAINROOT_NOTIFICATION_STYLE_NORMAL) {
      const std::string_view color_class = entry.style == PLAINROOT_NOTIFICATION_STYLE_INFO
          ? "notification-info-dismiss" : "notification-danger-dismiss";
      if (plainroot_ui_widget_set_style_classes_v1(button, color_class.data(), color_class.size()) !=
          PLAINROOT_UI_RESULT_OK) return false;
    }
    buttons.push_back({button, entry.id, action.key});
  }
  return true;
}

void NotificationList::prepare_emphasis(const std::string &body) {
  constexpr uint32_t bold = PLAINROOT_NOTIFICATION_MARKUP_BOLD;
  constexpr uint32_t italic = PLAINROOT_NOTIFICATION_MARKUP_ITALIC;
  constexpr std::array styles{
      std::pair{bold, uint32_t{PLAINROOT_UI_RICH_TEXT_BOLD}},
      std::pair{italic, uint32_t{PLAINROOT_UI_RICH_TEXT_ITALIC}},
      std::pair{bold | italic, uint32_t{PLAINROOT_UI_RICH_TEXT_BOLD | PLAINROOT_UI_RICH_TEXT_ITALIC}},
  };
  constexpr uint32_t all_styles = (1u << bold) | (1u << italic) | (1u << (bold | italic));
  if (font_requests_->styles == all_styles || body.find('<') == std::string::npos) return;
  uint32_t required = 0;
  plainroot_notification_markup_visit_v2(body.data(), body.size(),
      [](void *data, const plainroot_notification_markup_span_v2 *spans, size_t count) {
        auto &required = *static_cast<uint32_t *>(data);
        for (const auto &span : std::span(spans, count))
          if (span.base.length != 0)
            required |= 1u << (span.base.style & (bold | italic));
      }, &required);

  struct Task {
    std::weak_ptr<FontRequests> requests;
    std::string language;
    uint32_t style;
    StatusBarFonts fonts{nullptr, plainroot_toolkit_font_set_destroy};
  };
  for (const auto &[markup, style] : styles) {
    const uint32_t bit = 1u << markup;
    if ((required & ~font_requests_->styles & bit) == 0) continue;
    const char *language = plainroot_i18n_language_tag_v1();
    auto task = std::make_unique<Task>(Task{font_requests_, language != nullptr ? language : "", style});
    auto *thread = g_thread_try_new("panel-fonts", [](void *data) -> gpointer {
      auto &task = *static_cast<Task *>(data);
      plainroot_toolkit_font_resolver_options_v1 options{};
      options.struct_size = sizeof(options);
      options.language = task.language.c_str();
      task.fonts.reset(plainroot_toolkit_font_set_create_for_emphasis_v1(&options, task.style));
      g_idle_add_full(G_PRIORITY_DEFAULT_IDLE, [](void *data) -> gboolean {
        const auto &task = *static_cast<Task *>(data);
        const auto requests = task.requests.lock();
        const auto count = plainroot_toolkit_font_set_face_count(task.fonts.get());
        std::array<plainroot_ui_font_face_v1, 64> faces;
        if (!requests || count == 0 || count > faces.size()) return G_SOURCE_REMOVE;
        for (size_t index = 0; index < count; ++index) {
          plainroot_toolkit_font_face_info_v1 face{};
          face.struct_size = sizeof(face);
          if (!plainroot_toolkit_font_set_face_v1(task.fonts.get(), index, &face))
            return G_SOURCE_REMOVE;
          faces[index] = {sizeof(faces[index]), face.font_data, face.font_data_size,
                          face.face_index, nullptr, 0};
        }
        auto &list = requests->list;
        if (plainroot_ui_context_set_rich_text_faces_v1(
                list.context_, task.style, faces.data(), count) == PLAINROOT_UI_RESULT_OK &&
            list.window_ != nullptr)
          (void)plainroot_toolkit_window_request_redraw(list.window_);
        return G_SOURCE_REMOVE;
      }, data, [](void *data) { delete static_cast<Task *>(data); });
      return nullptr;
    }, task.get(), nullptr);
    if (thread == nullptr) continue;
    font_requests_->styles |= bit;
    task.release();
    g_thread_unref(thread);
  }
}

plainroot_ui_widget *NotificationList::add_entry(plainroot_ui_widget *list,
                                                const NotificationEntry &entry,
                                                std::vector<Texture> &textures,
                                                std::vector<ActionButton> &actions) {
  auto *row = plainroot_ui_list_item_create_v1(context_, 0);
  const bool info = entry.style == PLAINROOT_NOTIFICATION_STYLE_INFO;
  const bool danger = entry.style == PLAINROOT_NOTIFICATION_STYLE_DANGER;
  const std::string_view summary = entry.summary.empty() ? _("Notification") : std::string_view(entry.summary);
  const uint32_t title_color = info ? uint32_t{PLAINROOT_UI_COLOR_ON_INFO_CONTAINER_V5}
      : danger ? uint32_t{PLAINROOT_UI_COLOR_ON_ERROR_CONTAINER_V3} : uint32_t{PLAINROOT_UI_COLOR_ON_SURFACE_V3};
  const uint32_t secondary = info || danger ? title_color : uint32_t{PLAINROOT_UI_COLOR_ON_SURFACE_VARIANT_V3};
  auto *text = plainroot_ui_box_create_v1(context_, PLAINROOT_UI_AXIS_VERTICAL, 4, 1);
  auto *title = plainroot_ui_label_create_v1(context_, summary.data(), summary.size(),
      title_color, 0);
  if (!add(list, row) || !add_icon(row, entry.icon, textures) ||
      !add(row, text) || !add(text, title) ||
      plainroot_ui_label_set_typography_v1(title, PLAINROOT_UI_LABEL_TITLE_SMALL) != PLAINROOT_UI_RESULT_OK)
    return nullptr;

  const bool has_application = !entry.application.empty() && entry.application != summary;
  if (has_application) {
    auto *label = plainroot_ui_label_create_v1(context_, entry.application.data(),
        entry.application.size(), secondary, 0);
    if (!add(text, label) || plainroot_ui_label_set_typography_v1(label,
            PLAINROOT_UI_LABEL_LABEL_SMALL) != PLAINROOT_UI_RESULT_OK)
      return nullptr;
  }

  if (entry.timestamp) {
    const std::unique_ptr<GDateTime, decltype(&g_date_time_unref)> date(
        g_date_time_new_from_unix_local(entry.timestamp), g_date_time_unref);
    const std::unique_ptr<gchar, decltype(&g_free)> formatted(
        date ? g_date_time_format(date.get(), "%x %X") : nullptr, g_free);
    if (formatted) {
      const std::string_view timestamp = formatted.get();
      auto *label = plainroot_ui_label_create_v1(context_, timestamp.data(), timestamp.size(), secondary, 0);
      if (!add(text, label) || plainroot_ui_label_set_typography_v1(label,
              PLAINROOT_UI_LABEL_LABEL_SMALL) != PLAINROOT_UI_RESULT_OK)
        return nullptr;
    }
  }

  bool has_body = false;
  if (!entry.body.empty()) {
    const std::unique_ptr<plainroot_notification_body, decltype(&plainroot_notification_body_destroy)>
        body(plainroot_notification_body_create_v1(entry.body.data(), entry.body.size()),
             plainroot_notification_body_destroy);
    if (!body) return nullptr;
    has_body = plainroot_notification_body_has_content_v1(body.get()) != 0;
    if (has_body) {
      auto *widget = plainroot_ui_rich_text_create_v1(context_, 0, 0);
      struct Upload {
        plainroot_toolkit_window *window;
        std::vector<Texture> *textures;
      } upload{window_, &textures};
      plainroot_notification_body_view_v1 options{};
      options.struct_size = sizeof(options);
      options.text_color = secondary;
      options.link_color = info || danger ? title_color : uint32_t{PLAINROOT_UI_COLOR_PRIMARY_V3};
      options.link_activated = [](void *, const char *uri, uint32_t length) {
        if (plainroot_notification_body_open_link_v1(uri, length) != PLAINROOT_NOTIFICATIONS_OK)
          g_warning("Could not open notification link");
      };
      options.upload = [](void *data, size_t, const plainroot_toolkit_image_data_v1 *pixels) {
        auto &upload = *static_cast<Upload *>(data);
        plainroot_render_image_id image = 0;
        if (plainroot_toolkit_window_create_image_v1(upload.window, pixels, &image, nullptr, 0) ==
            PLAINROOT_TOOLKIT_RESULT_OK)
          upload.textures->push_back({nullptr, image});
        return image;
      };
      options.upload_data = &upload;
      if (!add(text, widget) || plainroot_notification_body_append_v1(body.get(), widget, &options) !=
              PLAINROOT_UI_RESULT_OK)
        return nullptr;
      prepare_emphasis(entry.body);
    }
  }
  if (!add_actions(text, entry, textures, actions)) return nullptr;
  const auto variant = has_body || !entry.actions.empty() ? PLAINROOT_UI_LIST_ITEM_THREE_LINE
      : has_application ? PLAINROOT_UI_LIST_ITEM_TWO_LINE : PLAINROOT_UI_LIST_ITEM_ONE_LINE;
  if (plainroot_ui_list_item_set_variant_v1(row, variant) !=
      PLAINROOT_UI_RESULT_OK)
    return nullptr;

  const std::string_view dismiss = _("Dismiss notification");
  auto *close = plainroot_ui_icon_button_create_v1(context_, PLAINROOT_UI_ICON_CLOSE,
      dismiss.data(), dismiss.size(), 0, [](void *data, plainroot_ui_widget *widget) {
        auto &list = *static_cast<NotificationList *>(data);
        const auto button = std::ranges::find(list.buttons_, widget, &DismissButton::widget);
        if (button != list.buttons_.end())
          (void)plainroot_notification_history_dismiss_v1(list.watch_, button->id);
      }, this);
  if (!add(row, close) ||
      plainroot_ui_widget_set_minimum_size_v1(close, 48, 48) != PLAINROOT_UI_RESULT_OK ||
      plainroot_ui_widget_set_accessible_description_v1(
          close, summary.data(), summary.size()) != PLAINROOT_UI_RESULT_OK)
    return nullptr;
  if (info || danger) {
    const auto surface = info ? uint32_t{PLAINROOT_UI_COLOR_INFO_CONTAINER_V5} : uint32_t{PLAINROOT_UI_COLOR_ERROR_CONTAINER_V3};
    const std::string_view style = info ? "notification-info-dismiss" : "notification-danger-dismiss";
    if (plainroot_ui_widget_set_surface_color_role_v1(row, surface) != PLAINROOT_UI_RESULT_OK ||
        plainroot_ui_widget_set_style_classes_v1(close, style.data(), style.size()) != PLAINROOT_UI_RESULT_OK)
      return nullptr;
  }
  return close;
}

plainroot_ui_widget *NotificationList::build(plainroot_ui_context *context) {
  font_requests_ = std::make_shared<FontRequests>(FontRequests{*this});
  context_ = context;
  list_ = nullptr;
  buttons_.clear();
  root_ = plainroot_ui_box_create_v1(context, PLAINROOT_UI_AXIS_VERTICAL, 0, 0);
  empty_ = plainroot_ui_alignment_create_v1(context,
      PLAINROOT_UI_ALIGN_CENTER, PLAINROOT_UI_ALIGN_CENTER, 0);
  const std::string_view caption = _("No notifications");
  auto *label = plainroot_ui_label_create_v1(context, caption.data(), caption.size(),
                                            PLAINROOT_UI_COLOR_ON_SURFACE_VARIANT_V3, 0);
  auto *tools = plainroot_ui_wrap_create_v1(context, 8, 8, 0);
  const std::string_view filter_name = _("Filter notifications");
  auto *filter = plainroot_ui_dropdown_create_v1(context, filter_name.data(), filter_name.size(), 0,
      [](void *data, plainroot_ui_widget *widget) {
        auto &list = *static_cast<NotificationList *>(data);
        int32_t selected = 0;
        uint32_t has_value = 0;
        if (plainroot_ui_dropdown_get_value_v1(widget, &selected, &has_value) !=
                PLAINROOT_UI_RESULT_OK || !has_value) return;
        list.filter_ = selected;
        if (list.update(list.entries_)) plainroot_toolkit_window_request_redraw(list.window_);
      }, this);
  const std::array<std::string_view, 4> filters{_("All"), _("System"), _("Apps"), _("Unread")};
  for (size_t i = 0; i < filters.size(); ++i)
    if (!add(filter, plainroot_ui_list_box_option_create_v1(
            context, filters[i].data(), filters[i].size(), i, 0))) return nullptr;
  const std::string_view clear = _("Clear noncritical notifications");
  const std::string_view read = _("Mark all read");
  clear_ = plainroot_ui_button_create_v1(context, clear.data(), clear.size(), 0,
      [](void *data, plainroot_ui_widget *) {
        auto &list = *static_cast<NotificationList *>(data);
        (void)plainroot_notification_history_clear_v1(list.watch_);
      }, this);
  mark_read_ = plainroot_ui_button_create_v1(context, read.data(), read.size(), 0,
      [](void *data, plainroot_ui_widget *) {
        auto &list = *static_cast<NotificationList *>(data);
        (void)plainroot_notification_history_mark_read_v1(list.watch_);
      }, this);
  for (auto *control : {filter, mark_read_, clear_}) {
    if (!add(tools, control) ||
        plainroot_ui_widget_set_minimum_size_v1(control, 0, 48) != PLAINROOT_UI_RESULT_OK)
      return nullptr;
  }
  (void)plainroot_ui_dropdown_set_value_v1(filter, filter_);
  return add(root_, tools) && add(root_, empty_) && add(empty_, label) &&
      plainroot_ui_widget_set_visible_v1(clear_, false) == PLAINROOT_UI_RESULT_OK &&
      plainroot_ui_widget_set_visible_v1(mark_read_, false) == PLAINROOT_UI_RESULT_OK &&
      plainroot_ui_widget_set_minimum_size_v1(empty_, 0, 128) == PLAINROOT_UI_RESULT_OK
      ? root_ : nullptr;
}

bool NotificationList::update(std::span<const NotificationEntry> entries,
                              plainroot_ui_widget **next_focus) {
  if (window_ == nullptr) return false;
  const bool can_clear = std::ranges::any_of(entries, [](const auto &entry) {
    return entry.urgency != PLAINROOT_NOTIFICATION_CRITICAL;
  });
  (void)plainroot_ui_widget_set_visible_v1(clear_, can_clear);
  (void)plainroot_ui_widget_set_visible_v1(mark_read_, std::ranges::any_of(entries, &NotificationEntry::unread));
  const auto match = [this](const auto &entry) {
    const bool system = entry.desktop_entry.empty() &&
        (entry.category.starts_with("device.") || entry.category.starts_with("network.") ||
         entry.category.starts_with("system.") || entry.application.empty());
    switch (filter_) {
      case 1: return system;
      case 2: return !system;
      case 3: return entry.unread;
      default: return true;
    }
  };
  std::vector<DismissButton> buttons;
  std::vector<ActionButton> actions;
  std::vector<Texture> textures;
  buttons.reserve(entries.size());
  size_t action_count = 0;
  for (const auto &entry : entries) action_count += entry.actions.size();
  actions.reserve(action_count);
  const auto texture_limit = action_count +
      entries.size() * (1 + PLAINROOT_NOTIFICATION_BODY_IMAGE_LIMIT_V1);
  textures.reserve(texture_limit);
  retired_.reserve(retired_.size() + std::max(texture_limit, textures_.size()));
  plainroot_ui_widget *next = nullptr;
  if (std::ranges::any_of(entries, match)) {
    next = plainroot_ui_list_create_v1(context_, 0);
    if (next == nullptr) return false;
    for (const auto &entry : entries) {
      if (!match(entry)) continue;
      auto *close = add_entry(next, entry, textures, actions);
      if (close == nullptr) {
        plainroot_ui_widget_destroy_subtree_v1(next);
        retire_unused(textures, textures_);
        return false;
      }
      buttons.push_back({close, entry.id});
    }
    if (!add(root_, next)) {
      plainroot_ui_widget_destroy_subtree_v1(next);
      retire_unused(textures, textures_);
      return false;
    }
  }
  if (next_focus != nullptr) {
    const auto *pending_focus = std::exchange(*next_focus, nullptr);
    if (!buttons.empty()) {
      const auto focused = std::ranges::find_if(buttons_, [pending_focus](const DismissButton &button) {
        if (button.widget == pending_focus) return true;
        plainroot_ui_accessibility_info_v1 info{};
        info.struct_size = sizeof(info);
        return plainroot_ui_widget_accessibility_v1(button.widget, &info) == PLAINROOT_UI_RESULT_OK &&
            (info.state & PLAINROOT_UI_WIDGET_STATE_FOCUSED) != 0;
      });
      if (focused != buttons_.end()) {
        const auto match = std::ranges::find(buttons, focused->id, &DismissButton::id);
        const auto index = std::min(static_cast<size_t>(focused - buttons_.begin()), buttons.size() - 1);
        *next_focus = match != buttons.end() ? match->widget : buttons[index].widget;
      }
    }
  }
  if (list_ != nullptr) plainroot_ui_widget_destroy_subtree_v1(list_);
  list_ = next;
  buttons_ = std::move(buttons);
  action_buttons_ = std::move(actions);
  retire_unused(textures_, textures);
  textures_ = std::move(textures);
  return plainroot_ui_widget_set_visible_v1(empty_, buttons_.empty()) == PLAINROOT_UI_RESULT_OK;
}

}  // namespace plainroot::panel
