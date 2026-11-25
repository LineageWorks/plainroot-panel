#ifndef PLAINROOT_PANEL_POPUP_HPP
#define PLAINROOT_PANEL_POPUP_HPP

#include <plainroot/toolkit/toolkit.h>

#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace plainroot::panel {

bool panel_popup_position(plainroot_toolkit_window *parent, const plainroot_ui_widget *widget,
                          uint32_t width, uint32_t height, bool align_right,
                          plainroot_toolkit_layer_popup_position_v1 &position);

class PanelPopup final {
 public:
  struct Entry {
    std::string label;
    bool checked = false;
    bool radio = false;
    bool enabled = true;
    bool separator = false;
    bool keep_open = false;
    bool checkmark = false;
  };
  enum class Kind { workspace, tray };
  using Select = std::function<void(size_t)>;
  using Dismissed = std::function<void()>;

  explicit PanelPopup(plainroot_toolkit_application *application);
  ~PanelPopup();
  bool prepare(const plainroot_toolkit_font_set *fonts = nullptr);
  bool show(Kind kind, plainroot_toolkit_window *parent, plainroot_ui_widget *anchor,
            std::vector<Entry> entries, Select select, bool radio = false,
            Select context_menu = {});
  bool replace(std::vector<Entry> entries, Select select);
  void set_dismissed(Dismissed dismissed) { dismissed_ = std::move(dismissed); }
  bool is_open(Kind kind) const { return window_ != nullptr && kind_ == kind; }
  const plainroot_ui_widget *anchor() const { return window_ != nullptr ? anchor_ : nullptr; }
  void close();
  void reposition_after_layout();

 private:
  bool geometry(plainroot_toolkit_layer_popup_position_v1 &position) const;
  bool build_entries(const std::vector<Entry> &entries, bool radio);
  void apply_replacement();
  static uint32_t on_context_menu(void *data, plainroot_toolkit_window *,
                                  uint32_t keyboard, float x, float y);

  struct Action {
    PanelPopup *popup;
    size_t index;
    plainroot_ui_widget *widget = nullptr;
    bool keep_open = false;
  };

  plainroot_toolkit_application *application_;
  plainroot_toolkit_window *parent_ = nullptr;
  plainroot_toolkit_window *window_ = nullptr;
  plainroot_ui_context *context_ = nullptr;
  plainroot_ui_widget *menu_ = nullptr;
  plainroot_ui_widget *anchor_ = nullptr;
  Select select_;
  Select context_menu_;
  Dismissed dismissed_;
  std::vector<Action> actions_;
  std::vector<Entry> pending_entries_;
  Select pending_select_;
  Kind kind_ = Kind::workspace;
  uint32_t replace_source_ = 0;
  uint32_t reposition_source_ = 0;
  uint32_t height_ = 0;
  bool rtl_ = false;
};

} // namespace plainroot::panel

#endif
