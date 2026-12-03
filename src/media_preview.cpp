#include "media_preview.hpp"
#include "media_provider.hpp"

#include <gio/gunixfdlist.h>
#include <glib/gstdio.h>
#include <gst/app/gstappsink.h>
#include <gst/video/video.h>

#include <cstring>
#include <mutex>
#include <string>
#include <utility>

namespace plainroot::panel {
namespace {
constexpr char portal_bus[] = "org.freedesktop.portal.Desktop";
constexpr char desktop_path[] = "/org/freedesktop/portal/desktop";
constexpr char screencast[] = "org.freedesktop.portal.ScreenCast";
constexpr char request_interface[] = "org.freedesktop.portal.Request";
constexpr char session_interface[] = "org.freedesktop.portal.Session";
constexpr auto call_timeout_ms = 5000;

std::string token() {
  g_autofree char *uuid = g_uuid_string_random();
  return "plainroot_" + std::string(g_strdelimit(uuid, "-", '_'));
}

struct Response {
  guint32 code = 2;
  GVariant *results = nullptr;
  bool timed_out = false;
  ~Response() { g_clear_pointer(&results, g_variant_unref); }
};

struct ScreenCast {
  GDBusConnection *bus = nullptr;
  std::string session;
  std::string target;
  bool serial = false;
  int fd = -1;

  ~ScreenCast() {
    if (fd >= 0) g_close(fd, nullptr);
    if (!bus) return;
    if (!session.empty()) {
      // Closing the session also withdraws permission for its PipeWire stream.
      g_autoptr(GVariant) reply = g_dbus_connection_call_sync(bus, portal_bus, session.c_str(),
          session_interface, "Close", nullptr, nullptr, G_DBUS_CALL_FLAGS_NONE, call_timeout_ms, nullptr, nullptr);
    }
    g_dbus_connection_close_sync(bus, nullptr, nullptr);
    g_object_unref(bus);
  }

  bool open_bus(GCancellable *cancel) {
    g_autofree char *address = nullptr;
    const char *host = host_desktop_bus_address();
    if (!host) address = g_dbus_address_get_for_bus_sync(G_BUS_TYPE_SESSION, cancel, nullptr);
    if (!host && !address) return false;
    bus = g_dbus_connection_new_for_address_sync(host ? host : address,
        static_cast<GDBusConnectionFlags>(G_DBUS_CONNECTION_FLAGS_AUTHENTICATION_CLIENT |
                                         G_DBUS_CONNECTION_FLAGS_MESSAGE_BUS_CONNECTION),
        nullptr, cancel, nullptr);
    return bus != nullptr;
  }

  void request(const char *method, const std::string &handle_token, GVariant *parameters,
               GMainContext *context, GCancellable *cancel, unsigned timeout, Response &response) {
    g_autofree char *sender = g_strdup(g_dbus_connection_get_unique_name(bus) + 1);
    g_strdelimit(sender, ".", '_');
    const std::string expected = std::string(desktop_path) + "/request/" + sender + "/" + handle_token;
    const guint subscription = g_dbus_connection_signal_subscribe(bus, portal_bus, request_interface,
        "Response", expected.c_str(), nullptr, G_DBUS_SIGNAL_FLAGS_NONE,
        [](GDBusConnection *, const gchar *, const gchar *, const gchar *, const gchar *,
           GVariant *parameters, gpointer data) {
          auto &response = *static_cast<Response *>(data);
          if (g_variant_is_of_type(parameters, G_VARIANT_TYPE("(ua{sv})")) && !response.results)
            g_variant_get(parameters, "(u@a{sv})", &response.code, &response.results);
        }, &response, nullptr);
    g_autoptr(GVariant) reply = g_dbus_connection_call_sync(bus, portal_bus, desktop_path, screencast,
        method, parameters, G_VARIANT_TYPE("(o)"), G_DBUS_CALL_FLAGS_NONE, call_timeout_ms, cancel, nullptr);
    const char *handle = nullptr;
    if (reply) g_variant_get(reply, "(&o)", &handle);
    if (handle && expected == handle) {
      g_autoptr(GSource) deadline = g_timeout_source_new_seconds(timeout);
      g_source_set_callback(deadline, [](void *data) -> gboolean {
        static_cast<Response *>(data)->timed_out = true;
        return G_SOURCE_REMOVE;
      }, &response, nullptr);
      g_source_attach(deadline, context);
      g_autoptr(GSource) cancelled = g_cancellable_source_new(cancel);
      g_source_set_callback(cancelled, G_SOURCE_FUNC(+[](GCancellable *, void *) -> gboolean {
        return G_SOURCE_REMOVE;
      }), nullptr, nullptr);
      g_source_attach(cancelled, context);
      while (!response.results && !response.timed_out && !g_cancellable_is_cancelled(cancel) &&
             !g_dbus_connection_is_closed(bus))
        g_main_context_iteration(context, TRUE);
      g_source_destroy(cancelled);
      g_source_destroy(deadline);
    }
    g_dbus_connection_signal_unsubscribe(bus, subscription);
    if (!response.results && (handle || g_cancellable_is_cancelled(cancel))) {
      g_autoptr(GVariant) closed = g_dbus_connection_call_sync(bus, portal_bus, handle ? handle : expected.c_str(),
          request_interface, "Close", nullptr, nullptr, G_DBUS_CALL_FLAGS_NONE, call_timeout_ms, nullptr, nullptr);
    }
  }

