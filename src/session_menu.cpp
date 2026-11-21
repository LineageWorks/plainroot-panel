#include "session_menu.hpp"

#include "panel_popup.hpp"
#include "status_bar_view.hpp"

#include <plainroot/i18n/i18n.h>
#include <plainroot/render/canvas.hpp>
#include <plainroot/ui/style.h>

#include <glib.h>

#include <cstdio>
#include <string_view>
#include <utility>

namespace plainroot::panel {
namespace {

constexpr uint32_t menu_width = 368;
constexpr uint32_t menu_inset = 12;
constexpr uint32_t menu_gap = 8;
constexpr uint32_t card_inset = 8;
constexpr uint32_t action_size = 48;
constexpr uint32_t shortcut_height = 104;
constexpr uint32_t menu_height =
    2 * menu_inset + action_size + menu_gap + 2 * card_inset + shortcut_height;
constexpr uint32_t dialog_height = 240;
constexpr float shortcut_top = 16;
constexpr float icon_size = 24;
constexpr float caption_gap = 8;

const char *_(const char *message) {
  return plainroot_i18n_gettext_v1("plainroot-panel", message);
}

struct ActionText {
  std::string_view label;
  std::string_view question;
  std::string_view message;
};

ActionText action_text(SessionAction action) {
  switch (action) {
    case SessionAction::restart:
      return {_("Restart"), _("Restart this computer?"), _("Save your work before restarting.")};
    case SessionAction::shutdown:
      return {_("Shut down"), _("Shut down this computer?"),
              _("Save your work before shutting down.")};
    case SessionAction::logout:
      return {_("Log out"), _("Log out of this session?"),
              _("Save your work before logging out.")};
    case SessionAction::lock:
      return {_("Lock screen"), _("Lock the screen?"), {}};
    case SessionAction::appearance:
      return {_("Appearance"), {}, {}};
    case SessionAction::system_monitor:
      return {_("System Monitor"), {}, {}};
    case SessionAction::about:
      return {_("About"), {}, {}};
  }
  return {};
}

bool rtl() {
  return plainroot_i18n_get_layout_direction_v1() == PLAINROOT_I18N_LAYOUT_DIRECTION_RTL;
}

std::string_view shortcut_caption(SessionAction action, std::string_view label) {
  switch (action) {
    case SessionAction::appearance:
      return plainroot_i18n_pgettext_v1("plainroot-panel", "shortcut grid", "Appearance");
    case SessionAction::system_monitor:
      return _("System\nMonitor");
    default:
      return label;
  }
}

bool add(plainroot_ui_widget *parent, plainroot_ui_widget *child) {
  return plainroot_ui_widget_add_child_v1(parent, child) == PLAINROOT_UI_RESULT_OK;
}

bool style_class(plainroot_ui_widget *widget, std::string_view name) {
  return plainroot_ui_widget_set_style_classes_v1(widget, name.data(), name.size()) ==
      PLAINROOT_UI_RESULT_OK;
}

bool style_icon(plainroot_ui_widget *button, std::string_view name, float width, float height) {
  return button != nullptr &&
      plainroot_ui_widget_set_minimum_size_v1(button, width, height) == PLAINROOT_UI_RESULT_OK &&
      style_class(button, "panel-action-icon") &&
      plainroot_ui_button_set_style_v1(button, PLAINROOT_UI_BUTTON_STYLE_FLAT) ==
          PLAINROOT_UI_RESULT_OK &&
      plainroot_ui_widget_set_accessible_name_v1(button, name.data(), name.size()) ==
          PLAINROOT_UI_RESULT_OK;
}

int draw_icon(plainroot_ui_context *context, std::optional<SessionAction> action,
              const plainroot_ui_rect_v1 &bounds, plainroot_render_command_list_v2 *commands) {
  using namespace plainroot::render;
  constexpr float size = icon_size;
  if (bounds.width < size || bounds.height < size) return 1;
  Canvas2D canvas(commands, {bounds.x, bounds.y, bounds.width, bounds.height});
  const float x = bounds.x + (bounds.width - size) / 2;
  const float y = bounds.y + (bounds.height - size) / 2;
  float rgba[4]{};
  plainroot_ui_context_theme_color_v5(context, PLAINROOT_UI_COLOR_ON_SURFACE_V3, rgba);
  const Color color{rgba[0], rgba[1], rgba[2], rgba[3]};
  const auto point = [x, y](float px, float py) -> Point { return {x + px, y + py}; };
  const auto line = [&](float x1, float y1, float x2, float y2) {
    canvas.stroke_line(point(x1, y1), point(x2, y2), color, 2);
  };
  if (!action) {
    for (const float cy : {6, 12, 18}) canvas.fill_ellipse({x + 10, y + cy - 2, 4, 4}, color);
    return canvas.finish();
  }
  Path path;
  switch (*action) {
    case SessionAction::restart:
      canvas.stroke_arc({x + 5, y + 5, 14, 14}, {0.89F, 0.82F, 2}, color);
      path.move_to(point(12, 2)).line_to(point(12, 9)).line_to(point(7, 5.5F)).close();
      canvas.fill_path(path, color);
      break;
    case SessionAction::shutdown:
      canvas.stroke_arc({x + 4.5F, y + 4.5F, 15, 15}, {0.87F, 0.76F, 2}, color);
      line(12, 3, 12, 12);
      break;
    case SessionAction::logout: {
      const bool mirrored = rtl();
      const auto exit_point = [&](float px, float py) { return point(mirrored ? size - px : px, py); };
      path.move_to(exit_point(11, 4)).line_to(exit_point(4, 4))
          .line_to(exit_point(4, 20)).line_to(exit_point(11, 20));
      canvas.stroke_path(path, color, 2);
      Path arrow;
      arrow.move_to(exit_point(16, 7)).line_to(exit_point(21, 12))
          .line_to(exit_point(16, 17));
      canvas.stroke_path(arrow, color, 2);
      canvas.stroke_line(exit_point(9, 12), exit_point(21, 12), color, 2);
      break;
    }
    case SessionAction::lock:
      path.move_to(point(8, 11)).line_to(point(8, 7))
          .cubic_to(point(8, 2), point(16, 2), point(16, 7)).line_to(point(16, 11));
      canvas.stroke_path(path, color, 2);
      canvas.fill_rect({x + 5, y + 10, 14, 11}, color, 2);
      break;
    case SessionAction::appearance:
      path.move_to(point(12, 3)).cubic_to(point(7, 3), point(3, 7), point(3, 12))
          .cubic_to(point(3, 17), point(7, 21), point(12, 21))
          .cubic_to(point(15, 21), point(14, 18), point(14, 17))
          .cubic_to(point(14, 15), point(16, 15), point(18, 15))
          .cubic_to(point(23, 15), point(21, 3), point(12, 3)).close();
      canvas.stroke_path(path, color, 1.6F);
      for (const auto swatch : {point(6, 11), point(8, 7), point(13, 6), point(17, 9)})
        canvas.fill_ellipse({swatch.x, swatch.y, 2.5F, 2.5F}, color);
      break;
    case SessionAction::system_monitor:
      path.move_to(point(3, 12)).line_to(point(7, 12)).line_to(point(10, 5))
          .line_to(point(14, 19)).line_to(point(17, 12)).line_to(point(21, 12));
      canvas.stroke_path(path, color, 2);
      break;
    case SessionAction::about:
      canvas.stroke_arc({x + 3, y + 3, 18, 18}, {0, 1, 1.75F}, color);
      canvas.fill_ellipse({x + 11, y + 6.5F, 2, 2}, color);
      line(12, 11, 12, 17);
      break;
  }
  return canvas.finish();
}

bool add_caption(plainroot_ui_context *context, plainroot_ui_widget *overlay,
                 std::string_view caption) {
  // The transparent button above the caption owns the whole tile's input.
  auto *padding = plainroot_ui_padding_create_v1(
      context, 2, shortcut_top + icon_size + caption_gap, 2, 0, 0);
  auto *lines = plainroot_ui_box_create_v1(context, PLAINROOT_UI_AXIS_VERTICAL, 0, 0);
  if (!add(overlay, padding) || !add(padding, lines)) return false;
  while (!caption.empty()) {
    const auto newline = caption.find('\n');
    const auto line = caption.substr(0, newline);
    auto *center = plainroot_ui_alignment_create_v1(
        context, PLAINROOT_UI_ALIGN_CENTER, PLAINROOT_UI_ALIGN_CENTER, 0);
    auto *label = plainroot_ui_label_create_v1(
        context, line.data(), line.size(), PLAINROOT_UI_COLOR_ON_SURFACE_V3, 0);
    if (plainroot_ui_label_set_typography_v1(label, PLAINROOT_UI_LABEL_LABEL_SMALL) !=
            PLAINROOT_UI_RESULT_OK || !add(lines, center) || !add(center, label))
      return false;
    if (newline == std::string_view::npos) break;
    caption.remove_prefix(newline + 1);
  }
  return true;
}

}  // namespace

SessionMenu::~SessionMenu() {
  close();
  if (popup_context_ != nullptr) {
    plainroot_toolkit_application_unfollow_active_theme_v1(app_, popup_context_);
    plainroot_ui_context_destroy(popup_context_);
  }
}

bool SessionMenu::build(plainroot_ui_context *context, plainroot_ui_widget *group,
                        plainroot_ui_button_activated_fn open, Activate activate, void *data) {
  bar_context_ = context;
  open_ = open;
  activate_ = activate;
  data_ = data;
  button_ = plainroot_ui_button_create_v1(context, "", 0, 0,
      [](void *data, plainroot_ui_widget *button) {
        auto &menu = *static_cast<SessionMenu *>(data);
        menu.open_(menu.data_, button);
      }, this);
  return style_icon(button_, _("System menu"), 36, 0) &&
      plainroot_ui_widget_set_render_callback_v1(button_, [](void *data,
          const plainroot_ui_rect_v1 *bounds, const plainroot_ui_theme_v1 *,
          plainroot_render_command_list_v2 *commands) {
        const auto &menu = *static_cast<SessionMenu *>(data);
        return draw_icon(menu.bar_context_, std::nullopt, *bounds, commands);
      }, this) == PLAINROOT_UI_RESULT_OK && add(group, button_);
}

bool SessionMenu::build_popup() {
  popup_context_ = create_status_bar_context(plainroot_i18n_language_tag_v1());
  if (popup_context_ == nullptr) return false;
  constexpr std::string_view stylesheet = R"(
    .panel-action-icon { padding: 0px; border-radius: 24px; }
    .panel-app-card { padding: 0px; }
    .panel-app-shortcut { padding: 0px; border-radius: 12px; }
  )";
  // The native popup has fixed bounds and follows the active theme. Keep its
  // insets independent of theme spacing and allow larger captions to scroll.
  auto *root = plainroot_ui_padding_create_v1(
      popup_context_, menu_inset, menu_inset, menu_inset, menu_inset, 0);
  auto *viewport = plainroot_ui_vertical_scroll_area_create_v1(popup_context_, 0, 0, 0);
  auto *column = plainroot_ui_box_create_v1(popup_context_, PLAINROOT_UI_AXIS_VERTICAL, menu_gap, 0);
  auto *row = plainroot_ui_box_create_v1(popup_context_, PLAINROOT_UI_AXIS_HORIZONTAL, menu_gap, 0);
  if (plainroot_ui_context_set_stylesheet_v1(popup_context_, stylesheet.data(), stylesheet.size()) !=
          PLAINROOT_UI_RESULT_OK || !add(root, viewport) || !add(viewport, column) || !add(column, row) ||
      plainroot_ui_widget_set_surface_color_role_v1(root, PLAINROOT_UI_COLOR_SURFACE_CONTAINER_V3) !=
          PLAINROOT_UI_RESULT_OK ||
      plainroot_ui_widget_set_corner_radius_v1(root, 16) != PLAINROOT_UI_RESULT_OK)
    return false;

