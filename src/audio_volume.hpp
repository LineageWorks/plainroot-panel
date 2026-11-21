#ifndef PLAINROOT_PANEL_AUDIO_VOLUME_HPP
#define PLAINROOT_PANEL_AUDIO_VOLUME_HPP

#include <array>
#include <cstddef>
#include <string>

namespace plainroot::panel {

enum AudioDevice : std::size_t { output_device, input_device };

struct AudioLevel {
  std::string description;
  unsigned percent = 0;
  bool muted = false;
  bool available = false;
  bool operator==(const AudioLevel &) const = default;
};

using AudioLevels = std::array<AudioLevel, 2>;

} // namespace plainroot::panel

#endif
