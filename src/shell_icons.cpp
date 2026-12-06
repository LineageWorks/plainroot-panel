#include "shell_icons.hpp"

#include <plainroot/core/stream.h>
#include <plainroot/image/image.h>

#include <gio/gio.h>

#include <memory>
#include <vector>

namespace plainroot::panel {

void ShellIcons::load(plainroot_toolkit_window *window, bool rtl, bool bar) {
  constexpr std::array names{
      "menu", "notifications", "notifications-unread", "restart", "shutdown", "logout",
      "lock", "appearance", "monitor", "about", "widgets", "settings", "volume-high",
      "network-wired", "power-balanced", "clock", "network-disconnected",
      "network-wireless-0", "network-wireless-1", "network-wireless-2",
      "network-wireless-3", "network-wireless-4"};
  static_assert(names.size() == static_cast<size_t>(ShellIcon::count));
  images_.fill(0);
  for (size_t i = 0; i < names.size(); ++i) {
    const auto icon = static_cast<ShellIcon>(i);
    if (bar && icon > ShellIcon::unread && icon != ShellIcon::network &&
        icon < ShellIcon::network_disconnected) continue;
    if (!bar && (icon == ShellIcon::menu || icon == ShellIcon::unread ||
                 icon >= ShellIcon::network_disconnected)) continue;
    const auto path = std::string("/org/plainroot/Panel/icons/") + names[i] + ".svg";
    const std::unique_ptr<GBytes, decltype(&g_bytes_unref)> bytes(
        g_resources_lookup_data(path.c_str(), G_RESOURCE_LOOKUP_FLAGS_NONE, nullptr), g_bytes_unref);
    if (!bytes) continue;
    gsize length = 0;
    const auto *svg = g_bytes_get_data(bytes.get(), &length);
    plainroot_core_stream_reader *raw = nullptr;
    if (plainroot_core_stream_reader_open_memory_v1(svg, length, &raw) != PLAINROOT_CORE_STREAM_OK)
      continue;
    const std::unique_ptr<plainroot_core_stream_reader, decltype(&plainroot_core_stream_reader_release_v1)>
        reader(raw, plainroot_core_stream_reader_release_v1);
    plainroot_image *decoded = nullptr;
    if (plainroot_image_load_reader_v1(reader.get(), PLAINROOT_IMAGE_FORMAT_SVG, &decoded,
            nullptr, 0) != PLAINROOT_IMAGE_RESULT_OK)
      continue;
    const std::unique_ptr<plainroot_image, decltype(&plainroot_image_destroy)>
        image(decoded, plainroot_image_destroy);
    plainroot_image_data_v1 pixels{};
    pixels.struct_size = sizeof(pixels);
    if (plainroot_image_get_data_v1(image.get(), &pixels) != PLAINROOT_IMAGE_RESULT_OK)
      continue;
    std::vector<uint8_t> mask(pixels.width * pixels.height * 4, 255);
    for (size_t y = 0; y < pixels.height; ++y)
      for (size_t x = 0; x < pixels.width; ++x) {
        const auto source_x = rtl && icon == ShellIcon::logout ? pixels.width - 1 - x : x;
        mask[(y * pixels.width + x) * 4 + 3] = pixels.rgba[y * pixels.row_stride + source_x * 4 + 3];
      }
    const plainroot_toolkit_image_data_v1 data{sizeof(data), pixels.width, pixels.height,
        size_t(pixels.width) * 4, mask.data(), mask.size()};
    (void)plainroot_toolkit_window_create_image_v1(window, &data, &images_[i], nullptr, 0);
  }
}

bool ShellIcons::draw(render::Canvas2D &canvas, ShellIcon icon, double x, double y,
                      render::Color tint) const {
  const auto texture = images_[static_cast<size_t>(icon)];
  return texture != 0 && canvas.draw_image(texture, {x, y, 24, 24}, tint);
}

}  // namespace plainroot::panel
