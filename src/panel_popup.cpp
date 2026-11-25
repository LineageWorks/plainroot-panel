#include "panel_popup.hpp"
#include "status_bar_view.hpp"

#include <plainroot/i18n/i18n.h>
#include <plainroot/ui/style.h>
#include <glib.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

namespace plainroot::panel {

PanelPopup::PanelPopup(plainroot_toolkit_application *application)
    : application_(application),
      rtl_(plainroot_i18n_get_layout_direction_for_tag_v1(
               plainroot_i18n_language_tag_v1()) == PLAINROOT_I18N_LAYOUT_DIRECTION_RTL) {}

PanelPopup::~PanelPopup() {
  close();
  if (context_ != nullptr) {
    plainroot_toolkit_application_unfollow_active_theme_v1(application_, context_);
    plainroot_ui_context_destroy(context_);
  }
}

bool panel_popup_position(plainroot_toolkit_window *window, const plainroot_ui_widget *widget,
                          uint32_t width, uint32_t height, bool align_right,
                          plainroot_toolkit_layer_popup_position_v1 &position) {
  plainroot_ui_rect_v1 anchor{sizeof(anchor), 0, 0, 0, 0};
  plainroot_toolkit_window_state_v1 parent{};
  parent.struct_size = sizeof(parent);
  if (plainroot_ui_widget_bounds_v1(widget, &anchor) != PLAINROOT_UI_RESULT_OK ||
      plainroot_toolkit_window_get_state(window, &parent) != PLAINROOT_TOOLKIT_RESULT_OK ||
      anchor.width <= 0 || anchor.height <= 0 || parent.width == 0 || parent.height == 0)
    return false;
  const auto x = std::clamp<int32_t>(std::floor(anchor.x), 0, parent.width - 1);
  const auto bottom = std::clamp<int32_t>(std::ceil(anchor.y + anchor.height), 1,
                                          parent.height);
  const auto right = std::clamp<int32_t>(std::ceil(anchor.x + anchor.width),
                                         x + 1, parent.width);
  position = {sizeof(position), x, bottom - 1, uint32_t(right - x), 1,
              std::min(width, parent.width), height, align_right ? 1U : 0U};
  return true;
}

bool PanelPopup::geometry(plainroot_toolkit_layer_popup_position_v1 &position) const {
  return panel_popup_position(parent_, anchor_, 240, height_,
                              kind_ == Kind::workspace ? rtl_ : !rtl_, position);
}

bool PanelPopup::prepare(const plainroot_toolkit_font_set *fonts) {
  if (context_ != nullptr) return true;
  context_ = create_status_bar_context(plainroot_i18n_language_tag_v1(), fonts);
  if (context_ == nullptr) return false;
  auto *root = plainroot_ui_box_create_v1(context_, PLAINROOT_UI_AXIS_VERTICAL, 0, 0);
  if (plainroot_ui_context_set_root_v1(context_, root) == PLAINROOT_UI_RESULT_OK)
    return true;
  plainroot_ui_context_destroy(std::exchange(context_, nullptr));
  return false;
}

bool PanelPopup::show(Kind kind, plainroot_toolkit_window *parent,
                       plainroot_ui_widget *anchor,
                       std::vector<Entry> entries, Select select, bool radio,
                       Select context_menu) {
  if (window_ != nullptr || entries.empty() || !select || !prepare()) return false;
  if (menu_ != nullptr) plainroot_ui_widget_destroy_subtree_v1(menu_);
  menu_ = plainroot_ui_menu_create_v1(context_, nullptr, 0);
  actions_.clear();
  if (menu_ == nullptr || !build_entries(entries, radio)) return false;

  kind_ = kind;
  parent_ = parent;
  anchor_ = anchor;
  height_ = 16 + 48 * std::min<size_t>(entries.size(), 6);
  plainroot_toolkit_layer_popup_options_v1 options{};
  options.struct_size = sizeof(options);
  options.ui_context = context_;
  options.menu = menu_;
  options.grab = 1;
  if (!geometry(options.position) ||
      plainroot_ui_menu_set_open_v1(menu_, 1) != PLAINROOT_UI_RESULT_OK)
    return false;

  if (plainroot_toolkit_window_create_layer_popup_v1(
          parent, &options, [](void *data, plainroot_toolkit_window *) {
            static_cast<PanelPopup *>(data)->close();
            return 1;
          }, this, &window_, nullptr, 0) != PLAINROOT_TOOLKIT_RESULT_OK) {
    plainroot_ui_menu_set_open_v1(menu_, 0);
    return false;
  }
  select_ = std::move(select);
  context_menu_ = std::move(context_menu);
  if (context_menu_)
    (void)plainroot_toolkit_window_set_context_menu_callback_v1(window_, on_context_menu, this);
  return true;
}

bool PanelPopup::build_entries(const std::vector<Entry> &entries, bool radio) {
  actions_.reserve(entries.size());
  for (size_t index = 0; index < entries.size(); ++index) {
    const auto &entry = entries[index];
    actions_.push_back({this, index, nullptr, entry.keep_open});
    auto &action = actions_.back();
    const auto activate = [](void *data, plainroot_ui_widget *) {
      const auto &action = *static_cast<Action *>(data);
      auto &popup = *action.popup;
      const auto index = action.index;
      try {
        auto selected = popup.select_;
        if (action.keep_open)
          (void)plainroot_ui_menu_set_open_v1(popup.menu_, 1);
        else
          popup.close();
        if (selected) selected(index);
      } catch (...) {
      }
    };
    if (entry.separator)
      action.widget = plainroot_ui_menu_separator_create_v1(context_, 0);
    else if (entry.checkmark)
      action.widget = plainroot_ui_menu_check_item_create_v1(context_, entry.label.data(),
          entry.label.size(), entry.checked, 0, activate, &action);
    else if (radio || entry.radio)
      action.widget = plainroot_ui_menu_radio_item_create_v1(context_, entry.label.data(),
          entry.label.size(), entry.checked, 0, activate, &action);
    else
      action.widget = plainroot_ui_menu_item_create_v1(context_, entry.label.data(),
          entry.label.size(), 0, activate, &action);
    if (plainroot_ui_widget_add_child_v1(menu_, action.widget) != PLAINROOT_UI_RESULT_OK ||
        (!entry.enabled && plainroot_ui_widget_set_enabled_v1(action.widget, 0) !=
            PLAINROOT_UI_RESULT_OK))
      return false;
  }
  return true;
}

bool PanelPopup::replace(std::vector<Entry> entries, Select select) {
  if (window_ == nullptr) return false;
  pending_entries_ = std::move(entries);
  pending_select_ = std::move(select);
  context_menu_ = {};
  select_ = {};
  // A menu action may request its replacement during UI input dispatch.
  // Destroy the old rows once the dispatch has released its widget handles.
  if (replace_source_ == 0)
    replace_source_ = g_idle_add([](gpointer data) -> gboolean {
      auto &popup = *static_cast<PanelPopup *>(data);
      popup.replace_source_ = 0;
      try { popup.apply_replacement(); } catch (...) { popup.close(); }
      return G_SOURCE_REMOVE;
    }, this);
  return true;
}

void PanelPopup::apply_replacement() {
  (void)plainroot_ui_menu_set_open_v1(menu_, 0);
  for (const auto &action : actions_)
    (void)plainroot_ui_widget_destroy_subtree_v1(action.widget);
  actions_.clear();
  if (!build_entries(pending_entries_, false) ||
      plainroot_ui_menu_set_open_v1(menu_, 1) != PLAINROOT_UI_RESULT_OK) {
    close();
    return;
  }
  select_ = std::move(pending_select_);
  height_ = 16 + 48 * std::min<size_t>(pending_entries_.size(), 6);
  pending_entries_.clear();
  reposition_after_layout();
  (void)plainroot_toolkit_window_request_redraw(window_);
}

uint32_t PanelPopup::on_context_menu(void *data, plainroot_toolkit_window *,
                                     uint32_t keyboard, float x, float y) {
  auto &popup = *static_cast<PanelPopup *>(data);
  try {
    if (!popup.context_menu_) return 0;
    plainroot_ui_rect_v1 menu_bounds{sizeof(menu_bounds), 0, 0, 0, 0};
    (void)plainroot_ui_widget_bounds_v1(popup.menu_, &menu_bounds);
    if (!keyboard && (x < menu_bounds.x || x >= menu_bounds.x + menu_bounds.width ||
                     y < menu_bounds.y || y >= menu_bounds.y + menu_bounds.height))
      return 0;
    for (const auto &action : popup.actions_) {
      plainroot_ui_accessibility_info_v1 info{};
      info.struct_size = sizeof(info);
      plainroot_ui_rect_v1 bounds{sizeof(bounds), 0, 0, 0, 0};
      const bool matches = keyboard
          ? plainroot_ui_widget_accessibility_v1(action.widget, &info) == PLAINROOT_UI_RESULT_OK &&
                (info.state & PLAINROOT_UI_WIDGET_STATE_FOCUSED) != 0
          : plainroot_ui_widget_bounds_v1(action.widget, &bounds) == PLAINROOT_UI_RESULT_OK &&
                x >= bounds.x && x < bounds.x + bounds.width &&
                y >= bounds.y && y < bounds.y + bounds.height;
      if (!matches) continue;
      auto request = popup.context_menu_;
      request(action.index);
      return 1;
    }
  } catch (...) {
  }
  return 0;
}

void PanelPopup::close() {
  if (replace_source_ != 0) g_source_remove(replace_source_);
  replace_source_ = 0;
  pending_entries_.clear();
  pending_select_ = {};
  if (reposition_source_ != 0) g_source_remove(reposition_source_);
  reposition_source_ = 0;
  if (window_ != nullptr) plainroot_toolkit_window_destroy(window_);
  window_ = nullptr;
  anchor_ = nullptr;
  select_ = {};
  context_menu_ = {};
  if (menu_ != nullptr) plainroot_ui_menu_set_open_v1(menu_, 0);
  if (auto dismissed = std::exchange(dismissed_, {})) dismissed();
}

void PanelPopup::reposition_after_layout() {
  if (window_ == nullptr || reposition_source_ != 0) return;
  reposition_source_ = g_idle_add([](gpointer data) -> gboolean {
    auto &popup = *static_cast<PanelPopup *>(data);
    popup.reposition_source_ = 0;
    plainroot_toolkit_layer_popup_position_v1 position{};
    if (!popup.geometry(position) || plainroot_toolkit_layer_popup_reposition_v1(
            popup.window_, &position) != PLAINROOT_TOOLKIT_RESULT_OK)
      popup.close();
    return G_SOURCE_REMOVE;
  }, this);
}

} // namespace plainroot::panel
