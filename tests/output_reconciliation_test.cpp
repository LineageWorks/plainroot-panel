#include "panel_outputs.hpp"

#include <array>
#include <cstdio>
#include <filesystem>
#include <vector>

namespace {

bool require(bool condition, const char *message) {
  if (!condition) std::fprintf(stderr, "%s\n", message);
  return condition;
}

plainroot_toolkit_output_v1 output(uint64_t id, const char *name) {
  plainroot_toolkit_output_v1 result{};
  result.struct_size = sizeof(result);
  result.output_id = id;
  result.width_logical = 1280;
  result.height_logical = 720;
  result.scale = 1;
  std::snprintf(result.name, sizeof(result.name), "%s", name);
  return result;
}

struct Surface {
  Surface(const plainroot_toolkit_output_v1 &snapshot, std::vector<uint64_t> &removed)
      : snapshot(snapshot), removed(removed) {}
  ~Surface() { removed.push_back(snapshot.output_id); }

  plainroot_toolkit_output_v1 snapshot;
  std::vector<uint64_t> &removed;
};

}  // namespace

int main(int argc, char **argv) {
  if (argc != 2) return 1;
  plainroot::panel::PanelConfiguration configuration;
  std::string error;
  const auto legacy = std::filesystem::path(argv[1]) / "legacy.lua";
  if (!require(plainroot::panel::load_configuration(legacy.string(), &configuration, &error),
               "load overlapping legacy output filters"))
    return 1;

  std::vector<uint64_t> created;
  std::vector<uint64_t> removed;
  removed.reserve(5);
  std::map<uint64_t, std::unique_ptr<Surface>> surfaces;
  uint64_t unavailable = 0;
  const auto reconcile = [&](std::span<const plainroot_toolkit_output_v1> outputs) {
    return plainroot::panel::reconcile_output_surfaces(
        configuration, outputs, surfaces,
        [&](const auto &snapshot) -> std::unique_ptr<Surface> {
          if (snapshot.output_id == unavailable) return nullptr;
          created.push_back(snapshot.output_id);
          return std::make_unique<Surface>(snapshot, removed);
        },
        [](Surface &surface, const auto &snapshot) { surface.snapshot = snapshot; });
  };

  const auto ignored = output(10, "DP-2");
  const auto first = output(20, "eDP-1");
  const auto second = output(30, "HDMI-A-1");
  if (!require(reconcile({}) && reconcile(std::array{ignored}) &&
                   surfaces.empty() && created.empty(),
               "startup waits with no eligible outputs") ||
      !require(reconcile(std::array{ignored, first, first}) &&
                   surfaces.size() == 1 && created == std::vector<uint64_t>{20},
               "hotplug creates one surface per eligible ID"))
    return 1;

  const auto *first_surface = surfaces.at(20).get();
  unavailable = 30;
  if (!require(!reconcile(std::array{first, second}) && surfaces.size() == 1 &&
                   surfaces.at(20).get() == first_surface && removed.empty(),
               "a failed creation leaves the existing output intact"))
    return 1;

  auto scaled = first;
  scaled.x = -640;
  scaled.height_logical = 360;
  scaled.scale = 2;
  unavailable = 0;
  if (!require(reconcile(std::array{second, scaled}) && surfaces.size() == 2 &&
                   created == std::vector<uint64_t>{20, 30} &&
                   surfaces.at(20).get() == first_surface &&
                   first_surface->snapshot.x == -640 &&
                   first_surface->snapshot.height_logical == 360 &&
                   first_surface->snapshot.scale == 2,
               "retry and scale changes retain the mapped surface") ||
      !require(reconcile(std::array{second}) && surfaces.size() == 1 &&
                   removed == std::vector<uint64_t>{20},
               "removing one output keeps the other surface mapped") ||
      !require(reconcile(std::array{ignored}) && surfaces.empty() &&
                   removed == std::vector<uint64_t>{20, 30},
               "removing the last eligible output clears every surface"))
    return 1;

  const auto reconnected = output(40, "eDP-1");
  return require(reconcile(std::array{ignored, reconnected}) &&
                     reconcile(std::array{reconnected, ignored}) &&
                     surfaces.size() == 1 && surfaces.contains(40) &&
                     created == std::vector<uint64_t>{20, 30, 40},
                 "reconnect creates exactly one surface with the new ID") ? 0 : 1;
}
