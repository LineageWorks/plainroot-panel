#pragma once

#include <gio/gio.h>

#include <cstdint>
#include <memory>
#include <vector>

namespace plainroot::panel {

class MediaPreview final {
 public:
  static constexpr uint32_t width = 480;
  static constexpr uint32_t height = 270;
  enum class Status { waiting, playing, cancelled, failed };
  struct Update {
    Status status = Status::waiting;
    std::vector<uint8_t> pixels;
  };

  MediaPreview() = default;
  ~MediaPreview() { stop(); }
  MediaPreview(const MediaPreview &) = delete;
  MediaPreview &operator=(const MediaPreview &) = delete;
  void start();
  void stop();
  Update poll();
  bool running() const { return cancel_ != nullptr; }

 private:
  struct Job;
  GCancellable *cancel_ = nullptr;
  std::shared_ptr<Job> job_;
};

}  // namespace plainroot::panel
