#include "panel_popup.hpp"
#include "status_bar_view.hpp"

#include <plainroot/i18n/i18n.h>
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

bool PanelPopup::geometry(plainroot_toolkit_layer_popup_position_v1 &position) const {
  plainroot_ui_rect_v1 anchor{sizeof(anchor), 0, 0, 0, 0};
  plainroot_toolkit_window_state_v1 parent{};
  parent.struct_size = sizeof(parent);
  if (plainroot_ui_widget_bounds_v1(anchor_, &anchor) != PLAINROOT_UI_RESULT_OK ||
      plainroot_toolkit_window_get_state(parent_, &parent) != PLAINROOT_TOOLKIT_RESULT_OK ||
      anchor.width <= 0 || anchor.height <= 0 || parent.width == 0 || parent.height == 0)
    return false;
  const auto x = std::clamp<int32_t>(std::floor(anchor.x), 0, parent.width - 1);
  const auto bottom = std::clamp<int32_t>(std::ceil(anchor.y + anchor.height), 1,
                                          parent.height);
  const auto right = std::clamp<int32_t>(std::ceil(anchor.x + anchor.width),
                                         x + 1, parent.width);
  const bool align_right = kind_ == Kind::workspace ? rtl_ : !rtl_;
  position = {sizeof(position), x, bottom - 1, uint32_t(right - x), 1,
              std::min(240U, parent.width), height_, align_right ? 1U : 0U};
  return true;
}

bool PanelPopup::show(Kind kind, plainroot_toolkit_window *parent,
                       plainroot_ui_widget *anchor,
                       std::vector<Entry> entries, Select select, bool radio) {
  if (window_ != nullptr || entries.empty() || !select) return false;
  if (context_ == nullptr) {
    context_ = create_status_bar_context(plainroot_i18n_language_tag_v1());
    if (context_ == nullptr) return false;
    auto *root = plainroot_ui_box_create_v1(context_, PLAINROOT_UI_AXIS_VERTICAL, 0, 0);
    if (plainroot_ui_context_set_root_v1(context_, root) != PLAINROOT_UI_RESULT_OK) {
      plainroot_ui_context_destroy(context_);
      context_ = nullptr;
      return false;
    }
  }
  if (menu_ != nullptr) plainroot_ui_widget_destroy_subtree_v1(menu_);
  actions_.clear();
  menu_ = plainroot_ui_menu_create_v1(context_, nullptr, 0);
  if (menu_ == nullptr) return false;

  actions_.reserve(entries.size());
  for (size_t index = 0; index < entries.size(); ++index) {
    const auto &entry = entries[index];
    actions_.push_back({this, index});
    const auto activate = [](void *data, plainroot_ui_widget *) {
      const auto &action = *static_cast<Action *>(data);
      auto &popup = *action.popup;
      auto selected = std::move(popup.select_);
      popup.close();
      try {
        if (selected) selected(action.index);
      } catch (...) {
      }
    };
    auto *item = radio
        ? plainroot_ui_menu_radio_item_create_v1(
              context_, entry.label.data(), entry.label.size(), entry.checked,
              0, activate, &actions_.back())
        : plainroot_ui_menu_item_create_v1(
              context_, entry.label.data(), entry.label.size(),
              0, activate, &actions_.back());
    if (plainroot_ui_widget_add_child_v1(menu_, item) != PLAINROOT_UI_RESULT_OK)
      return false;
  }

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
  return true;
}

void PanelPopup::close() {
  if (reposition_source_ != 0) g_source_remove(reposition_source_);
  reposition_source_ = 0;
  if (window_ != nullptr) plainroot_toolkit_window_destroy(window_);
  window_ = nullptr;
  anchor_ = nullptr;
  select_ = {};
  if (menu_ != nullptr) plainroot_ui_menu_set_open_v1(menu_, 0);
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
