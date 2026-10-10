#include <lattice/toolkit/toolkit.h>

#include "panel_config.hpp"
#include "panel_placement.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <filesystem>
#include <string>
#include <string_view>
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
      std::fprintf(stderr, "lattice-panel: unknown or incomplete option: %s\n",
                   argv[index]);
      return ArgumentResult::kError;
    }
    *config_path = argv[++index];
    *explicit_config = true;
  }
  return ArgumentResult::kOk;
}

void print_usage() {
  std::puts("Usage: lattice-panel [--config PATH]");
  std::puts("Default: $XDG_CONFIG_HOME/lattice-panel/config.lua");
  std::puts("Fallback: $HOME/.config/lattice-panel/config.lua");
  std::puts("System config: /etc/lattice/panels.lua");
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
  lattice::panel::PanelConfiguration configuration;
  if (!explicit_config) {
    const std::vector<std::string> candidates = {
        lattice::panel::default_config_path(),
        "/etc/lattice/panels.lua",
    };
    for (const auto &candidate : candidates) {
      if (candidate.empty()) continue;
      std::error_code filesystem_error;
      const bool exists = std::filesystem::exists(candidate, filesystem_error);
      if (filesystem_error) {
        std::fprintf(stderr,
                     "lattice-panel: unable to inspect config file %s: %s\n",
                     candidate.c_str(), filesystem_error.message().c_str());
        return 1;
      }
      if (exists) {
        config_path = candidate;
        break;
      }
    }
  }
  if (explicit_config || !config_path.empty()) {
    std::string error;
    if (!lattice::panel::load_configuration(config_path, &configuration,
                                            &error)) {
      std::fprintf(stderr, "lattice-panel: config %s: %s\n",
                   config_path.c_str(), error.c_str());
      return 1;
    }
  } else {
    lattice::panel::PanelDefinition panel;
    panel.id = "main";
    panel.monitors.all = true;
    panel.background = "#000000";
    configuration.panels.push_back(std::move(panel));
  }

  char error[512]{};
  lattice_toolkit_application_options_v1 application_options{};
  application_options.struct_size = sizeof(application_options);
  auto *application = lattice_toolkit_application_create_v1(
      &application_options, error, sizeof(error));
  if (application == nullptr) {
    std::fprintf(stderr, "lattice-panel: %s\n", error);
    return 1;
  }

  const size_t output_count =
      lattice_toolkit_application_output_count_v1(application);
  if (output_count == 0) {
    std::fprintf(stderr, "lattice-panel: no Wayland outputs are available\n");
    lattice_toolkit_application_destroy(application);
    return 1;
  }

  std::vector<lattice_toolkit_output_v1> outputs(output_count);
  for (size_t index = 0; index < output_count; ++index) {
    auto &output = outputs[index];
    output.struct_size = sizeof(output);
    if (lattice_toolkit_application_get_output_v1(application, index,
                                                  &output) !=
        LATTICE_TOOLKIT_RESULT_OK) {
      std::fprintf(stderr, "lattice-panel: unable to read output %zu\n", index);
      lattice_toolkit_application_destroy(application);
      return 1;
    }
  }

  std::vector<lattice_toolkit_window *> panels;
  panels.reserve(output_count * configuration.panels.size());
  for (const auto &definition : configuration.panels) {
    for (const auto &monitor_name : definition.monitors.names) {
      const auto target = std::find_if(
          outputs.begin(), outputs.end(), [&monitor_name](const auto &output) {
            return monitor_name == output.name;
          });
      if (target == outputs.end())
        std::fprintf(stderr,
                     "lattice-panel: panel %s targets disconnected monitor %s; skipping\n",
                     definition.id.c_str(), monitor_name.c_str());
    }
  }
  for (const auto &output : outputs) {
    std::array<uint32_t, 4> edge_offsets{};
    for (const auto &definition : configuration.panels) {
      if (!definition.monitors.matches(output.name) ||
          definition.deny_monitors.matches(output.name))
        continue;

      const auto placement = lattice::panel::make_panel_placement(
          definition.anchor, definition.direction, edge_offsets);
      const std::string namespace_name = "org.lattice.Panel." + definition.id;
      lattice_toolkit_layer_window_options_v1 panel_options{};
      panel_options.struct_size = sizeof(panel_options);
      panel_options.output_id = output.output_id;
      panel_options.namespace_name = namespace_name.c_str();
      panel_options.layer = LATTICE_TOOLKIT_LAYER_TOP;
      panel_options.anchors = placement.anchors;
      panel_options.width = placement.width;
      panel_options.height = placement.height;
      std::copy(placement.margins.begin(), placement.margins.end(),
                panel_options.margins);
      panel_options.exclusive_zone = placement.exclusive_zone;
      panel_options.keyboard_interactivity =
          LATTICE_TOOLKIT_LAYER_KEYBOARD_NONE;
      std::copy(definition.clear_color.begin(), definition.clear_color.end(),
                panel_options.clear_color);

      lattice_toolkit_window *panel = nullptr;
      if (lattice_toolkit_window_create_layer_v1(
              application, &panel_options, nullptr, nullptr, &panel, error,
              sizeof(error)) != LATTICE_TOOLKIT_RESULT_OK) {
        std::fprintf(stderr, "lattice-panel: panel %s on %s: %s\n",
                     definition.id.c_str(), output.name, error);
        for (auto *created : panels)
          lattice_toolkit_window_destroy(created);
        lattice_toolkit_application_destroy(application);
        return 1;
      }
      panels.push_back(panel);
      edge_offsets[placement.edge_index] +=
          lattice::panel::kPanelThickness;
    }
  }
  if (panels.empty()) {
    std::fprintf(stderr,
                 "lattice-panel: no configured panels match connected outputs\n");
    lattice_toolkit_application_destroy(application);
    return 1;
  }

  const auto result = lattice_toolkit_application_run_v1(
      application, error, sizeof(error));
  if (result != LATTICE_TOOLKIT_RESULT_OK)
    std::fprintf(stderr, "lattice-panel: %s\n", error);
  for (auto *panel : panels) lattice_toolkit_window_destroy(panel);
  lattice_toolkit_application_destroy(application);
  return result == LATTICE_TOOLKIT_RESULT_OK ? 0 : 1;
}
