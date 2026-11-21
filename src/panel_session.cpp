#include "panel_session.hpp"

#include <plainroot/core/datetime.h>
#include <plainroot/i18n/i18n.h>

#include <glib-unix.h>
#include <sys/timerfd.h>
#include <unistd.h>

#include <array>
#include <cerrno>
#include <cstdio>
#include <string_view>
#include <utility>

namespace plainroot::panel {
namespace {

constexpr uint32_t kBarHeight = 36;
constexpr auto kDomain = "plainroot-panel";

const char *_(const char *message) {
  return plainroot_i18n_gettext_v1(kDomain, message);
}

plainroot_ui_context *create_context() {
  const char *language = plainroot_i18n_language_tag_v1();
  plainroot_toolkit_font_resolver_options_v1 font_options{};
  font_options.struct_size = sizeof(font_options);
  font_options.language = language;
  const auto fonts = std::unique_ptr<plainroot_toolkit_font_set,
      decltype(&plainroot_toolkit_font_set_destroy)>(
      plainroot_toolkit_font_set_create_v1(&font_options),
      plainroot_toolkit_font_set_destroy);

  plainroot_ui_theme_v3 theme{};
  theme.struct_size = sizeof(theme);
  if (!fonts || plainroot_ui_theme_default_v3(PLAINROOT_UI_THEME_DARK, &theme) !=
                    PLAINROOT_UI_RESULT_OK)
    return nullptr;

  plainroot_ui_context_options_v5 options{};
  options.struct_size = sizeof(options);
  options.base.struct_size = sizeof(options.base);
  options.base.base.struct_size = sizeof(options.base.base);
  options.base.base.base.struct_size = sizeof(options.base.base.base);
  auto &text_options = options.base.base.base.base;
  text_options.struct_size = sizeof(text_options);
  text_options.language = language;
  text_options.text_direction =
      plainroot_i18n_get_layout_direction_v1() ==
              PLAINROOT_I18N_LAYOUT_DIRECTION_RTL
          ? PLAINROOT_UI_TEXT_RTL
          : PLAINROOT_UI_TEXT_LTR;
  options.base.theme = &theme;
  return plainroot_toolkit_ui_context_create_with_fonts_v1(fonts.get(), &options);
}

std::string clock_field(unsigned value) {
  std::array<char, 24> text{};
  size_t length = 0;
  if (plainroot_i18n_format_number_for_tag_v1(nullptr, value, 2, 0, 0, 0,
          text.data(), text.size(), &length) == PLAINROOT_I18N_RESULT_OK)
    return {text.data(), length};
  std::snprintf(text.data(), text.size(), "%02u", value);
  return text.data();
}

}  // namespace

struct BarSurface {
  explicit BarSurface(plainroot_toolkit_application *app) : application(app) {}

  ~BarSurface() {
    if (window != nullptr)
      plainroot_toolkit_window_destroy(window);
    if (context != nullptr) {
      plainroot_toolkit_application_unfollow_active_theme_v1(application, context);
      plainroot_ui_context_destroy(context);
    }
  }

  bool create(const plainroot_toolkit_output_v1 &output,
              const std::string &clock_text) {
    context = create_context();
    if (context == nullptr) return false;

    const auto alignment = plainroot_ui_alignment_create_v1(
        context, PLAINROOT_UI_ALIGN_END, PLAINROOT_UI_ALIGN_CENTER, 0);
    float inset = 8;
    plainroot_ui_context_spacing_v2(context, PLAINROOT_UI_SPACE_2, &inset);
    const auto root = plainroot_ui_padding_create_v1(
        context, inset, 0, inset, 0, 0);
    clock = plainroot_ui_label_create_v1(
        context, clock_text.data(), static_cast<uint32_t>(clock_text.size()),
        PLAINROOT_UI_COLOR_ON_SURFACE_V3, 0);
    const std::string_view accessible_name = _("Local time");
    if (root == nullptr || alignment == nullptr || clock == nullptr ||
        plainroot_ui_label_set_typography_v1(clock, PLAINROOT_UI_LABEL_LABEL_MEDIUM) != PLAINROOT_UI_RESULT_OK ||
        plainroot_ui_widget_set_text_direction_v1(clock, PLAINROOT_UI_TEXT_LTR) != PLAINROOT_UI_RESULT_OK ||
        plainroot_ui_widget_set_accessible_name_v1(clock, accessible_name.data(),
          static_cast<uint32_t>(accessible_name.size())) != PLAINROOT_UI_RESULT_OK ||
        plainroot_ui_widget_add_child_v1(alignment, clock) != PLAINROOT_UI_RESULT_OK ||
        plainroot_ui_widget_add_child_v1(root, alignment) != PLAINROOT_UI_RESULT_OK ||
        plainroot_ui_context_set_root_v1(context, root) != PLAINROOT_UI_RESULT_OK)
      return false;

    plainroot_toolkit_layer_window_options_v1 options{};
    options.struct_size = sizeof(options);
    options.output_id = output.output_id;
    options.namespace_name = "org.plainroot.Panel";
    options.layer = PLAINROOT_TOOLKIT_LAYER_TOP;
    options.anchors = PLAINROOT_TOOLKIT_LAYER_ANCHOR_TOP |
                      PLAINROOT_TOOLKIT_LAYER_ANCHOR_LEFT |
                      PLAINROOT_TOOLKIT_LAYER_ANCHOR_RIGHT;
    options.height = kBarHeight;
    options.exclusive_zone = kBarHeight;
    options.keyboard_interactivity = PLAINROOT_TOOLKIT_LAYER_KEYBOARD_NONE;
    options.ui_context = context;
    if (plainroot_ui_context_theme_color_v5(
            context, PLAINROOT_UI_COLOR_SURFACE_V3, options.clear_color) !=
        PLAINROOT_UI_RESULT_OK)
      return false;
    std::array<char, 512> error{};
    if (plainroot_toolkit_window_create_layer_v1(
            application, &options, nullptr, nullptr, &window, error.data(),
            error.size()) != PLAINROOT_TOOLKIT_RESULT_OK) {
      std::fprintf(stderr, "plainroot-panel: %s: %s\n", output.name, error.data());
      return false;
    }
    return true;
  }

