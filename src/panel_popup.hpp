#ifndef PLAINROOT_PANEL_POPUP_HPP
#define PLAINROOT_PANEL_POPUP_HPP

#include <plainroot/toolkit/toolkit.h>

#include <functional>
#include <string>
#include <vector>

namespace plainroot::panel {

class PanelPopup final {
 public:
  struct Entry {
    std::string label;
    bool checked = false;
  };
  enum class Kind { workspace, tray };
  using Select = std::function<void(size_t)>;

  explicit PanelPopup(plainroot_toolkit_application *application);
  ~PanelPopup();
  bool show(Kind kind, plainroot_toolkit_window *parent, plainroot_ui_widget *anchor,
            std::vector<Entry> entries, Select select, bool radio = false);
  bool is_open(Kind kind) const { return window_ != nullptr && kind_ == kind; }
  const plainroot_ui_widget *anchor() const { return window_ != nullptr ? anchor_ : nullptr; }
  void close();
  void reposition_after_layout();

 private:
  bool geometry(plainroot_toolkit_layer_popup_position_v1 &position) const;

  struct Action {
    PanelPopup *popup;
    size_t index;
  };

  plainroot_toolkit_application *application_;
  plainroot_toolkit_window *parent_ = nullptr;
  plainroot_toolkit_window *window_ = nullptr;
  plainroot_ui_context *context_ = nullptr;
  plainroot_ui_widget *menu_ = nullptr;
  plainroot_ui_widget *anchor_ = nullptr;
  Select select_;
  std::vector<Action> actions_;
  Kind kind_ = Kind::workspace;
  uint32_t reposition_source_ = 0;
  uint32_t height_ = 0;
  bool rtl_ = false;
};

} // namespace plainroot::panel

#endif