  MediaPreview::Status select(GMainContext *context, GCancellable *cancel) {
    using Status = MediaPreview::Status;
    if (!open_bus(cancel)) return Status::failed;
    GVariantBuilder options;
    auto call_options = [&options] {
      auto handle = token();
      g_variant_builder_init(&options, G_VARIANT_TYPE_VARDICT);
      g_variant_builder_add(&options, "{sv}", "handle_token", g_variant_new_string(handle.c_str()));
      return handle;
    };

    auto handle = call_options();
    const auto session_token = token();
    g_variant_builder_add(&options, "{sv}", "session_handle_token", g_variant_new_string(session_token.c_str()));
    Response created;
    request("CreateSession", handle, g_variant_new("(a{sv})", &options), context, cancel, 10, created);
    const char *path = nullptr;
    // The portal specifies a string here, although it contains an object path.
    if (created.code || !g_variant_lookup(created.results, "session_handle", "&s", &path) ||
        !g_variant_is_object_path(path))
      return Status::failed;
    session = path;

    handle = call_options();
    g_variant_builder_add(&options, "{sv}", "types", g_variant_new_uint32(2));  // Window
    g_variant_builder_add(&options, "{sv}", "multiple", g_variant_new_boolean(false));
    Response sources;
    request("SelectSources", handle, g_variant_new("(oa{sv})", session.c_str(), &options),
        context, cancel, 10, sources);
    if (sources.code) return Status::failed;

    handle = call_options();
    Response started;
    request("Start", handle, g_variant_new("(osa{sv})", session.c_str(), "", &options),
        context, cancel, 300, started);
    if (started.code) return started.code == 1 ? Status::cancelled : Status::failed;
    g_autoptr(GVariant) streams = g_variant_lookup_value(started.results, "streams", G_VARIANT_TYPE("a(ua{sv})"));
    guint32 node = 0;
    GVariant *properties = nullptr;
    if (!streams || g_variant_n_children(streams) != 1) return Status::failed;
    g_variant_get_child(streams, 0, "(u@a{sv})", &node, &properties);
    guint64 object_serial = 0;
    serial = g_variant_lookup(properties, "pipewire-serial", "t", &object_serial);
    g_variant_unref(properties);
    target = std::to_string(serial ? object_serial : node);

    g_variant_builder_init(&options, G_VARIANT_TYPE_VARDICT);
    g_autoptr(GUnixFDList) fds = nullptr;
    g_autoptr(GVariant) remote = g_dbus_connection_call_with_unix_fd_list_sync(bus, portal_bus, desktop_path,
        screencast, "OpenPipeWireRemote", g_variant_new("(oa{sv})", session.c_str(), &options),
        G_VARIANT_TYPE("(h)"), G_DBUS_CALL_FLAGS_NONE, call_timeout_ms, nullptr, &fds, cancel, nullptr);
    if (!remote || !fds) return Status::failed;
    gint index;
    g_variant_get(remote, "(h)", &index);
    if (index < 0 || index >= g_unix_fd_list_get_length(fds)) return Status::failed;
    fd = g_unix_fd_list_get(fds, index, nullptr);
    return fd < 0 ? Status::failed : Status::playing;
  }
};

std::vector<uint8_t> frame_pixels(GstSample *sample) {
  GstVideoInfo info;
  GstVideoFrame frame{};
  auto *caps = gst_sample_get_caps(sample);
  auto *buffer = gst_sample_get_buffer(sample);
  constexpr size_t stride = MediaPreview::width * 4;
  if (!caps || !buffer || !gst_video_info_from_caps(&info, caps) ||
      GST_VIDEO_INFO_FORMAT(&info) != GST_VIDEO_FORMAT_RGBA ||
      GST_VIDEO_INFO_WIDTH(&info) != MediaPreview::width || GST_VIDEO_INFO_HEIGHT(&info) != MediaPreview::height ||
      !gst_video_frame_map(&frame, &info, buffer, GST_MAP_READ))
    return {};
  std::vector<uint8_t> pixels;
  const auto source_stride = GST_VIDEO_FRAME_PLANE_STRIDE(&frame, 0);
  if (source_stride >= static_cast<int>(stride)) {
    pixels.resize(stride * MediaPreview::height);
    const auto *source = static_cast<const uint8_t *>(GST_VIDEO_FRAME_PLANE_DATA(&frame, 0));
    for (size_t row = 0; row < MediaPreview::height; ++row)
      std::memcpy(pixels.data() + row * stride, source + row * source_stride, stride);
  }
  gst_video_frame_unmap(&frame);
  return pixels;
}
}  // namespace

struct MediaPreview::Job {
  std::mutex mutex;
  Update update;

