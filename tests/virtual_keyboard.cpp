// Minimal virtual-keyboard client for the isolated live panel tests.
// Wire definitions follow wlroots virtual-keyboard-unstable-v1.
#include <wayland-client.h>
#include <xkbcommon/xkbcommon.h>

#include <sys/mman.h>
#include <unistd.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <linux/input-event-codes.h>
#include <string_view>

namespace {

const wl_message kKeyboardRequests[] = {
    {"keymap", "uhu", nullptr},
    {"key", "uuu", nullptr},
    {"modifiers", "uuuu", nullptr},
    {"destroy", "", nullptr},
};
const wl_interface kKeyboard{
    "zwp_virtual_keyboard_v1", 1, 4, kKeyboardRequests, 0, nullptr};
const wl_interface *kCreateTypes[] = {&wl_seat_interface, &kKeyboard};
const wl_message kManagerRequests[] = {
    {"create_virtual_keyboard", "on", kCreateTypes},
};
const wl_interface kManager{
    "zwp_virtual_keyboard_manager_v1", 1, 1, kManagerRequests, 0, nullptr};

struct Globals {
  wl_seat *seat = nullptr;
  wl_proxy *manager = nullptr;
};

bool private_display() {
  const char *root = std::getenv("XDG_RUNTIME_DIR");
  const char *expected = std::getenv("PLAINROOT_DEBUG_SESSION_RUNTIME_DIR");
  const char *display = std::getenv("WAYLAND_DISPLAY");
  if (root == nullptr || expected == nullptr || display == nullptr ||
      std::getenv("WAYLAND_SOCKET") != nullptr || std::strcmp(root, expected) != 0)
    return false;
  std::error_code error;
  const auto path = std::filesystem::canonical(std::filesystem::path(root) / display, error);
  return !error && std::filesystem::is_socket(path, error) && path.parent_path() == root;
}

const wl_registry_listener kRegistry{
    [](void *data, wl_registry *registry, uint32_t name, const char *iface, uint32_t) {
      auto &globals = *static_cast<Globals *>(data);
      if (std::strcmp(iface, wl_seat_interface.name) == 0 && globals.seat == nullptr)
        globals.seat = static_cast<wl_seat *>(wl_registry_bind(
            registry, name, &wl_seat_interface, 1));
      if (std::strcmp(iface, kManager.name) == 0)
        globals.manager = static_cast<wl_proxy *>(wl_registry_bind(
            registry, name, &kManager, 1));
    },
    [](void *, wl_registry *, uint32_t) {},
};

} // namespace

int main(int argc, char **argv) {
  if (argc < 2 || !private_display()) {
    std::fputs("virtual keyboard requires an isolated debug session\n", stderr);
    return 2;
  }
  auto *display = wl_display_connect(nullptr);
  if (display == nullptr) return 1;
  auto *registry = wl_display_get_registry(display);
  Globals globals;
  wl_registry_add_listener(registry, &kRegistry, &globals);
  if (wl_display_roundtrip(display) < 0 || globals.seat == nullptr ||
      globals.manager == nullptr)
    return 1;
  auto *keyboard = wl_proxy_marshal_flags(globals.manager, 0, &kKeyboard, 1,
                                          0, globals.seat, nullptr);
  auto *context = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
  const xkb_rule_names names{nullptr, nullptr, "us", nullptr, nullptr};
  auto *map = xkb_keymap_new_from_names(context, &names, XKB_KEYMAP_COMPILE_NO_FLAGS);
  const auto shift_index = xkb_keymap_mod_get_index(map, XKB_MOD_NAME_SHIFT);
  const auto control_index = xkb_keymap_mod_get_index(map, XKB_MOD_NAME_CTRL);
  char *text = xkb_keymap_get_as_string(map, XKB_KEYMAP_FORMAT_TEXT_V1);
  const uint32_t bytes = std::strlen(text) + 1;
  const int fd = memfd_create("plainroot-virtual-keymap", MFD_CLOEXEC);
  if (fd < 0 || write(fd, text, bytes) != bytes) return 1;
  wl_proxy_marshal_flags(keyboard, 0, nullptr, 1, 0, 1U, fd, bytes);
  close(fd);
  std::free(text);
  xkb_keymap_unref(map);
  xkb_context_unref(context);

  for (int index = 1; index < argc; ++index) {
    const std::string_view key(argv[index]);
    const uint32_t code = key == "down" ? KEY_DOWN : key == "up" ? KEY_UP
        : key == "left" ? KEY_LEFT : key == "right" ? KEY_RIGHT
        : key == "enter" ? KEY_ENTER : key == "escape" ? KEY_ESC
        : key == "tab" || key == "shift-tab" ? KEY_TAB
        : key == "f8" ? KEY_F8 : key == "f2" ? KEY_F2 : key == "home" ? KEY_HOME
        : key == "end" ? KEY_END : key == "delete" ? KEY_DELETE
        : key == "shift-f10" ? KEY_F10 : key == "ctrl-a" ? KEY_A
        : key == "+" ? KEY_EQUAL : key == "-" ? KEY_MINUS : key == "m" ? KEY_M
        : key == "0" ? KEY_0
        : key.size() == 1 && key[0] >= '1' && key[0] <= '9' ? KEY_1 + key[0] - '1' : 0;
    if (code == 0) return 2;
    const auto millis = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
    const bool modified = key == "+" || key == "shift-tab" || key == "shift-f10" || key == "ctrl-a";
    if (modified) {
      const auto modifier = key == "ctrl-a" ? control_index : shift_index;
      if (modifier >= 32) return 2;
      wl_proxy_marshal_flags(keyboard, 2, nullptr, 1, 0, 1U << modifier, 0U, 0U, 0U);
    }
    wl_proxy_marshal_flags(keyboard, 1, nullptr, 1, 0, uint32_t(millis), code, 1U);
    wl_proxy_marshal_flags(keyboard, 1, nullptr, 1, 0, uint32_t(millis), code, 0U);
    if (modified)
      wl_proxy_marshal_flags(keyboard, 2, nullptr, 1, 0, 0U, 0U, 0U, 0U);
    if (wl_display_roundtrip(display) < 0) return 1;
  }
  wl_proxy_marshal_flags(keyboard, 3, nullptr, 1, WL_MARSHAL_FLAG_DESTROY);
  wl_proxy_destroy(globals.manager);
  wl_seat_destroy(globals.seat);
  wl_registry_destroy(registry);
  wl_display_roundtrip(display);
  wl_display_disconnect(display);
  return 0;
}
