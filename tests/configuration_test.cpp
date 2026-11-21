#include "panel_config.hpp"

#include <cstdio>
#include <filesystem>
#include <string>

namespace {

bool require(bool condition, const char *message) {
  if (!condition) std::fprintf(stderr, "%s\n", message);
  return condition;
}

}  // namespace

int main(int argc, char **argv) {
  if (argc != 2) return 1;
  const std::filesystem::path fixtures(argv[1]);

  plainroot::panel::PanelConfiguration configuration;
  std::string error;
  const auto load = [&](const char *name) {
    return plainroot::panel::load_configuration((fixtures / name).string(),
                                                 &configuration, &error);
  };

  if (!require(configuration.matches("eDP-1"), "default includes all outputs") ||
      !require(load("legacy.lua"), "legacy configuration loads") ||
      !require(configuration.migrated_layout, "legacy migration is reported") ||
      !require(configuration.matches("eDP-1") &&
                   configuration.matches("HDMI-A-1") &&
                   configuration.matches("DP-1") &&
                   !configuration.matches("DP-2"),
               "legacy filters combine per-entry inclusion and exclusion") ||
      !require(load("monitor_filter.lua"), "current configuration loads") ||
      !require(!configuration.migrated_layout &&
                   configuration.matches("eDP-1") &&
                   !configuration.matches("DP-1") &&
                   !configuration.matches("DP-2"),
               "current configuration requires an included output") ||
      !require(!load("invalid.lua") && !error.empty(),
               "invalid filters are reported") ||
      !require(!load("missing.lua") && !error.empty(),
               "a missing explicit file is reported") ||
      !require(configuration.matches("eDP-1") &&
                   !configuration.matches("DP-1"),
               "failed loads preserve the accepted configuration"))
    return 1;
  return 0;
}
