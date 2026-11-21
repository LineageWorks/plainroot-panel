#include "panel_config.hpp"
#include "panel_control.hpp"
#include "panel_session.hpp"

#include <plainroot/core/filesystem.hpp>
#include <plainroot/i18n/i18n.h>
#include <plainroot/toolkit/toolkit.h>

#include <array>
#include <cerrno>
#include <cstdio>
#include <memory>
#include <string>
#include <string_view>
#include <system_error>

namespace {

constexpr auto kDomain = "plainroot-panel";

const char *_(const char *message) {
  return plainroot_i18n_gettext_v1(kDomain, message);
}

void report(const char *message, const char *detail = nullptr) {
  std::fprintf(stderr, "plainroot-panel: %s", message);
  if (detail != nullptr && detail[0] != '\0')
    std::fprintf(stderr, ": %s", detail);
  std::fputc('\n', stderr);
}

void print_usage() {
  std::puts(_("Usage: plainroot-panel [--config PATH] | --focus [OUTPUT]"));
  std::puts(_("Use --focus to enter the running status bar. Press Escape to return to the previous app."));
}

bool locate_configuration(std::string &path) {
  const std::array candidates{plainroot::panel::default_config_path(),
                              std::string("/etc/plainroot/panels.lua")};
  for (const auto &candidate : candidates) {
    if (candidate.empty()) continue;
    plainroot::core::filesystem::Metadata metadata;
    int32_t native_error = 0;
    const auto result = plainroot::core::filesystem::stat(
        candidate, metadata, true, &native_error);
    if (result == PLAINROOT_CORE_FS_NOT_FOUND) continue;
    if (result != PLAINROOT_CORE_FS_OK) {
      report(_("Unable to inspect the configuration file."), candidate.c_str());
      if (native_error != 0)
        std::fprintf(stderr, "%s\n", std::error_code(
            native_error, std::generic_category()).message().c_str());
      return false;
    }
    path = candidate;
    break;
  }
  return true;
}

}  // namespace

int main(int argc, char **argv) {
  plainroot_i18n_options_v1 i18n_options{};
  i18n_options.struct_size = sizeof(i18n_options);
  i18n_options.fallback_language_tag = "en-US";
  std::array<char, 512> error{};
  if (plainroot_i18n_initialize_v1(&i18n_options, error.data(), error.size()) !=
          PLAINROOT_I18N_RESULT_OK ||
      plainroot_i18n_bind_domain_v1(kDomain, nullptr, error.data(),
                                   error.size()) != PLAINROOT_I18N_RESULT_OK) {
    report(_("Unable to initialize localization."), error.data());
    return 1;
  }

  if (argc >= 2 && std::string_view(argv[1]) == "--focus") {
    if (argc > 3 || (argc == 3 && std::string_view(argv[2]).starts_with("--"))) {
      print_usage();
      return 2;
    }
    const int result = plainroot::panel::request_panel_focus(argc == 3 ? argv[2] : "");
    if (result >= 0) return 0;
    report(result == -ENODEV || result == -ENODATA || result == -EAGAIN
        ? _("No matching status bar with keyboard controls is ready.")
        : _("Unable to contact the running status bar."));
    return 1;
  }

  std::string config_path;
  bool explicit_config = false;
  for (int index = 1; index < argc; ++index) {
    const std::string_view argument(argv[index]);
    if (argument == "--help" || argument == "-h") {
      print_usage();
      return 0;
    }
    if (argument != "--config" || index + 1 >= argc) {
      report(_("Unknown or incomplete option."), argv[index]);
      print_usage();
      return 2;
    }
    config_path = argv[++index];
    explicit_config = true;
  }

  if (!explicit_config && !locate_configuration(config_path)) return 1;

  plainroot::panel::PanelConfiguration configuration;
  if (explicit_config || !config_path.empty()) {
    std::string config_error;
    if (!plainroot::panel::load_configuration(config_path, &configuration,
                                             &config_error)) {
      report(_("Unable to load the configuration file."), config_path.c_str());
      std::fprintf(stderr, "%s\n", config_error.c_str());
      return 1;
    }
    if (configuration.migrated_layout)
      report(_("Legacy panel settings now contribute only their monitor filters. Each selected monitor gets one themed top bar."));
  }

  plainroot_toolkit_application_options_v1 application_options{};
  application_options.struct_size = sizeof(application_options);
  application_options.flags = PLAINROOT_TOOLKIT_APPLICATION_KEEP_ALIVE;
  const auto application = std::unique_ptr<plainroot_toolkit_application,
      decltype(&plainroot_toolkit_application_destroy)>(
      plainroot_toolkit_application_create_v1(&application_options,
                                              error.data(), error.size()),
      plainroot_toolkit_application_destroy);
  if (!application) {
    report(_("Unable to connect the status bar to the display."), error.data());
    return 1;
  }

  plainroot::panel::PanelSession session(application.get(), configuration);
  if (!session.start()) {
    report(_("Unable to initialize the status bar."));
    return 1;
  }
  const auto result = plainroot_toolkit_application_run_v1(
      application.get(), error.data(), error.size());
  if (result != PLAINROOT_TOOLKIT_RESULT_OK || session.failed()) {
    report(_("The status bar stopped unexpectedly."), error.data());
    return 1;
  }
  return 0;
}
