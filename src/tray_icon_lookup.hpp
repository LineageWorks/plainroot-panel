#ifndef PLAINROOT_PANEL_TRAY_ICON_LOOKUP_HPP
#define PLAINROOT_PANEL_TRAY_ICON_LOOKUP_HPP

#include "status_notifier_host.hpp"

namespace plainroot::panel {

std::shared_ptr<const TrayIcon> load_tray_icon(const TrayItem &item);

}  // namespace plainroot::panel

#endif