  for (auto &binding : action_buttons_) {
    const auto label = action_text(binding.action).label;
    auto *button = plainroot_ui_button_create_v1(popup_context_, "", 0, 1,
        [](void *data, plainroot_ui_widget *) {
          const auto &binding = *static_cast<ActionButton *>(data);
          binding.owner->confirm(binding.action);
        }, &binding);
    if (!style_icon(button, label, action_size, action_size) ||
        plainroot_ui_widget_set_tooltip_v1(button, label.data(), label.size()) != PLAINROOT_UI_RESULT_OK ||
        plainroot_ui_widget_set_render_callback_v1(button, [](void *data,
            const plainroot_ui_rect_v1 *bounds, const plainroot_ui_theme_v1 *,
            plainroot_render_command_list_v2 *commands) {
          const auto &binding = *static_cast<ActionButton *>(data);
          return draw_icon(binding.owner->popup_context_, binding.action, *bounds, commands);
        }, &binding) != PLAINROOT_UI_RESULT_OK || !add(row, button))
      return false;
    if (binding.action == SessionAction::restart) first_action_ = button;
  }

  return add_shortcuts(column) &&
      plainroot_ui_context_set_root_v1(popup_context_, root) == PLAINROOT_UI_RESULT_OK;
}

bool SessionMenu::add_shortcuts(plainroot_ui_widget *column) {
  auto *card = plainroot_ui_card_create_v1(popup_context_, PLAINROOT_UI_CARD_FILLED, 0);
  auto *inset = plainroot_ui_padding_create_v1(
      popup_context_, card_inset, card_inset, card_inset, card_inset, 0);
  auto *grid = plainroot_ui_grid_create_v1(
      popup_context_, shortcut_buttons_.size(), menu_gap, menu_gap, 0);
  if (!style_class(card, "panel-app-card") || !add(column, card) || !add(card, inset) || !add(inset, grid))
    return false;

  for (auto &binding : shortcut_buttons_) {
    const auto label = action_text(binding.action).label;
    auto *tile = plainroot_ui_overlay_create_v1(popup_context_, 0);
    if (!add(grid, tile) || !add_caption(popup_context_, tile, shortcut_caption(binding.action, label)))
      return false;
    auto *button = plainroot_ui_button_create_v1(popup_context_, "", 0, 0,
        [](void *data, plainroot_ui_widget *) {
          const auto &binding = *static_cast<ActionButton *>(data);
          binding.owner->activate(binding.action);
        }, &binding);
    if (button == nullptr || !style_class(button, "panel-app-shortcut") ||
        plainroot_ui_widget_set_minimum_size_v1(button, action_size, shortcut_height) != PLAINROOT_UI_RESULT_OK ||
        plainroot_ui_button_set_style_v1(button, PLAINROOT_UI_BUTTON_STYLE_TEXT) != PLAINROOT_UI_RESULT_OK ||
        plainroot_ui_widget_set_accessible_name_v1(button, label.data(), label.size()) != PLAINROOT_UI_RESULT_OK ||
        plainroot_ui_widget_set_tooltip_v1(button, label.data(), label.size()) != PLAINROOT_UI_RESULT_OK ||
        plainroot_ui_widget_set_render_callback_v1(button, [](void *data,
            const plainroot_ui_rect_v1 *bounds, const plainroot_ui_theme_v1 *,
            plainroot_render_command_list_v2 *commands) {
          const auto &binding = *static_cast<ActionButton *>(data);
          auto icon_bounds = *bounds;
          icon_bounds.y += shortcut_top;
          icon_bounds.height = icon_size;
          return draw_icon(binding.owner->popup_context_, binding.action, icon_bounds, commands);
        }, &binding) != PLAINROOT_UI_RESULT_OK || !add(tile, button))
      return false;
  }
  return true;
}

