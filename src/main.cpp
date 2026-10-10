#include <lattice/toolkit/toolkit.h>

#include <cstdio>
#include <vector>

int main() {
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

  std::vector<lattice_toolkit_window *> panels;
  panels.reserve(output_count);
  for (size_t index = 0; index < output_count; ++index) {
    lattice_toolkit_output_v1 output{};
    output.struct_size = sizeof(output);
    if (lattice_toolkit_application_get_output_v1(application, index,
                                                  &output) !=
        LATTICE_TOOLKIT_RESULT_OK) {
      std::fprintf(stderr, "lattice-panel: unable to read output %zu\n", index);
      for (auto *panel : panels) lattice_toolkit_window_destroy(panel);
      lattice_toolkit_application_destroy(application);
      return 1;
    }

    lattice_toolkit_layer_window_options_v1 panel_options{};
    panel_options.struct_size = sizeof(panel_options);
    panel_options.output_id = output.output_id;
    panel_options.namespace_name = "org.lattice.Panel";
    panel_options.layer = LATTICE_TOOLKIT_LAYER_TOP;
    panel_options.anchors = LATTICE_TOOLKIT_LAYER_ANCHOR_TOP |
                            LATTICE_TOOLKIT_LAYER_ANCHOR_LEFT |
                            LATTICE_TOOLKIT_LAYER_ANCHOR_RIGHT;
    panel_options.height = 36;
    panel_options.exclusive_zone = 36;
    panel_options.keyboard_interactivity = LATTICE_TOOLKIT_LAYER_KEYBOARD_NONE;
    panel_options.clear_color[0] = 0.0F;
    panel_options.clear_color[1] = 0.0F;
    panel_options.clear_color[2] = 0.0F;
    panel_options.clear_color[3] = 1.0F;

    lattice_toolkit_window *panel = nullptr;
    if (lattice_toolkit_window_create_layer_v1(
            application, &panel_options, nullptr, nullptr, &panel, error,
            sizeof(error)) != LATTICE_TOOLKIT_RESULT_OK) {
      std::fprintf(stderr, "lattice-panel: output %s: %s\n", output.name,
                   error);
      for (auto *created : panels) lattice_toolkit_window_destroy(created);
      lattice_toolkit_application_destroy(application);
      return 1;
    }
    panels.push_back(panel);
  }

  const auto result = lattice_toolkit_application_run_v1(
      application, error, sizeof(error));
  if (result != LATTICE_TOOLKIT_RESULT_OK)
    std::fprintf(stderr, "lattice-panel: %s\n", error);
  for (auto *panel : panels) lattice_toolkit_window_destroy(panel);
  lattice_toolkit_application_destroy(application);
  return result == LATTICE_TOOLKIT_RESULT_OK ? 0 : 1;
}
