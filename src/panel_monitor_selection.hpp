#ifndef PLAINROOT_PANEL_MONITOR_SELECTION_HPP
#define PLAINROOT_PANEL_MONITOR_SELECTION_HPP

#include "panel_config.hpp"

#include <plainroot/config/config.hpp>

#include <string>
#include <string_view>

namespace plainroot::panel {

bool parse_monitor_selection(plainroot::config::ValueView value,
                             std::string_view path, bool required,
                             MonitorSelection *selection, std::string *error);

}  // namespace plainroot::panel

#endif
