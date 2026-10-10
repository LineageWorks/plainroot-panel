#ifndef LATTICE_PANEL_MONITOR_SELECTION_HPP
#define LATTICE_PANEL_MONITOR_SELECTION_HPP

#include "panel_config.hpp"

#include <lattice/config/config.hpp>

#include <string>
#include <string_view>

namespace lattice::panel {

bool parse_monitor_selection(lattice::config::ValueView value,
                             std::string_view path, bool required,
                             MonitorSelection *selection, std::string *error);

}  // namespace lattice::panel

#endif