bool SessionMenu::position(plainroot_toolkit_layer_popup_position_v1 &result) const {
  const auto height = confirmation_ ? dialog_height : menu_height;
  return panel_popup_position(parent_, button_, menu_width, height, !rtl(), result);
}

void SessionMenu::show(plainroot_toolkit_window *parent) {
  if (popup_ != nullptr) return;
  if (popup_context_ == nullptr && !build_popup()) {
    if (popup_context_ != nullptr)
      plainroot_ui_context_destroy(std::exchange(popup_context_, nullptr));
    return;
  }
  parent_ = parent;
  plainroot_toolkit_layer_popup_options_v1 options{};
  options.struct_size = sizeof(options);
  options.grab = 1;
  options.ui_context = popup_context_;
  if (!position(options.position) || plainroot_toolkit_window_create_layer_popup_v1(
          parent, &options, [](void *data, plainroot_toolkit_window *) {
            static_cast<SessionMenu *>(data)->close();
            return 1;
          }, this, &popup_, nullptr, 0) != PLAINROOT_TOOLKIT_RESULT_OK) {
    close();
    return;
  }
  if (plainroot_toolkit_window_set_resize_callback_v1(popup_,
      [](void *data, plainroot_toolkit_window *, const plainroot_toolkit_window_state_v1 *state,
         const plainroot_ui_rect_v1 *) {
        if (state->height == dialog_height)
          static_cast<SessionMenu *>(data)->show_confirmation();
      }, this) != PLAINROOT_TOOLKIT_RESULT_OK) {
    close();
    return;
  }
  (void)plainroot_ui_widget_accessibility_perform_action_v1(
      first_action_, PLAINROOT_UI_ACCESSIBILITY_ACTION_FOCUS);
}