  void set_clock(const std::string &text) {
    if (plainroot_ui_widget_set_text_v1(
            clock, text.data(), static_cast<uint32_t>(text.size())) ==
        PLAINROOT_UI_RESULT_OK)
      plainroot_toolkit_window_request_redraw(window);
  }

  plainroot_toolkit_application *application;
  plainroot_toolkit_window *window = nullptr;
  plainroot_ui_context *context = nullptr;
  plainroot_ui_widget *clock = nullptr;
};

PanelSession::PanelSession(plainroot_toolkit_application *application,
                           const PanelConfiguration &configuration)
    : application_(application), configuration_(configuration) {}

PanelSession::~PanelSession() {
  plainroot_toolkit_application_set_outputs_changed_callback_v1(
      application_, nullptr, nullptr);
  if (clock_source_ != 0) g_source_remove(clock_source_);
  if (clock_fd_ >= 0) close(clock_fd_);
}

bool PanelSession::start() {
  clock_fd_ = timerfd_create(CLOCK_REALTIME, TFD_CLOEXEC | TFD_NONBLOCK);
  if (clock_fd_ < 0 || !update_clock() || !reconcile_outputs())
    return false;

  clock_source_ = g_unix_fd_add(
      clock_fd_, static_cast<GIOCondition>(G_IO_IN | G_IO_ERR | G_IO_HUP),
      [](int fd, GIOCondition condition, gpointer data) -> gboolean {
        auto &session = *static_cast<PanelSession *>(data);
        uint64_t expirations = 0;
        const ssize_t bytes = read(fd, &expirations, sizeof(expirations));
        if ((condition & (G_IO_ERR | G_IO_HUP)) == 0) {
          if (bytes < 0 && (errno == EAGAIN || errno == EINTR))
            return G_SOURCE_CONTINUE;
          if (bytes == sizeof(expirations) ||
              (bytes < 0 && errno == ECANCELED)) {
            try {
              if (session.update_clock()) return G_SOURCE_CONTINUE;
            } catch (...) {
            }
          }
        }
        session.clock_source_ = 0;
        session.fail();
        return G_SOURCE_REMOVE;
      }, this);

  return clock_source_ != 0 &&
         plainroot_toolkit_application_set_outputs_changed_callback_v1(
             application_,
             [](void *data, plainroot_toolkit_application *) {
               auto &session = *static_cast<PanelSession *>(data);
               if (!session.reconcile_outputs()) session.fail();
             },
             this) == PLAINROOT_TOOLKIT_RESULT_OK;
}

void PanelSession::fail() {
  failed_ = true;
  plainroot_toolkit_application_quit(application_);
}

bool PanelSession::update_clock() {
  plainroot_core_instant_v1 instant{sizeof(instant), 0, 0};
  if (plainroot_core_datetime_now_v1(&instant) != PLAINROOT_CORE_DATETIME_OK)
    return false;
  plainroot_core_time_zone *raw_zone = nullptr;
  plainroot_core_zoned_datetime_v1 local{};
  local.struct_size = sizeof(local);
  const auto zone_result = plainroot_core_time_zone_local_v1(&raw_zone);
  const auto zone = std::unique_ptr<plainroot_core_time_zone,
      decltype(&plainroot_core_time_zone_release_v1)>(
      raw_zone, plainroot_core_time_zone_release_v1);
  const bool valid_time = zone_result == PLAINROOT_CORE_DATETIME_OK &&
      plainroot_core_time_zone_to_local_v1(zone.get(), &instant, &local) ==
          PLAINROOT_CORE_DATETIME_OK;

  std::string text;
  if (valid_time)
    text = clock_field(local.local.time.hour) + ":" +
           clock_field(local.local.time.minute);
  if (text != clock_text_) {
    clock_text_ = std::move(text);
    for (const auto &[id, surface] : surfaces_) surface->set_clock(clock_text_);
  }

  const auto second = valid_time ? local.local.time.second : 0U;
  itimerspec timer{};
  timer.it_value.tv_sec = instant.unix_seconds + 60 - second;
  return timerfd_settime(clock_fd_, TFD_TIMER_ABSTIME | TFD_TIMER_CANCEL_ON_SET,
                         &timer, nullptr) == 0;
}

bool PanelSession::reconcile_outputs() {
  std::map<uint64_t, plainroot_toolkit_output_v1> eligible;
  const auto count = plainroot_toolkit_application_output_count_v1(application_);
  for (size_t index = 0; index < count; ++index) {
    plainroot_toolkit_output_v1 output{};
    output.struct_size = sizeof(output);
    if (plainroot_toolkit_application_get_output_v1(
            application_, index, &output) != PLAINROOT_TOOLKIT_RESULT_OK)
      return false;
    if (configuration_.matches(output.name))
      eligible.emplace(output.output_id, output);
  }
  std::erase_if(surfaces_, [&eligible](const auto &entry) {
    return !eligible.contains(entry.first);
  });
  for (const auto &[id, output] : eligible) {
    if (surfaces_.contains(id)) continue;
    auto surface = std::make_unique<BarSurface>(application_);
    if (!surface->create(output, clock_text_)) return false;
    surfaces_.emplace(id, std::move(surface));
  }
  return true;
}

}  // namespace plainroot::panel
