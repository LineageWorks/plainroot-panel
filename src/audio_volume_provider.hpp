#ifndef PLAINROOT_PANEL_AUDIO_VOLUME_PROVIDER_HPP
#define PLAINROOT_PANEL_AUDIO_VOLUME_PROVIDER_HPP

#include "audio_volume.hpp"

#include <pulse/context.h>
#include <pulse/glib-mainloop.h>
#include <pulse/volume.h>

namespace plainroot::panel {

class AudioVolumeProvider final {
 public:
  using Updated = void (*)(void *, const AudioLevels &);

  AudioVolumeProvider(Updated updated, void *data) : updated_(updated), data_(data) {}
  ~AudioVolumeProvider();

  void start();
  bool set_volume(AudioDevice device, double percent);
  bool set_mute(AudioDevice device, bool muted);

 private:
  struct Device {
    std::string name;
    pa_cvolume volume{};
    AudioLevel level;
  };

  void connect();
  void disconnect();
  void state_changed();
  void reconnect();
  void refresh();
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
  unsigned outstanding_queries_ = 0;
  unsigned outstanding_writes_ = 0;
  bool refresh_pending_ = false;
  bool resync_controls_ = false;
  std::array<Device, 2> devices_;
  std::array<Device, 2> incoming_;
  AudioLevels published_;
};

} // namespace plainroot::panel

#endif
