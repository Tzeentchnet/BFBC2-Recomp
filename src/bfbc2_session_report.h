// bfbc2_recomp - ReXGlue Recompiled Project

#pragma once

#include <array>
#include <cstdint>
#include <string>

namespace rex::graphics {
struct SwapTimingObservation;
}

namespace bfbc2 {

// Frame-time totals in fixed memory, so a long session costs the same per
// frame as a short one. Percentiles are accurate to one bucket.
class FrameTimeStats final {
 public:
  static constexpr uint64_t kBucketMicroseconds = 250;
  // Twice the 33.3 ms frame of the game's 30 FPS cap, less some jitter.
  static constexpr uint64_t kLateFrameMicroseconds = 50'000;
  static constexpr uint64_t kLongFrameMicroseconds = 100'000;

  // A frame time of 0 (the first swap) only adds the pipeline totals.
  void Add(uint64_t frame_time_us, uint32_t pipelines,
           uint64_t pipeline_wait_us);
  void Reset() { *this = FrameTimeStats(); }

  uint64_t frames() const { return frames_; }
  uint64_t total_microseconds() const { return total_us_; }
  uint64_t late_frames() const { return late_frames_; }
  uint64_t long_frames() const { return long_frames_; }
  uint64_t pipelines() const { return pipelines_; }
  double FramesPerSecond() const;
  double PercentileMilliseconds(double quantile) const;
  double MaximumMilliseconds() const { return double(maximum_us_) / 1000.0; }
  double PipelineWaitMilliseconds() const {
    return double(pipeline_wait_us_) / 1000.0;
  }

 private:
  // The last bucket holds every frame of 500 ms or more.
  static constexpr size_t kBucketCount = 2001;

  std::array<uint32_t, kBucketCount> buckets_{};
  uint64_t frames_ = 0;
  uint64_t total_us_ = 0;
  uint64_t maximum_us_ = 0;
  uint64_t late_frames_ = 0;
  uint64_t long_frames_ = 0;
  uint64_t pipelines_ = 0;
  uint64_t pipeline_wait_us_ = 0;
};

std::string FormatFrameTimeStats(const FrameTimeStats& stats);

// Writes what a stutter or performance report needs to the runtime log: the
// build, the host, the effective settings, a frame-time summary every minute
// and at exit, and what each long frame waited for.
class SessionReport final {
 public:
  SessionReport() = default;
  ~SessionReport();

  SessionReport(const SessionReport&) = delete;
  SessionReport& operator=(const SessionReport&) = delete;

  // has_swap_timing is false for graphics systems that do not run ReXGlue's
  // command processor; the frame-time lines are then left out.
  void Start(bool has_swap_timing);
  void Shutdown();

 private:
  static void SwapThunk(const rex::graphics::SwapTimingObservation& observation,
                        void* user_data);
  void OnSwap(const rex::graphics::SwapTimingObservation& observation);

  bool started_ = false;
  // Guarded by the active-report mutex once started.
  FrameTimeStats interval_;
  FrameTimeStats session_;
  uint32_t interval_long_frame_lines_ = 0;
};

}  // namespace bfbc2