  void publish(Status status, std::vector<uint8_t> pixels = {}) {
    std::lock_guard lock(mutex);
    update = {status, std::move(pixels)};
  }

  void stream(ScreenCast &screen, GMainContext *context, GCancellable *cancel) {
    static const bool initialized = gst_init_check(nullptr, nullptr, nullptr);
    if (!initialized) return;
    g_autoptr(GError) error = nullptr;
    g_autoptr(GstElement) pipeline = gst_parse_launch(
        "pipewiresrc name=source ! videoconvert ! videoscale add-borders=true ! "
        "videorate drop-only=true ! video/x-raw,format=RGBA,width=480,height=270,pixel-aspect-ratio=1/1,framerate=10/1 ! "
        "appsink name=preview max-buffers=1 drop=true sync=false", &error);
    if (!pipeline || error) return;
    g_autoptr(GstElement) source = gst_bin_get_by_name(GST_BIN(pipeline), "source");
    g_autoptr(GstElement) sink = gst_bin_get_by_name(GST_BIN(pipeline), "preview");
    g_object_set(source, "fd", screen.fd, screen.serial ? "target-object" : "path", screen.target.c_str(), nullptr);
    g_autoptr(GstBus) bus = gst_element_get_bus(pipeline);
    bool closed = false;
    const guint subscription = g_dbus_connection_signal_subscribe(screen.bus, portal_bus, session_interface,
        "Closed", screen.session.c_str(), nullptr, G_DBUS_SIGNAL_FLAGS_NONE,
        [](GDBusConnection *, const gchar *, const gchar *, const gchar *, const gchar *, GVariant *, void *data) {
          *static_cast<bool *>(data) = true;
        }, &closed, nullptr);
    bool has_frames = false;
    const auto deadline = g_get_monotonic_time() + 10 * G_TIME_SPAN_SECOND;
    if (gst_element_set_state(pipeline, GST_STATE_PLAYING) != GST_STATE_CHANGE_FAILURE) {
      while (!closed && !g_cancellable_is_cancelled(cancel) && !g_dbus_connection_is_closed(screen.bus)) {
        g_autoptr(GstMessage) message = gst_bus_pop_filtered(bus,
            static_cast<GstMessageType>(GST_MESSAGE_ERROR | GST_MESSAGE_EOS));
        if (message || (!has_frames && g_get_monotonic_time() >= deadline)) break;
        g_autoptr(GstSample) sample = gst_app_sink_try_pull_sample(GST_APP_SINK(sink), 100 * GST_MSECOND);
        if (sample) {
          auto pixels = frame_pixels(sample);
          if (!pixels.empty()) {
            has_frames = true;
            publish(Status::playing, std::move(pixels));
          }
        }
        while (g_main_context_iteration(context, FALSE)) {}
      }
    }
    g_dbus_connection_signal_unsubscribe(screen.bus, subscription);
    if (closed) publish(Status::cancelled);
    else publish(Status::failed);
    gst_element_set_state(pipeline, GST_STATE_NULL);
  }

  void run(GCancellable *cancel) {
    g_autoptr(GMainContext) context = g_main_context_new();
    g_main_context_push_thread_default(context);
    {
      ScreenCast screen;
      const auto status = screen.select(context, cancel);
      if (status == Status::playing && !g_cancellable_is_cancelled(cancel)) {
        // Leave the menu in the waiting state until the first drawable frame.
        stream(screen, context, cancel);
        std::lock_guard lock(mutex);
        if (update.status == Status::waiting) update.status = Status::failed;
      } else {
        publish(status);
      }
    }
    g_main_context_pop_thread_default(context);
  }
};

void MediaPreview::start() {
  stop();
  cancel_ = g_cancellable_new();
  job_ = std::make_shared<Job>();
  g_autoptr(GTask) task = g_task_new(nullptr, cancel_, nullptr, nullptr);
  g_task_set_task_data(task, new std::shared_ptr<Job>(job_), [](gpointer data) {
    delete static_cast<std::shared_ptr<Job> *>(data);
  });
  g_task_run_in_thread(task, [](GTask *task, gpointer, gpointer data, GCancellable *cancel) {
    (*static_cast<std::shared_ptr<Job> *>(data))->run(cancel);
    g_task_return_boolean(task, true);
  });
}

void MediaPreview::stop() {
  if (cancel_) g_cancellable_cancel(cancel_);
  g_clear_object(&cancel_);
  job_.reset();
}

MediaPreview::Update MediaPreview::poll() {
  if (!job_) return {};
  std::lock_guard lock(job_->mutex);
  return {job_->update.status, std::move(job_->update.pixels)};
}
}  // namespace plainroot::panel
