#ifndef PLAINROOT_PANEL_SETTINGS_HPP
#define PLAINROOT_PANEL_SETTINGS_HPP

#include "panel_preferences.hpp"

#include <plainroot/ui/widgets.h>

#include <array>
#include <string>
#include <vector>

namespace plainroot::panel {

class PanelSettings final {
 public:
  using Change = bool (*)(void *, const PanelPreferences &);

  plainroot_ui_widget *build(plainroot_ui_context *context, const PanelPreferences &preferences,
                             Change change, void *data);
  void reload_themes();
  void refresh(const PanelPreferences &preferences);
  void close_choices();

 private:
  enum Field { clock_format, palette, color_mode, workspace_labels, field_count };

  struct Choice;
  struct Option {
    Choice *choice = nullptr;
    size_t index = 0;
    std::string label;
    plainroot_ui_widget *widget = nullptr;
  };

  struct Choice {
    PanelSettings *owner = nullptr;
    Field field = clock_format;
    plainroot_ui_widget *button = nullptr;
    plainroot_ui_widget *menu = nullptr;
    std::vector<Option> options;
  };

  struct Theme {
    std::string id;
    std::string label;
    bool operator==(const Theme &) const = default;
  };

  static std::vector<Theme> saved_themes();
  bool add_choice(plainroot_ui_widget *page, Field field, const char *label);
  bool set_options(Choice &choice, std::vector<std::string> labels);
  void select(Field field, size_t index);
  void apply(const PanelPreferences &next);

  plainroot_ui_context *context_ = nullptr;
  const PanelPreferences *preferences_ = nullptr;
  Change change_ = nullptr;
  void *data_ = nullptr;
  bool refreshing_ = false;
  std::array<Choice, field_count> choices_;
  std::vector<Theme> themes_;
  plainroot_ui_widget *seconds_ = nullptr;
  plainroot_ui_widget *error_ = nullptr;
};

}  // namespace plainroot::panel

#endif
