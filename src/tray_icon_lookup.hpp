#ifndef PLAINROOT_PANEL_TRAY_ICON_LOOKUP_HPP
#define PLAINROOT_PANEL_TRAY_ICON_LOOKUP_HPP

#include "status_notifier_host.hpp"

namespace plainroot::panel {

enum class TrayPixelFormat { rgba, argb };
TrayIcon copy_tray_pixels(uint32_t width, uint32_t height, const uint8_t *pixels,
                          size_t stride, TrayPixelFormat format);
std::shared_ptr<const TrayIcon> load_tray_icon(const TrayItem &item);

}  // namespace plainroot::panel

#endif
