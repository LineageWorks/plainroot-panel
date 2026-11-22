#include "tray_icon_lookup.hpp"

#include <plainroot/image/image.h>

#include <algorithm>
#include <array>
#include <filesystem>
#include <limits>
#include <string_view>

namespace plainroot::panel {
namespace {

namespace fs = std::filesystem;
constexpr int kIconSize = 32;
constexpr std::array kExtensions{".png", ".svg"};

bool regular_file(const fs::path &path) {
  std::error_code error;
  return fs::is_regular_file(path, error);
}

fs::path in_directory(const fs::path &directory, const std::string &name) {
  for (const auto *extension : kExtensions) {
    auto path = directory / (name + extension);
    if (regular_file(path)) return path;
  }
  return {};
}

std::vector<fs::path> icon_roots() {
  std::vector<fs::path> roots;
  roots.emplace_back(fs::path(g_get_user_data_dir()) / "icons");
  if (const auto *home = g_get_home_dir())
    roots.emplace_back(fs::path(home) / ".icons");
  for (auto dirs = g_get_system_data_dirs(); *dirs != nullptr; ++dirs)
    roots.emplace_back(fs::path(*dirs) / "icons");
  return roots;
}

fs::path in_theme(const std::vector<fs::path> &roots,
                 const std::string &theme, const std::string &name) {
  auto index = std::unique_ptr<GKeyFile, decltype(&g_key_file_unref)>(
      g_key_file_new(), g_key_file_unref);
  g_key_file_set_list_separator(index.get(), ',');
  bool loaded = false;
  for (const auto &root : roots) {
    if (g_key_file_load_from_file(index.get(), (root / theme / "index.theme").c_str(),
                                  G_KEY_FILE_NONE, nullptr)) {
      loaded = true;
      break;
    }
  }
  if (!loaded) return {};

  int best = std::numeric_limits<int>::max();
  fs::path match;
  for (const auto *field : {"Directories", "ScaledDirectories"}) {
    const auto entries = std::unique_ptr<gchar *, decltype(&g_strfreev)>(
        g_key_file_get_string_list(index.get(), "Icon Theme", field, nullptr, nullptr),
        g_strfreev);
    if (!entries) continue;
    for (auto dirs = entries.get(); *dirs != nullptr; ++dirs) {
      const auto *name_in_theme = *dirs;
      const fs::path directory(name_in_theme);
      if (directory.is_absolute() ||
          std::ranges::find(directory, fs::path("..")) != directory.end())
        continue;

      const int size = g_key_file_get_integer(index.get(), name_in_theme, "Size", nullptr);
      const int scale = std::max(1, g_key_file_get_integer(
          index.get(), name_in_theme, "Scale", nullptr));
      if (size <= 0 || size > 4096 || scale > 16) continue;
      const auto type = std::unique_ptr<gchar, decltype(&g_free)>(
          g_key_file_get_string(index.get(), name_in_theme, "Type", nullptr), g_free);
      int distance = std::abs(size * scale - kIconSize);
      if (type && std::string_view(type.get()) == "Scalable") {
        const int min = g_key_file_get_integer(index.get(), name_in_theme, "MinSize", nullptr);
        const int max = g_key_file_get_integer(index.get(), name_in_theme, "MaxSize", nullptr);
        if (min > 0 && min <= max && max <= 4096) {
          const int nearest = std::clamp(kIconSize, min * scale, max * scale);
          distance = std::abs(nearest - kIconSize);
        }
      }
      if (distance >= best) continue;
      for (const auto &root : roots) {
        auto candidate = in_directory(root / theme / directory, name);
        if (candidate.empty()) continue;
        match = std::move(candidate);
        best = distance;
        break;
      }
      if (best == 0) return match;
    }
  }
  return match;
}

fs::path find_icon(const TrayItem &item) {
  const fs::path name(item.icon_name);
  if (name.extension() == ".png" || name.extension() == ".svg") {
    if (name.is_absolute() && regular_file(name)) return name;
  }
  if (name.empty() || name.has_parent_path() || name == "." || name == "..")
    return {};
  const auto stem = name.extension() == ".png" || name.extension() == ".svg"
      ? name.stem().string() : item.icon_name;
  auto roots = icon_roots();
  const fs::path custom(item.icon_theme_path);
  if (custom.is_absolute()) {
    if (auto path = in_directory(custom, stem); !path.empty()) return path;
    roots.insert(roots.begin(), custom);
  }
  for (const auto *theme : {"hicolor", "Adwaita"}) {
    if (auto path = in_theme(roots, theme, stem); !path.empty()) return path;
  }
  for (const auto &root : roots) {
    if (auto path = in_directory(root, stem); !path.empty()) return path;
  }
  for (auto dirs = g_get_system_data_dirs(); *dirs != nullptr; ++dirs) {
    if (auto path = in_directory(fs::path(*dirs) / "pixmaps", stem); !path.empty())
      return path;
  }
  return {};
}

}  // namespace

TrayIcon copy_tray_pixels(uint32_t width, uint32_t height, const uint8_t *pixels,
                          size_t stride, TrayPixelFormat format) {
  // Tray glyphs are shown at 20 logical pixels. Keep headroom for high-DPI outputs.
  constexpr uint32_t max_extent = 128;
  const auto extent = std::max({width, height, max_extent});
  TrayIcon icon{std::max(1U, width * max_extent / extent),
                std::max(1U, height * max_extent / extent), {}};
  icon.rgba.resize(size_t(icon.width) * icon.height * 4);
  for (uint32_t y = 0; y < icon.height; ++y) {
    const auto source_y = (2 * y + 1) * height / (2 * icon.height);
    const auto *row = pixels + source_y * stride;
    for (uint32_t x = 0; x < icon.width; ++x) {
      const auto source_x = (2 * x + 1) * width / (2 * icon.width);
      const auto *source = row + source_x * 4;
      auto *destination = icon.rgba.data() + (size_t(y) * icon.width + x) * 4;
      if (format == TrayPixelFormat::argb) {
        std::copy_n(source + 1, 3, destination);
        destination[3] = source[0];
      } else {
        std::copy_n(source, 4, destination);
      }
    }
  }
  return icon;
}

std::shared_ptr<const TrayIcon> load_tray_icon(const TrayItem &item) {
  if (item.icon || item.icon_name.empty()) return item.icon;
  const auto path = find_icon(item);
  if (path.empty()) return {};
  plainroot_image_decode_options_v1 options{sizeof(options), kIconSize, kIconSize};
  plainroot_image *raw = nullptr;
  if (plainroot_image_load_file_with_options_v1(
          path.c_str(), &options, &raw, nullptr, 0) != PLAINROOT_IMAGE_RESULT_OK)
    return {};
  const std::unique_ptr<plainroot_image, decltype(&plainroot_image_destroy)>
      image(raw, plainroot_image_destroy);
  plainroot_image_data_v1 data{};
  data.struct_size = sizeof(data);
  if (plainroot_image_get_data_v1(image.get(), &data) != PLAINROOT_IMAGE_RESULT_OK ||
      data.width == 0 || data.height == 0 || data.width > 512 || data.height > 512)
    return {};
  return std::make_shared<TrayIcon>(copy_tray_pixels(
      data.width, data.height, data.rgba, data.row_stride, TrayPixelFormat::rgba));
}

}  // namespace plainroot::panel
