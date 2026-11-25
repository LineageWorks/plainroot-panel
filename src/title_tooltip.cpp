#include "title_tooltip.hpp"
#include "status_bar_view.hpp"

#include <plainroot/i18n/i18n.h>
#include <plainroot/ui/content.h>

#include <glib.h>

#include <algorithm>
#include <cmath>

namespace plainroot::panel {
namespace {

constexpr uint32_t kMaximumWidth = 360;
constexpr unsigned kPointerCrossingMs = 140;

}  // namespace

TitleTooltip::TitleTooltip(plainroot_toolkit_application *application)
    : application_(application) {}

TitleTooltip::~TitleTooltip() {
  close();
  if (context_ != nullptr) {
    plainroot_toolkit_application_unfollow_active_theme_v1(application_, context_);
    plainroot_ui_context_destroy(context_);
  }
}

void TitleTooltip::attach(plainroot_toolkit_window *parent, plainroot_ui_widget *label,
                          uint64_t output, uint32_t output_height) {
  parent_ = parent;
  anchor_ = label;
  output_ = output;
  output_height_ = output_height;
}

void TitleTooltip::set_output_height(uint32_t height) {
  if (height == output_height_) return;
  output_height_ = height;
  const bool needs_refresh = window_ != nullptr || show_source_ != 0;
  close();
  if (needs_refresh)
    (void)plainroot_toolkit_window_request_redraw(parent_);
}

void TitleTooltip::request(std::string_view text, bool pointer_triggered,
                           bool anchor_hovered) {
  if (text.empty()) {
    if (anchor_hovered && pointer_triggered_ && window_ != nullptr) {
      anchor_active_ = true;
      cancel_hide();
      return;
    }
    anchor_active_ = false;
    if (!pointer_triggered) pointer_triggered_ = false;
    if (show_source_ != 0) g_source_remove(show_source_);
    show_source_ = 0;
    if (window_ != nullptr) schedule_hide();
    return;
  }
  anchor_active_ = true;
  cancel_hide();
  pointer_triggered_ = pointer_triggered;
  if (window_ != nullptr || show_source_ != 0) return;
  text_ = text;
  show_source_ = g_idle_add([](gpointer data) -> gboolean {
    auto &tooltip = *static_cast<TitleTooltip *>(data);
    tooltip.show_source_ = 0;
    try { tooltip.show(); } catch (...) {}
    return G_SOURCE_REMOVE;
  }, this);
}

void TitleTooltip::cancel_hide() {
  if (hide_source_ != 0) g_source_remove(hide_source_);
  hide_source_ = 0;
}

void TitleTooltip::schedule_hide() {
  if (window_ == nullptr || hide_source_ != 0 ||
      (pointer_triggered_ && pointer_inside_))
    return;
  // Let a pointer cross from the bar to its separate tooltip surface.
  hide_source_ = g_timeout_add(pointer_triggered_ ? kPointerCrossingMs : 0,
      [](gpointer data) -> gboolean {
        auto &tooltip = *static_cast<TitleTooltip *>(data);
        tooltip.hide_source_ = 0;
        if (!tooltip.anchor_active_ &&
            !(tooltip.pointer_triggered_ && tooltip.pointer_inside_))
          tooltip.close();
        return G_SOURCE_REMOVE;
      }, this);
}

bool TitleTooltip::prepare(const plainroot_toolkit_font_set *fonts) {
  if (context_ != nullptr) return true;
  context_ = create_status_bar_context(plainroot_i18n_language_tag_v1(), fonts);
  if (context_ == nullptr) return false;
  (void)plainroot_toolkit_application_follow_active_theme_v1(application_, context_, nullptr, 0);
  return true;
}

void TitleTooltip::show() {
  plainroot_ui_rect_v1 anchor{};
  anchor.struct_size = sizeof(anchor);
  plainroot_toolkit_window_state_v1 parent{};
  parent.struct_size = sizeof(parent);
  if (plainroot_ui_widget_bounds_v1(anchor_, &anchor) != PLAINROOT_UI_RESULT_OK ||
      plainroot_toolkit_window_get_state(parent_, &parent) != PLAINROOT_TOOLKIT_RESULT_OK ||
      parent.width < 32 || output_height_ <= parent.height + 24)
    return;

  if (!prepare()) return;
  if (plainroot_ui_context_clear(context_) != PLAINROOT_UI_RESULT_OK) return;
  const uint32_t width = std::min(kMaximumWidth, parent.width - 16);
  float padding = 8.0F;
  (void)plainroot_ui_context_spacing_v2(context_, PLAINROOT_UI_SPACE_2, &padding);
  const float body_width = std::max(1.0F, float(width) - padding * 2);
  const uint32_t available_height = output_height_ - parent.height - 8;
  auto *root = plainroot_ui_padding_create_v1(context_, padding, padding, padding, padding, 0);
  auto *body = plainroot_ui_box_create_v1(context_, PLAINROOT_UI_AXIS_VERTICAL, 0, 0);
  auto *text = plainroot_ui_rich_text_create_v1(context_, body_width, 0);
  if (plainroot_ui_widget_add_child_v1(root, body) != PLAINROOT_UI_RESULT_OK ||
      plainroot_ui_widget_add_child_v1(body, text) != PLAINROOT_UI_RESULT_OK ||
      plainroot_ui_rich_text_append_v1(text, text_.data(), text_.size(),
          PLAINROOT_UI_COLOR_INVERSE_ON_SURFACE_V3, 0, nullptr, 0, nullptr, nullptr) !=
          PLAINROOT_UI_RESULT_OK ||
      plainroot_ui_widget_set_surface_color_role_v1(root, PLAINROOT_UI_COLOR_INVERSE_SURFACE_V3) !=
          PLAINROOT_UI_RESULT_OK ||
      plainroot_ui_widget_set_corner_radius_v1(root, 4) != PLAINROOT_UI_RESULT_OK ||
      plainroot_ui_context_set_root_v1(context_, root) != PLAINROOT_UI_RESULT_OK)
    return;

  const plainroot_ui_rect_v1 viewport{sizeof(viewport), 0, 0, float(width),
                                     float(available_height)};
  plainroot_ui_rect_v1 measured{sizeof(measured), 0, 0, 0, 0};
  const auto layout = plainroot_ui_context_layout_v1(context_, &viewport);
  uint32_t height = available_height;
  if (layout == PLAINROOT_UI_RESULT_OK) {
    if (plainroot_ui_widget_bounds_v1(text, &measured) != PLAINROOT_UI_RESULT_OK)
      return;
    height = std::min(available_height,
        static_cast<uint32_t>(std::ceil(measured.height + padding * 2)));
  } else if (layout != PLAINROOT_UI_RESULT_INSUFFICIENT_SPACE) {
    return;
  }
  // A wrapped title can exceed the output before the box has assigned bounds.
  // Give it a scroll viewport at the available height in that case too.
  if (height == available_height) {
    auto *scroll = plainroot_ui_vertical_scroll_area_create_v1(
        context_, body_width, std::max(1.0F, float(height) - padding * 2), 0);
    if (scroll == nullptr ||
        plainroot_ui_widget_remove_child_v1(body, text) != PLAINROOT_UI_RESULT_OK ||
        plainroot_ui_widget_add_child_v1(scroll, text) != PLAINROOT_UI_RESULT_OK ||
        plainroot_ui_widget_add_child_v1(body, scroll) != PLAINROOT_UI_RESULT_OK)
      return;
  }

  const int32_t horizontal = std::clamp<int32_t>(
      std::lround(anchor.x + (anchor.width - width) * 0.5F), 0, parent.width - width);
  plainroot_toolkit_layer_window_options_v1 options{};
  options.struct_size = sizeof(options);
  options.output_id = output_;
  options.namespace_name = "org.plainroot.Panel.Tooltip";
  options.layer = PLAINROOT_TOOLKIT_LAYER_TOP;
  options.anchors = PLAINROOT_TOOLKIT_LAYER_ANCHOR_TOP | PLAINROOT_TOOLKIT_LAYER_ANCHOR_LEFT;
  options.width = width;
  options.height = height;
  options.margins[0] = parent.height;
  options.margins[3] = horizontal;
  options.exclusive_zone = -1;
  options.keyboard_interactivity = PLAINROOT_TOOLKIT_LAYER_KEYBOARD_NONE;
  options.transparent = 1;
  options.ui_context = context_;
  if (plainroot_toolkit_window_create_layer_v1(application_, &options,
          [](void *data, plainroot_toolkit_window *) {
            static_cast<TitleTooltip *>(data)->close();
            return 1;
          }, this, &window_, nullptr, 0) != PLAINROOT_TOOLKIT_RESULT_OK)
    return;
  (void)plainroot_toolkit_window_set_pointer_presence_callback_v1(
      window_, [](void *data, plainroot_toolkit_window *, uint32_t present) {
        auto &tooltip = *static_cast<TitleTooltip *>(data);
        tooltip.pointer_inside_ = present != 0;
        if (tooltip.pointer_inside_ && tooltip.pointer_triggered_)
          tooltip.cancel_hide();
        else if (!tooltip.anchor_active_)
          tooltip.schedule_hide();
      }, this);
}

void TitleTooltip::close() {
  if (show_source_ != 0) g_source_remove(show_source_);
  show_source_ = 0;
  cancel_hide();
  if (window_ != nullptr) plainroot_toolkit_window_destroy(window_);
  window_ = nullptr;
  pointer_inside_ = false;
  anchor_active_ = false;
}

}  // namespace plainroot::panel
