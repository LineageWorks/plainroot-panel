#include <plainroot/wayland/wayland.h>

#include <poll.h>
#include <sys/mman.h>
#include <unistd.h>
#include <wayland-client.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <string>

namespace {

constexpr int kWidth = 320;
constexpr int kHeight = 160;
constexpr int kStride = kWidth * 4;
constexpr int kSize = kStride * kHeight;

const wl_registry_listener registry_listener = {
    [](void *data, wl_registry *registry, uint32_t name, const char *interface,
       uint32_t) {
      if (std::strcmp(interface, wl_shm_interface.name) == 0)
        *static_cast<wl_shm **>(data) = static_cast<wl_shm *>(
            wl_registry_bind(registry, name, &wl_shm_interface, 1));
    },
    [](void *, wl_registry *, uint32_t) {},
};

}  // namespace

int main(int argc, char **argv) {
  const bool report_keys = argc == 2 && std::strcmp(argv[1], "--report-keys") == 0;
  const bool read_clipboard = argc == 2 && std::strcmp(argv[1], "--read-clipboard") == 0;
  char error[512]{};
  plainroot_wayland_display *display = nullptr;
  const plainroot_wayland_display_options_v1 display_options{
      sizeof(display_options), nullptr};
  if (!plainroot_wayland_display_create(&display_options, &display,
                                       error, sizeof(error))) {
    std::fprintf(stderr, "%s\n", error);
    return 1;
  }

  auto *connection = static_cast<wl_display *>(
      plainroot_wayland_display_native_handle(display));
  auto *registry = wl_display_get_registry(connection);
  wl_shm *shm = nullptr;
  wl_registry_add_listener(registry, &registry_listener, &shm);
  if (wl_display_roundtrip(connection) < 0 || shm == nullptr) return 1;

  plainroot_wayland_window_options_v1 window_options{};
  window_options.struct_size = sizeof(window_options);
  window_options.title = "Panel Alpha Title";
  window_options.app_id = "org.plainroot.Panel.TitleFixture";
  window_options.initial_width = kWidth;
  window_options.initial_height = kHeight;
  plainroot_wayland_window *window = nullptr;
  if (!plainroot_wayland_window_create(display, &window_options, &window,
                                       error, sizeof(error))) {
    std::fprintf(stderr, "%s\n", error);
    return 1;
  }

  const int fd = memfd_create("plainroot-panel-test-window", MFD_CLOEXEC);
  if (fd < 0 || ftruncate(fd, kSize) != 0) return 1;
  auto *pixels = mmap(nullptr, kSize, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
  if (pixels == MAP_FAILED) return 1;
  std::fill_n(static_cast<uint32_t *>(pixels), kWidth * kHeight, 0xff283450U);
  auto *pool = wl_shm_create_pool(shm, fd, kSize);
  auto *buffer = wl_shm_pool_create_buffer(
      pool, 0, kWidth, kHeight, kStride, WL_SHM_FORMAT_XRGB8888);
  wl_shm_pool_destroy(pool);
  close(fd);

  auto *surface = static_cast<wl_surface *>(
      plainroot_wayland_window_native_surface(window));
  bool mapped = false;
  bool done = false;
  while (!done && plainroot_wayland_display_dispatch(
                       display, 30, error, sizeof(error))) {
    plainroot_wayland_event_v1 event{};
    event.struct_size = sizeof(event);
    while (plainroot_wayland_display_next_event(display, &event)) {
      if (event.type == PLAINROOT_WAYLAND_EVENT_WINDOW_CLOSE_REQUESTED) done = true;
      if (report_keys && event.type == PLAINROOT_WAYLAND_EVENT_KEY &&
          (event.flags & PLAINROOT_WAYLAND_EVENT_FLAG_PRESSED) != 0)
        std::cout << "key " << event.code << std::endl;
      if (event.type != PLAINROOT_WAYLAND_EVENT_WINDOW_CONFIGURED || mapped)
        continue;
      wl_surface_attach(surface, buffer, 0, 0);
      wl_surface_damage(surface, 0, 0, kWidth, kHeight);
      wl_surface_commit(surface);
      mapped = true;
    }

    pollfd input{STDIN_FILENO, POLLIN, 0};
    if (poll(&input, 1, 0) <= 0) continue;
    std::string title;
    if (!std::getline(std::cin, title)) break;
    if (read_clipboard) {
      const char *text = nullptr;
      size_t size = 0;
      if (!plainroot_wayland_display_get_clipboard_text_v1(display, 1000, &text, &size, error, sizeof(error))) {
        std::fprintf(stderr, "%s\n", error);
        return 1;
      }
      if (size) std::cout.write(text, size);
      break;
    }
    if (!plainroot_wayland_window_set_title(window, title.c_str())) break;
  }

  plainroot_wayland_window_destroy(window);
  wl_buffer_destroy(buffer);
  munmap(pixels, kSize);
  wl_shm_destroy(shm);
  wl_registry_destroy(registry);
  plainroot_wayland_display_destroy(display);
}
