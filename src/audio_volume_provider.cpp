#include "audio_volume_provider.hpp"

#include <pulse/introspect.h>
#include <pulse/subscribe.h>

#include <algorithm>
#include <cmath>
#include <utility>

namespace plainroot::panel {
namespace {

bool unref(pa_operation *operation) {
  if (operation == nullptr) return false;
  pa_operation_unref(operation);
  return true;
}

bool ready(pa_context *context) {
  return context != nullptr && pa_context_get_state(context) == PA_CONTEXT_READY;
}

} // namespace

AudioVolumeProvider::~AudioVolumeProvider() {
  if (reconnect_source_ != 0) g_source_remove(reconnect_source_);
  disconnect();
  if (loop_ != nullptr) pa_glib_mainloop_free(loop_);
}

void AudioVolumeProvider::start() {
  if (loop_ != nullptr) return;
  loop_ = pa_glib_mainloop_new(nullptr);
  if (loop_ != nullptr) connect();
}

void AudioVolumeProvider::connect() {
  context_ = pa_context_new(pa_glib_mainloop_get_api(loop_), "Plainroot Panel");
  if (context_ == nullptr) {
    reconnect();
    return;
  }
  pa_context_set_state_callback(context_, [](pa_context *, void *data) {
    static_cast<AudioVolumeProvider *>(data)->state_changed();
  }, this);
  if (pa_context_connect(context_, nullptr, PA_CONTEXT_NOAUTOSPAWN, nullptr) < 0)
    reconnect();
}

void AudioVolumeProvider::disconnect() {
  if (context_ == nullptr) return;
  pa_context_set_state_callback(context_, nullptr, nullptr);
  pa_context_set_subscribe_callback(context_, nullptr, nullptr);
  pa_context_disconnect(context_);
  pa_context_unref(std::exchange(context_, nullptr));
}

void AudioVolumeProvider::state_changed() {
  const auto state = pa_context_get_state(context_);
  if (state == PA_CONTEXT_FAILED || state == PA_CONTEXT_TERMINATED) {
    reconnect();
  } else if (state == PA_CONTEXT_READY) {
    pa_context_set_subscribe_callback(context_, [](pa_context *,
        pa_subscription_event_type_t, uint32_t, void *data) {
      static_cast<AudioVolumeProvider *>(data)->refresh();
    }, this);
    unref(pa_context_subscribe(context_, static_cast<pa_subscription_mask_t>(
        PA_SUBSCRIPTION_MASK_SERVER | PA_SUBSCRIPTION_MASK_SINK |
        PA_SUBSCRIPTION_MASK_SOURCE), nullptr, nullptr));
    refresh();
  }
}

void AudioVolumeProvider::reconnect() {
  if (reconnect_source_ != 0) return;
  devices_ = {};
  outstanding_queries_ = 0;
  outstanding_writes_ = 0;
  refresh_pending_ = false;
  resync_controls_ = false;
  publish({});
  reconnect_source_ = g_timeout_add_seconds(2, [](void *data) -> gboolean {
    auto &provider = *static_cast<AudioVolumeProvider *>(data);
    provider.reconnect_source_ = 0;
    provider.disconnect();
    provider.connect();
    return G_SOURCE_REMOVE;
  }, this);
}

template <typename Info, AudioDevice device>
void AudioVolumeProvider::device_reply(pa_context *context, const Info *info,
                                       int end, void *data) {
  if (!ready(context)) return;
  auto &provider = *static_cast<AudioVolumeProvider *>(data);
  if (end != 0) {
    provider.complete_query();
    return;
  }
  if (info == nullptr || info->name == nullptr || !pa_cvolume_valid(&info->volume))
    return;
  auto &value = provider.incoming_[device];
  value.name = info->name;
  value.volume = info->volume;
  value.level = {
    info->description != nullptr ? info->description : info->name,
    static_cast<unsigned>(std::lround(
        pa_cvolume_max(&info->volume) * 100.0 / PA_VOLUME_NORM)),
    info->mute != 0, true,
  };
}

void AudioVolumeProvider::refresh() {
  if (!ready(context_)) return;
  if (outstanding_queries_ != 0 || outstanding_writes_ != 0) {
    refresh_pending_ = true;
    return;
  }

  refresh_pending_ = false;
  incoming_ = {};
  outstanding_queries_ = 1;
  if (!unref(pa_context_get_server_info(context_, [](pa_context *context,
      const pa_server_info *info, void *data) {
    if (!ready(context)) return;
    auto &provider = *static_cast<AudioVolumeProvider *>(data);
    if (info != nullptr) {
      if (info->default_sink_name != nullptr &&
          unref(pa_context_get_sink_info_by_name(context, info->default_sink_name,
              device_reply<pa_sink_info, output_device>, data)))
        ++provider.outstanding_queries_;
      if (info->default_source_name != nullptr &&
          unref(pa_context_get_source_info_by_name(context, info->default_source_name,
              device_reply<pa_source_info, input_device>, data)))
        ++provider.outstanding_queries_;
    }
    provider.complete_query();
  }, this))) complete_query();
}

void AudioVolumeProvider::complete_query() {
  if (--outstanding_queries_ != 0) return;
  // A change during the query may have superseded either default device.
  if (refresh_pending_ || outstanding_writes_ != 0) {
    refresh();
    return;
  }
  devices_ = std::move(incoming_);
  publish({devices_[output_device].level, devices_[input_device].level});
}

void AudioVolumeProvider::publish(const AudioLevels &levels) {
  if (!std::exchange(resync_controls_, false) && published_ == levels) return;
  published_ = levels;
  try { updated_(data_, published_); } catch (...) {}
}

void AudioVolumeProvider::write_finished(pa_context *context, int, void *data) {
  if (!ready(context)) return;
  auto &provider = *static_cast<AudioVolumeProvider *>(data);
  --provider.outstanding_writes_;
  provider.refresh();
}

bool AudioVolumeProvider::set_volume(AudioDevice device, double percent) {
  const auto &target = devices_[device];
  if (!ready(context_) || !target.level.available || !std::isfinite(percent))
    return false;
  auto volume = target.volume;
  const auto scaled = static_cast<pa_volume_t>(std::lround(
      std::clamp(percent, 0.0, 100.0) * PA_VOLUME_NORM / 100.0));
  pa_cvolume_scale(&volume, scaled);
  auto request = device == output_device ? pa_context_set_sink_volume_by_name
                                         : pa_context_set_source_volume_by_name;
  if (!unref(request(context_, target.name.c_str(), &volume, write_finished, this)))
    return false;
  ++outstanding_writes_;
  resync_controls_ = true;
  return true;
}

bool AudioVolumeProvider::set_mute(AudioDevice device, bool muted) {
  const auto &target = devices_[device];
  if (!ready(context_) || !target.level.available) return false;
  auto request = device == output_device ? pa_context_set_sink_mute_by_name
                                         : pa_context_set_source_mute_by_name;
  if (!unref(request(context_, target.name.c_str(), muted, write_finished, this)))
    return false;
  ++outstanding_writes_;
  resync_controls_ = true;
  return true;
}

} // namespace plainroot::panel