void SessionMenu::close() {
  if (reposition_source_ != 0) g_source_remove(std::exchange(reposition_source_, 0));
  confirmation_.reset();
  confirmation_open_ = false;
  parent_ = nullptr;
  if (popup_ != nullptr) plainroot_toolkit_window_destroy(std::exchange(popup_, nullptr));
}

bool SessionMenu::reposition() {
  plainroot_toolkit_layer_popup_position_v1 geometry{};
  return position(geometry) && plainroot_toolkit_layer_popup_reposition_v1(popup_, &geometry) ==
      PLAINROOT_TOOLKIT_RESULT_OK;
}

void SessionMenu::reposition_after_layout() {
  if (popup_ == nullptr || reposition_source_ != 0) return;
  reposition_source_ = g_idle_add([](void *data) -> gboolean {
    auto &menu = *static_cast<SessionMenu *>(data);
    menu.reposition_source_ = 0;
    if (!menu.reposition()) menu.close();
    return G_SOURCE_REMOVE;
  }, this);
}

void SessionMenu::confirm(SessionAction action) {
  plainroot_toolkit_window_state_v1 state{};
  state.struct_size = sizeof(state);
  if (confirmation_ || plainroot_toolkit_window_get_state(popup_, &state) != PLAINROOT_TOOLKIT_RESULT_OK ||
      state.height != menu_height)
    return;
  confirmation_ = action;
  if (!reposition()) close();
}

