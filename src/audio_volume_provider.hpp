#ifndef PLAINROOT_PANEL_AUDIO_VOLUME_PROVIDER_HPP
#define PLAINROOT_PANEL_AUDIO_VOLUME_PROVIDER_HPP

#include "audio_volume.hpp"

#include <pulse/context.h>
#include <pulse/glib-mainloop.h>
#include <pulse/volume.h>

#include <optional>

namespace plainroot::panel {

class AudioVolumeProvider final {
 public:
  using Updated = void (*)(void *, const AudioLevels &);

  AudioVolumeProvider(Updated updated, void *data) : updated_(updated), data_(data) {}
  ~AudioVolumeProvider();

  void start();
  bool set_volume(AudioDevice device, double percent);
  void adjust_volume(AudioDevice device, double delta);
  void toggle_mute(AudioDevice device);

 private:
  struct Device {
    std::string name;
    pa_cvolume volume{};
    AudioLevel level;
    uint32_t index = PA_INVALID_INDEX;
  };

  void connect();
  void disconnect();
  void state_changed();
  void reconnect();
  void on_subscription(pa_subscription_event_type_t event, uint32_t index);
  void refresh(unsigned changes = 0);
  void read_endpoint(AudioDevice device);
  bool set_mute(AudioDevice device, bool muted);
  void flush_volumes();
  void complete_query();
  void publish(const AudioLevels &levels);

  static void write_finished(pa_context *, int, void *);
  template <typename Info, AudioDevice device>
  static void device_reply(pa_context *, const Info *, int, void *);

  Updated updated_;
  void *data_;
  pa_glib_mainloop *loop_ = nullptr;
  pa_context *context_ = nullptr;
  unsigned reconnect_source_ = 0;
  unsigned reconnect_delay_seconds_ = 2;
  unsigned outstanding_queries_ = 0;
  unsigned outstanding_writes_ = 0;
  unsigned refresh_pending_ = 0;
  unsigned volume_source_ = 0;
  struct PendingVolume {
    std::string name;
    pa_cvolume volume;
  };
  std::array<std::optional<PendingVolume>, 2> pending_volumes_;
  bool resync_controls_ = false;
  std::array<Device, 2> devices_;
  std::array<Device, 2> incoming_;
  // Keep rapid relative adjustments cumulative until the mixer acknowledges them.
  struct Intent {
    std::string name;
    std::optional<double> percent;
    std::optional<bool> muted;
  };
  std::array<Intent, 2> intents_;
  AudioLevels published_;
};

} // namespace plainroot::panel

#endif
