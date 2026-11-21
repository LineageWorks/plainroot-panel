#ifndef PLAINROOT_PANEL_SESSION_ACTIONS_HPP
#define PLAINROOT_PANEL_SESSION_ACTIONS_HPP

#include "dbus_connection.hpp"

#include <sys/types.h>

namespace plainroot::panel {

enum class SessionAction;

class SessionActions final {
 public:
  void run(SessionAction action, pid_t compositor_pid);

 private:
  DbusConnection bus_;
};

}  // namespace plainroot::panel

#endif
