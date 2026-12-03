#include "session_menu.hpp"

#include "panel_popup.hpp"
#include "status_bar_view.hpp"

#include <plainroot/i18n/i18n.h>
#include <plainroot/render/canvas.hpp>
#include <plainroot/ui/style.h>

#include <glib.h>

#include <algorithm>
#include <cstdio>
#include <string_view>
#include <utility>

namespace plainroot::panel {
namespace {

constexpr uint32_t menu_width = 440;
constexpr uint32_t menu_side_gaps = 22;
constexpr uint32_t confirmation_width = 368;
constexpr uint32_t menu_inset = 12;
constexpr uint32_t menu_gap = 8;
constexpr uint32_t card_inset = 8;
constexpr uint32_t action_size = 48;
constexpr uint32_t shortcut_height = 104;
constexpr uint32_t menu_height = 700;
constexpr uint32_t bottom_gap = 12;
constexpr float shortcut_top = 16;
constexpr float icon_size = 24;
constexpr float caption_gap = 8;

const char *_(const char *message) {
  return plainroot_i18n_gettext_v1("plainroot-panel", message);
}

const char *_F(const char *message) {
  return _(message);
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

int draw_tab_icons(plainroot_ui_context *context, const plainroot_ui_rect_v1 &bounds,
                   float header_height, uint32_t active, plainroot_render_command_list_v2 *commands) {
  using namespace plainroot::render;
  constexpr uint32_t tab_count = static_cast<uint32_t>(SessionMenu::Page::count);
  const float width = bounds.width / tab_count;
  if (header_height < icon_size || width < icon_size) return 1;
  Canvas2D canvas(commands, {bounds.x, bounds.y, bounds.width, header_height});
  const float y = bounds.y + (header_height - icon_size) / 2;
  const bool mirrored = rtl();
  for (uint32_t tab = 0; tab < tab_count; ++tab) {
    float rgba[4]{};
    plainroot_ui_context_theme_color_v5(context, tab == active ? PLAINROOT_UI_COLOR_ON_PRIMARY_V3
                                                            : PLAINROOT_UI_COLOR_ON_SURFACE_V3, rgba);
    const Color color{rgba[0], rgba[1], rgba[2], rgba[3]};
    const float x = bounds.x + width * (mirrored ? tab_count - 1 - tab : tab) + (width - icon_size) / 2;
    if (tab == 0) {
      Path bell;
      bell.move_to({x + 4.5F, y + 17}).line_to({x + 19.5F, y + 17})
          .line_to({x + 17, y + 14.5F}).line_to({x + 17, y + 9})
          .cubic_to({x + 17, y + 2}, {x + 7, y + 2}, {x + 7, y + 9})
          .line_to({x + 7, y + 14.5F}).close();
      canvas.stroke_path(bell, color, 1.75F);
      canvas.fill_ellipse({x + 10.5F, y + 19, 3, 3}, color);
    } else if (tab == 1) {
      for (const float top : {4.0F, 13.0F})
        for (const float left : {4.0F, 13.0F})
          canvas.fill_rect({x + left, y + top, 7, 7}, color, 1.25F);
    } else if (tab == 2) {
      for (const float offset : {6.0F, 12.0F, 18.0F}) {
        canvas.fill_rect({x + 3, y + offset - 0.75F, 18, 1.5F}, color, 0.75F);
        const float handle = offset == 12.0F ? 15.0F : 7.0F;
        canvas.fill_ellipse({x + handle - 2, y + offset - 2, 4, 4}, color);
      }
    } else if (tab == static_cast<uint32_t>(SessionMenu::Page::audio)) {
      Path speaker;
      speaker.move_to({x + 3, y + 9}).line_to({x + 7, y + 9})
          .line_to({x + 13, y + 4}).line_to({x + 13, y + 20})
          .line_to({x + 7, y + 15}).line_to({x + 3, y + 15}).close();
      canvas.fill_path(speaker, color);
      Path wave;
      wave.move_to({x + 16, y + 7}).quadratic_to({x + 23, y + 12}, {x + 16, y + 17});
      canvas.stroke_path(wave, color, 1.75F);
    } else if (tab == static_cast<uint32_t>(SessionMenu::Page::network)) {
      NetworkControl::draw_icon(canvas, x, y, color);
    } else {
      PowerProfileControl::draw_gauge(canvas, x, y, color, PowerMode::balanced);
    }
  }
  return canvas.finish();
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
                        plainroot_ui_button_activated_fn open, Activate activate,
                        WidgetSettings::EditorStarted editor_started,
                        PanelSettings::Change change_preferences, void *data,
                        const std::string &output) {
  output_ = output;
  bar_context_ = context;
  open_ = open;
  activate_ = activate;
  editor_started_ = editor_started;
  change_preferences_ = change_preferences;
  data_ = data;
  button_ = plainroot_ui_button_create_v1(context, "", 0, 0,
      [](void *data, plainroot_ui_widget *button) {
        auto &menu = *static_cast<SessionMenu *>(data);
        menu.open_(menu.data_, button);
      }, this);
  auto *overlay = plainroot_ui_overlay_create_v1(context, 0);
  // The shared badge centers on its widget's top-end corner. Inset its
  // anchor so the count fits inside the panel without affecting the button.
  auto *inset = plainroot_ui_padding_create_v1(context, 4, 10, 4, 0, 0);
  auto *anchor = plainroot_ui_alignment_create_v1(
      context, PLAINROOT_UI_ALIGN_END, PLAINROOT_UI_ALIGN_START, 0);
  badge_ = plainroot_ui_box_create_v1(context, PLAINROOT_UI_AXIS_HORIZONTAL, 0, 0);
  return style_icon(button_, _("System menu"), 36, 0) &&
      plainroot_ui_widget_set_render_callback_v1(button_, [](void *data,
          const plainroot_ui_rect_v1 *bounds, const plainroot_ui_theme_v1 *,
          plainroot_render_command_list_v2 *commands) {
        const auto &menu = *static_cast<SessionMenu *>(data);
        return draw_icon(menu.bar_context_, std::nullopt, *bounds, commands);
      }, this) == PLAINROOT_UI_RESULT_OK &&
      plainroot_ui_widget_set_minimum_size_v1(badge_, 1, 1) == PLAINROOT_UI_RESULT_OK &&
      add(overlay, button_) && add(overlay, inset) && add(inset, anchor) &&
      add(anchor, badge_) && add(group, overlay) && update_notification_badge();
}

bool SessionMenu::update_notification_badge() {
  const auto count = history_.size();
  if (count == badge_count_) return true;
  if (count == 0) {
    if (plainroot_ui_widget_clear_badge_v1(badge_) != PLAINROOT_UI_RESULT_OK ||
        plainroot_ui_widget_set_accessible_description_v1(button_, nullptr, 0) != PLAINROOT_UI_RESULT_OK)
      return false;
  } else {
    std::array<char, 24> number{};
    size_t length = 0;
    if (plainroot_i18n_format_number_for_tag_v1(nullptr, count, 1, 0, 0, 0,
            number.data(), number.size(), &length) != PLAINROOT_I18N_RESULT_OK)
      std::snprintf(number.data(), number.size(), "%zu", count);
    const std::string_view label = number.data();
    std::array<char, 128> text{};
    std::snprintf(text.data(), text.size(), _F("Missed notifications (%s)"), number.data());
    const std::string_view description = text.data();
    if (plainroot_ui_widget_set_badge_v1(badge_, PLAINROOT_UI_BADGE_LABEL, label.data(), label.size(),
            description.data(), description.size()) != PLAINROOT_UI_RESULT_OK ||
        plainroot_ui_widget_set_accessible_description_v1(button_, description.data(),
            description.size()) != PLAINROOT_UI_RESULT_OK)
      return false;
  }
  badge_count_ = count;
  return true;
}

bool SessionMenu::build_popup(const plainroot_toolkit_font_set *fonts) {
  popup_context_ = create_status_bar_context(plainroot_i18n_language_tag_v1(), fonts);
  if (popup_context_ == nullptr) return false;
  constexpr std::string_view stylesheet = R"(
    .panel-action-icon { padding: 0px; border-radius: 24px; }
    .volume-mute { padding: 0px; border-radius: 24px; }
    .volume-mute:disabled { opacity: 0.38; }
    .volume-level:disabled { opacity: 0.38; }
    .panel-app-card { padding: 0px; }
    .panel-media-control { padding: 0px; border-radius: 20px; }
    .panel-media-control:disabled { opacity: 0.38; }
    .panel-app-shortcut { padding: 0px; border-radius: 12px; }
    .notification-info-dismiss { color: var(--plainroot-color-on-info-container); }
  )";
  // The native popup has fixed bounds and follows the active theme. Keep its
  // insets independent of theme spacing and allow larger captions to scroll.
  auto *root = plainroot_ui_padding_create_v1(
      popup_context_, menu_inset, menu_inset, menu_inset, menu_inset, 0);
  viewport_ = plainroot_ui_vertical_scroll_area_create_v1(popup_context_, 0, 0, 0);
  auto *column = plainroot_ui_box_create_v1(popup_context_, PLAINROOT_UI_AXIS_VERTICAL, menu_gap, 0);
  auto *row = plainroot_ui_box_create_v1(popup_context_, PLAINROOT_UI_AXIS_HORIZONTAL, menu_gap, 0);
  if (plainroot_ui_context_set_stylesheet_v1(popup_context_, stylesheet.data(), stylesheet.size()) !=
          PLAINROOT_UI_RESULT_OK || !add(root, viewport_) || !add(viewport_, column) || !add(column, row) ||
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

  return add(column, media_.build(popup_context_, [](void *data, plainroot_ui_widget *) {
           static_cast<SessionMenu *>(data)->toggle_preview();
         }, this)) && add_shortcuts(column) && add_tabs(column) &&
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

bool SessionMenu::add_tabs(plainroot_ui_widget *column) {
  tabs_ = plainroot_ui_tabs_create_v1(popup_context_, 0);
  auto *notifications = notification_list_.build(popup_context_);
  auto *widgets = widget_settings_.build(popup_context_, [](void *data) {
    auto &menu = *static_cast<SessionMenu *>(data);
    menu.close();
    menu.editor_started_(menu.data_);
  }, this, output_);
  auto *settings = panel_settings_.build(popup_context_, preferences_, change_preferences_, data_);
  if (!add(column, tabs_)) return false;
  const std::array<std::string_view, static_cast<size_t>(Page::count)> names{
      _("Notifications"), _("Widget settings"), _("Panel settings"), _("Audio"), _("Network"), _("Power profile")};
  const std::array content{notifications, widgets, settings, volume_.build_page(popup_context_),
                           network_.build_page(popup_context_), profile_.build_page(popup_context_)};
  for (size_t index = 0; index < names.size(); ++index) {
    // The labels for these icon-only headers are exposed through accessibility.
    auto *page = plainroot_ui_tab_create_v1(popup_context_, " ", 1);
    if (plainroot_ui_widget_set_accessible_name_v1(page, names[index].data(), names[index].size()) !=
            PLAINROOT_UI_RESULT_OK ||
        plainroot_ui_widget_set_tooltip_v1(page, names[index].data(), names[index].size()) !=
            PLAINROOT_UI_RESULT_OK || !add(page, content[index]) || !add(tabs_, page))
      return false;
    pages_[index] = page;
  }
  return plainroot_ui_widget_set_render_callback_v1(tabs_, [](void *data,
      const plainroot_ui_rect_v1 *bounds, const plainroot_ui_theme_v1 *,
      plainroot_render_command_list_v2 *commands) {
    const auto &menu = *static_cast<SessionMenu *>(data);
    uint32_t active = 0;
    plainroot_ui_rect_v1 page{};
    page.struct_size = sizeof(page);
    if (plainroot_ui_tabs_get_active_v1(menu.tabs_, &active) != PLAINROOT_UI_RESULT_OK ||
        active >= menu.pages_.size() ||
        plainroot_ui_widget_bounds_v1(menu.pages_[active], &page) != PLAINROOT_UI_RESULT_OK)
      return 1;
    return draw_tab_icons(menu.popup_context_, *bounds, page.y - bounds->y, active, commands);
  }, this) == PLAINROOT_UI_RESULT_OK;
}

bool SessionMenu::position(plainroot_toolkit_layer_popup_position_v1 &result) const {
  const auto height = available_height_ > bottom_gap
      ? std::min(menu_height, available_height_ - bottom_gap) : menu_height;
  const auto width = available_width_ > menu_side_gaps
      ? std::min(menu_width, available_width_ - menu_side_gaps) : menu_width;
  return panel_popup_position(parent_, button_, width, height, !rtl(), result);
}

void SessionMenu::set_available_size(uint32_t width, uint32_t height) {
  if (height == available_height_ && width == available_width_) return;
  available_width_ = width;
  available_height_ = height;
  reposition_after_layout();
}

bool SessionMenu::prepare(const plainroot_toolkit_font_set *fonts) {
  if (popup_context_ != nullptr || build_popup(fonts)) return true;
  if (popup_context_ != nullptr)
    plainroot_ui_context_destroy(std::exchange(popup_context_, nullptr));
  panel_settings_ = {};
  return false;
}

void SessionMenu::show(plainroot_toolkit_window *parent, Page page) {
  if (popup_ && grabbed_) return;
  const bool toggle_closed = popup_ && !grabbed_ && page == Page::notifications;
  if (popup_ || preview_parent_) close();
  if (!toggle_closed) open(parent, page, true);
}

void SessionMenu::open(plainroot_toolkit_window *parent, Page page, bool grab) {
  if (popup_ != nullptr || !prepare()) return;
  grabbed_ = grab;
  parent_ = parent;
  opener_ = button_;
  if (page == Page::audio) opener_ = volume_.button();
  if (page == Page::network) opener_ = network_.button();
  if (page == Page::power_profile) opener_ = profile_.button();
  media_.close_volume();
  media_.sync();
  profile_.sync_page();
  network_.refresh_links();
  network_.sync_page();
  volume_.sync_page();
  (void)plainroot_ui_tabs_set_active_v1(tabs_, static_cast<uint32_t>(page));
  plainroot_toolkit_layer_popup_options_v1 options{};
  options.struct_size = sizeof(options);
  options.grab = grab;
  options.ui_context = popup_context_;
  if (!position(options.position) || plainroot_toolkit_window_create_layer_popup_v1(
          parent, &options, [](void *data, plainroot_toolkit_window *) {
            static_cast<SessionMenu *>(data)->close();
            return 1;
          }, this, &popup_, nullptr, 0) != PLAINROOT_TOOLKIT_RESULT_OK) {
    close();
    return;
  }
  if (plainroot_toolkit_window_set_ready_callback_v1(popup_,
          [](void *data, plainroot_toolkit_window *window) {
            auto &menu = *static_cast<SessionMenu *>(data);
            if (menu.popup_ != window) return;
            menu.media_.attach(window);
            menu.notification_list_.attach(window);
            (void)menu.notification_list_.update(menu.history_);
          }, this) != PLAINROOT_TOOLKIT_RESULT_OK) {
    close();
    return;
  }
  (void)plainroot_ui_scroll_area_set_offset_v1(viewport_, 0, 0);
  panel_settings_.refresh(preferences_);
  widget_settings_.attach(popup_, tabs_);
  auto *focus = first_action_;
  if (page == Page::audio) focus = volume_.first_control();
  if (page == Page::power_profile) {
    focus = profile_.selected();
    if (!focus) focus = tabs_;
  }
  if (page == Page::network) {
    focus = network_.first_control();
    if (!focus) focus = tabs_;
  }
  (void)plainroot_ui_widget_accessibility_perform_action_v1(focus,
      PLAINROOT_UI_ACCESSIBILITY_ACTION_FOCUS);
}

void SessionMenu::toggle_preview() {
  if (preview_.running()) {
    if (preview_poll_source_) g_source_remove(std::exchange(preview_poll_source_, 0));
    preview_.stop();
    media_.set_preview_status(MediaPreview::Status::waiting);
    return;
  }
  if (!parent_ || preview_start_source_) return;
  preview_start_source_ = g_idle_add([](void *data) -> gboolean {
    auto &menu = *static_cast<SessionMenu *>(data);
    menu.preview_start_source_ = 0;
    auto *parent = menu.parent_;
    uint32_t page = 0;
    (void)plainroot_ui_tabs_get_active_v1(menu.tabs_, &page);
    // Release the Wayland popup grab before the sharing picker opens.
    menu.close();
    menu.preview_parent_ = parent;
    menu.preview_page_ = static_cast<Page>(page);
    menu.preview_.start();
    menu.preview_poll_source_ = g_timeout_add(100, [](void *data) -> gboolean {
      return static_cast<SessionMenu *>(data)->poll_preview();
    }, &menu);
    return G_SOURCE_REMOVE;
  }, this);
}

bool SessionMenu::poll_preview() {
  using Status = MediaPreview::Status;
  auto update = preview_.poll();
  if (update.status == Status::waiting) return true;
  if (!media_.has_media()) {
    close();
    return false;
  }
  auto *parent = std::exchange(preview_parent_, nullptr);
  if (update.status != Status::playing) {
    preview_.stop();
    preview_poll_source_ = 0;
  }
  if (parent) open(parent, preview_page_, false);
  if (!popup_) {
    close();
    return false;
  }
  if (parent || update.status != Status::playing) media_.set_preview_status(update.status);
  if (!update.pixels.empty()) media_.show_preview(std::move(update.pixels));
  return update.status == Status::playing;
}

void SessionMenu::media_changed() {
  if (!media_.has_media() && preview_.running()) {
    if (preview_parent_) {
      close();
      return;
    }
    toggle_preview();
  }
  if (!popup_) return;
  media_.sync();
  plainroot_toolkit_window_request_redraw(popup_);
}

void SessionMenu::network_changed() {
  if (!popup_) return;
  network_.sync_page();
  uint32_t active = 0;
  if (plainroot_ui_tabs_get_active_v1(tabs_, &active) == PLAINROOT_UI_RESULT_OK &&
      active == static_cast<uint32_t>(Page::network))
    plainroot_toolkit_window_request_redraw(popup_);
}

void SessionMenu::power_profile_changed() {
  if (!popup_) return;
  profile_.sync_page();
  uint32_t active = 0;
  if (plainroot_ui_tabs_get_active_v1(tabs_, &active) == PLAINROOT_UI_RESULT_OK &&
      active == static_cast<uint32_t>(Page::power_profile))
    plainroot_toolkit_window_request_redraw(popup_);
}

void SessionMenu::audio_changed() {
  if (popup_ == nullptr) return;
  volume_.sync_page();
  uint32_t active = 0;
  if (plainroot_ui_tabs_get_active_v1(tabs_, &active) == PLAINROOT_UI_RESULT_OK &&
      active == static_cast<uint32_t>(Page::audio))
    plainroot_toolkit_window_request_redraw(popup_);
}

void SessionMenu::preferences_changed() {
  if (popup_context_ == nullptr) return;
  panel_settings_.refresh(preferences_);
  if (popup_ != nullptr) (void)plainroot_toolkit_window_request_redraw(popup_);
}

void SessionMenu::notifications_changed(plainroot_toolkit_window *bar) {
  if (badge_count_ != history_.size() && update_notification_badge())
    plainroot_toolkit_window_request_redraw(bar);
  if (popup_ != nullptr && notification_list_.update(history_, &notification_focus_)) {
    plainroot_toolkit_window_request_redraw(popup_);
    if (notification_focus_ != nullptr && notification_focus_source_ == 0) {
      // Wait for Toolkit to lay out the new rows before scrolling to focus.
      notification_focus_source_ = g_idle_add([](void *data) -> gboolean {
        auto &menu = *static_cast<SessionMenu *>(data);
        menu.notification_focus_source_ = 0;
        auto *target = std::exchange(menu.notification_focus_, nullptr);
        if (target != nullptr && plainroot_ui_widget_accessibility_perform_action_v1(
                target, PLAINROOT_UI_ACCESSIBILITY_ACTION_FOCUS) == PLAINROOT_UI_RESULT_OK)
          plainroot_toolkit_window_request_redraw(menu.popup_);
        return G_SOURCE_REMOVE;
      }, this);
    }
  }
}

void SessionMenu::close() {
  if (preview_start_source_) g_source_remove(std::exchange(preview_start_source_, 0));
  if (preview_poll_source_) g_source_remove(std::exchange(preview_poll_source_, 0));
  preview_parent_ = nullptr;
  preview_.stop();
  media_.detach();
  if (popup_context_) media_.set_preview_status(MediaPreview::Status::waiting);
  widget_settings_.detach();
  panel_settings_.close_choices();
  if (reposition_source_ != 0) g_source_remove(std::exchange(reposition_source_, 0));
  if (notification_focus_source_ != 0)
    g_source_remove(std::exchange(notification_focus_source_, 0));
  notification_focus_ = nullptr;
  notification_list_.detach();
  confirmation_.reset();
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
  if (popup_ == nullptr || confirmation_) return;
  confirmation_ = action;
  const auto text = action_text(action);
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
  options.width = confirmation_width;
  options.primary_action = [](void *data, plainroot_toolkit_window *) {
    auto &menu = *static_cast<SessionMenu *>(data);
    if (menu.confirmation_) menu.activate(*menu.confirmation_);
  };
  options.dismissed = [](void *data, plainroot_toolkit_window *,
                         plainroot_toolkit_dialog_dismiss_reason_v1) {
    static_cast<SessionMenu *>(data)->confirmation_.reset();
  };
  options.user_data = this;
  if (plainroot_toolkit_window_show_confirmation_dialog_v1(popup_, &options) !=
      PLAINROOT_TOOLKIT_RESULT_OK) {
    std::fprintf(stderr, "plainroot-panel: unable to show session confirmation\n");
    confirmation_.reset();
  }
}

void SessionMenu::activate(SessionAction action) {
  if (popup_ == nullptr || (confirmation_ && action != *confirmation_)) return;
  close();
  activate_(data_, action);
}

}  // namespace plainroot::panel
