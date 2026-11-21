#include "status_notifier_watcher.hpp"

int main() {
  auto *loop = g_main_loop_new(nullptr, false);
  {
    plainroot::panel::StatusNotifierWatcher watcher;
    watcher.start();
    g_timeout_add_seconds(18, [](gpointer data) -> gboolean {
      g_main_loop_quit(static_cast<GMainLoop *>(data));
      return G_SOURCE_REMOVE;
    }, loop);
    g_main_loop_run(loop);
  }
  g_main_loop_unref(loop);
}
