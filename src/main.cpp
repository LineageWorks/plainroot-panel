#include <plainroot/toolkit/toolkit.h>
#include <plainroot/i18n/i18n.h>
#include <plainroot/core/filesystem.hpp>

#include "panel_config.hpp"
#include "panel_placement.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace {

enum class ArgumentResult {
  kOk,
  kHelp,
  kError,
};

ArgumentResult parse_arguments(int argc, char **argv, std::string *config_path,
                               bool *explicit_config) {
  if (config_path == nullptr || explicit_config == nullptr)
    return ArgumentResult::kError;
  for (int index = 1; index < argc; ++index) {
    const std::string_view argument(argv[index]);
    if (argument == "--help" || argument == "-h")
      return ArgumentResult::kHelp;
    if (argument != "--config" || index + 1 >= argc) {
      std::fprintf(stderr, "plainroot-panel: unknown or incomplete option: %s\n",
                   argv[index]);
      return ArgumentResult::kError;
    }
    *config_path = argv[++index];
    *explicit_config = true;
  }
  return ArgumentResult::kOk;
}

void print_usage() {
  std::puts("Usage: plainroot-panel [--config PATH]");
  std::puts("Default: $XDG_CONFIG_HOME/plainroot/panel/config.lua");
  std::puts("Fallback: $HOME/.config/plainroot/panel/config.lua");
  std::puts("System config: /etc/plainroot/panels.lua");
}

}  // namespace