void SessionMenu::show_confirmation() {
  if (!confirmation_ || confirmation_open_) return;
  const auto text = action_text(*confirmation_);
  const std::string_view cancel = _("Cancel");
  plainroot_toolkit_dialog_options_v1 options{};
  options.struct_size = sizeof(options);
  options.title_utf8 = text.question.data();
  options.title_length = text.question.size();
  options.message_utf8 = text.message.data();
  options.message_length = text.message.size();
  options.primary_action_utf8 = text.label.data();
  options.primary_action_length = text.label.size();
  options.secondary_action_utf8 = cancel.data();
  options.secondary_action_length = cancel.size();
  options.text_direction = rtl() ? PLAINROOT_UI_TEXT_RTL : PLAINROOT_UI_TEXT_LTR;
  options.dismiss_on_escape = 1;
  options.dismiss_on_backdrop = 1;
  options.width = menu_width;
  options.primary_action = [](void *data, plainroot_toolkit_window *) {
    auto &menu = *static_cast<SessionMenu *>(data);
    if (menu.confirmation_) menu.activate(*menu.confirmation_);
  };
  options.dismissed = [](void *data, plainroot_toolkit_window *,
                         plainroot_toolkit_dialog_dismiss_reason_v1) {
    auto &menu = *static_cast<SessionMenu *>(data);
    menu.confirmation_.reset();
    menu.confirmation_open_ = false;
    menu.reposition_after_layout();
  };
  options.user_data = this;
  confirmation_open_ = plainroot_toolkit_window_show_confirmation_dialog_v1(popup_, &options) ==
      PLAINROOT_TOOLKIT_RESULT_OK;
  if (!confirmation_open_) {
    std::fprintf(stderr, "plainroot-panel: unable to show session confirmation\n");
    confirmation_.reset();
    reposition_after_layout();
  }
}

void SessionMenu::activate(SessionAction action) {
  if (popup_ == nullptr || (confirmation_ && action != *confirmation_)) return;
  close();
  activate_(data_, action);
}

}  // namespace plainroot::panel
