#ifndef PLAINROOT_PANEL_TITLE_TOOLTIP_HPP
#define PLAINROOT_PANEL_TITLE_TOOLTIP_HPP

#include <plainroot/toolkit/toolkit.h>

#include <string>
#include <string_view>

namespace plainroot::panel {

class TitleTooltip final {
 public:
  explicit TitleTooltip(plainroot_toolkit_application *application);
  ~TitleTooltip();
  bool prepare(const plainroot_toolkit_font_set *fonts = nullptr);

  void attach(plainroot_toolkit_window *parent, plainroot_ui_widget *label,
              uint64_t output, uint32_t output_height);
  void set_output_height(uint32_t height);
  void request(std::string_view text, bool pointer_triggered, bool anchor_hovered);
  void close();

 private:
  void show();
  void schedule_hide();
  void cancel_hide();

  plainroot_toolkit_application *application_;
  plainroot_toolkit_window *parent_ = nullptr;
  plainroot_toolkit_window *window_ = nullptr;
  plainroot_ui_widget *anchor_ = nullptr;
  plainroot_ui_context *context_ = nullptr;
  uint64_t output_ = 0;
  uint32_t output_height_ = 0;
  std::string text_;
  unsigned show_source_ = 0;
  unsigned hide_source_ = 0;
  bool pointer_triggered_ = false;
  bool anchor_active_ = false;
  bool pointer_inside_ = false;
};

}  // namespace plainroot::panel

#endif