int main(int argc, char **argv) {
  std::string config_path;
  bool explicit_config = false;
  const auto argument_result =
      parse_arguments(argc, argv, &config_path, &explicit_config);
  if (argument_result == ArgumentResult::kHelp) {
    print_usage();
    return 0;
  }
  if (argument_result == ArgumentResult::kError) {
    print_usage();
    return 2;
  }
  plainroot_i18n_options_v1 i18n_options{};
  i18n_options.struct_size = sizeof(i18n_options);
  i18n_options.fallback_language_tag = "en-US";
  char error[512]{};
  if (plainroot_i18n_initialize_v1(&i18n_options, error, sizeof(error)) !=
      PLAINROOT_I18N_RESULT_OK) {
    std::fprintf(stderr, "plainroot-panel: unable to initialize locale: %s\n",
                 error);
    return 1;
  }
  const auto direction = plainroot_i18n_get_layout_direction_v1() ==
                                 PLAINROOT_I18N_LAYOUT_DIRECTION_RTL
                             ? plainroot::panel::LayoutDirection::kRtl
                             : plainroot::panel::LayoutDirection::kLtr;
  plainroot::panel::PanelConfiguration configuration;
  if (!explicit_config) {
    const std::vector<std::string> candidates = {
        plainroot::panel::default_config_path(),
        "/etc/plainroot/panels.lua",
    };
    for (const auto &candidate : candidates) {
      if (candidate.empty()) continue;
      plainroot::core::filesystem::Metadata metadata;
      int32_t native_error = 0;
      const auto stat_result = plainroot::core::filesystem::stat(
          candidate, metadata, true, &native_error);
      if (stat_result == PLAINROOT_CORE_FS_NOT_FOUND) continue;
      if (stat_result != PLAINROOT_CORE_FS_OK) {
        const auto filesystem_error = std::error_code(
            native_error, std::generic_category());
        const auto error_message = native_error != 0
                                       ? filesystem_error.message()
                                       : "unable to inspect config path";
        std::fprintf(stderr,
                     "plainroot-panel: unable to inspect config file %s: %s\n",
                     candidate.c_str(), error_message.c_str());
        return 1;
      }
      config_path = candidate;
      break;
    }
  }
  if (explicit_config || !config_path.empty()) {
    std::string config_error;
    if (!plainroot::panel::load_configuration(config_path, &configuration,
                                             &config_error, direction)) {
      std::fprintf(stderr, "plainroot-panel: config %s: %s\n",
                   config_path.c_str(), config_error.c_str());
      return 1;
    }
  } else {
    plainroot::panel::PanelDefinition panel;
    panel.id = "main";
    panel.monitors.all = true;
    panel.direction = direction;
    panel.background = "#000000";
    configuration.panels.push_back(std::move(panel));
  }

  error[0] = '\0';
  plainroot_toolkit_application_options_v1 application_options{};
  application_options.struct_size = sizeof(application_options);
  auto *application = plainroot_toolkit_application_create_v1(
      &application_options, error, sizeof(error));
  if (application == nullptr) {
    std::fprintf(stderr, "plainroot-panel: %s\n", error);
    return 1;
  }

  const size_t output_count =
      plainroot_toolkit_application_output_count_v1(application);
  if (output_count == 0) {
    std::fprintf(stderr, "plainroot-panel: no Wayland outputs are available\n");
    plainroot_toolkit_application_destroy(application);
    return 1;
  }

  std::vector<plainroot_toolkit_output_v1> outputs(output_count);
  for (size_t index = 0; index < output_count; ++index) {
    auto &output = outputs[index];
    output.struct_size = sizeof(output);
    if (plainroot_toolkit_application_get_output_v1(application, index,
                                                  &output) !=
        PLAINROOT_TOOLKIT_RESULT_OK) {
      std::fprintf(stderr, "plainroot-panel: unable to read output %zu\n", index);
      plainroot_toolkit_application_destroy(application);
      return 1;
    }
  }

  std::vector<plainroot_toolkit_window *> panels;
  panels.reserve(output_count * configuration.panels.size());
  for (const auto &definition : configuration.panels) {
    for (const auto &monitor_name : definition.monitors.names) {
      const auto target = std::find_if(
          outputs.begin(), outputs.end(), [&monitor_name](const auto &output) {
            return monitor_name == output.name;
          });
      if (target == outputs.end())
        std::fprintf(stderr,
                     "plainroot-panel: panel %s targets disconnected monitor %s; skipping\n",
                     definition.id.c_str(), monitor_name.c_str());
    }
  }
  for (const auto &output : outputs) {
    std::array<uint32_t, 4> edge_offsets{};
    for (const auto &definition : configuration.panels) {
      if (!definition.monitors.matches(output.name) ||
          definition.deny_monitors.matches(output.name))
        continue;

      const auto placement = plainroot::panel::make_panel_placement(
          definition.anchor, definition.direction, edge_offsets);
      const std::string namespace_name = "org.plainroot.Panel." + definition.id;
      plainroot_toolkit_layer_window_options_v1 panel_options{};
      panel_options.struct_size = sizeof(panel_options);
      panel_options.output_id = output.output_id;
      panel_options.namespace_name = namespace_name.c_str();
      panel_options.layer = PLAINROOT_TOOLKIT_LAYER_TOP;
      panel_options.anchors = placement.anchors;
      panel_options.width = placement.width;
      panel_options.height = placement.height;
      std::copy(placement.margins.begin(), placement.margins.end(),
                panel_options.margins);
      panel_options.exclusive_zone = placement.exclusive_zone;
      panel_options.keyboard_interactivity =
          PLAINROOT_TOOLKIT_LAYER_KEYBOARD_NONE;
      std::copy(definition.clear_color.begin(), definition.clear_color.end(),
                panel_options.clear_color);

      plainroot_toolkit_window *panel = nullptr;
      if (plainroot_toolkit_window_create_layer_v1(
              application, &panel_options, nullptr, nullptr, &panel, error,
              sizeof(error)) != PLAINROOT_TOOLKIT_RESULT_OK) {
        std::fprintf(stderr, "plainroot-panel: panel %s on %s: %s\n",
                     definition.id.c_str(), output.name, error);
        for (auto *created : panels)
          plainroot_toolkit_window_destroy(created);
        plainroot_toolkit_application_destroy(application);
        return 1;
      }
      panels.push_back(panel);
      edge_offsets[placement.edge_index] +=
          plainroot::panel::kPanelThickness;
    }
  }
  if (panels.empty()) {
    std::fprintf(stderr,
                 "plainroot-panel: no configured panels match connected outputs\n");
    plainroot_toolkit_application_destroy(application);
    return 1;
  }

  const auto result = plainroot_toolkit_application_run_v1(
      application, error, sizeof(error));
  if (result != PLAINROOT_TOOLKIT_RESULT_OK)
    std::fprintf(stderr, "plainroot-panel: %s\n", error);
  for (auto *panel : panels) plainroot_toolkit_window_destroy(panel);
  plainroot_toolkit_application_destroy(application);
  return result == PLAINROOT_TOOLKIT_RESULT_OK ? 0 : 1;
}
