#pragma once

#include "network_provider.hpp"
#include "network_traffic.hpp"
#include <plainroot/render/canvas.hpp>
#include <plainroot/toolkit/toolkit.h>

namespace plainroot::panel {

class NetworkControl final {
 public:
  NetworkControl(plainroot_toolkit_application *app, NetworkProvider &provider, const NetworkTraffic &traffic)
      : app_(app), provider_(provider), traffic_(traffic) {}
  bool build(plainroot_ui_context *context, plainroot_ui_widget *group,
             plainroot_ui_button_activated_fn open, void *data);
  plainroot_ui_widget *build_page(plainroot_ui_context *context);
  void sync_bar();
  void set_compact(bool compact);
  void sync_page();
  void sync_traffic();
  void refresh_links() { provider_.refresh_links(); }
  plainroot_ui_widget *button() const { return button_; }
  plainroot_ui_widget *first_control() const;
  static void draw_icon(render::Canvas2D &canvas, float x, float y, render::Color color);

 private:
  void copy_addresses();
  int draw_traffic(const plainroot_ui_rect_v1 &bounds, plainroot_render_command_list_v2 *commands) const;
  plainroot_toolkit_application *app_;
  NetworkProvider &provider_;
  const NetworkTraffic &traffic_;
  plainroot_ui_widget *traffic_plot_ = nullptr;
  plainroot_ui_widget *rate_label_ = nullptr;
  std::string rate_text_;
  plainroot_ui_context *bar_context_ = nullptr;
  plainroot_ui_widget *button_ = nullptr;
  plainroot_ui_button_activated_fn open_ = nullptr;
  void *data_ = nullptr;
  plainroot_ui_context *page_context_ = nullptr;
  plainroot_ui_widget *page_ = nullptr;
  plainroot_ui_widget *status_ = nullptr;
  plainroot_ui_widget *networking_ = nullptr;
  plainroot_ui_widget *wifi_ = nullptr;
  plainroot_ui_widget *copy_ = nullptr;
  plainroot_ui_widget *error_ = nullptr;
  std::vector<plainroot_ui_widget *> address_rows_;
  bool compact_ = false;
  bool syncing_ = false;
};

} // namespace plainroot::panel
