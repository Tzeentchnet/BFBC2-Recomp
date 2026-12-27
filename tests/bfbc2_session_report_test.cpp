#include "bfbc2_session_report.h"

#include <cmath>
#include <cstdio>
#include <string>

#include <rex/graphics/swap_timing.h>

namespace {

bool Check(bool condition, const char* expression, int line) {
  if (!condition) {
    std::fprintf(stderr, "line %d: %s\n", line, expression);
  }
  return condition;
}

#define CHECK(expression)                             \
  do {                                                \
    if (!Check((expression), #expression, __LINE__)) \
      return 1;                                       \
  } while (false)

bool Near(double left, double right, double tolerance) {
  return std::abs(left - right) <= tolerance;
}

int g_observed = 0;
rex::graphics::SwapTimingObservation g_last;

void Observe(const rex::graphics::SwapTimingObservation& observation,
             void* user_data) {
  ++g_observed;
  g_last = observation;
  *static_cast<int*>(user_data) += 1;
}

}  // namespace

int main() {
  using bfbc2::FrameTimeStats;

  FrameTimeStats stats;
  CHECK(stats.frames() == 0);
  CHECK(stats.FramesPerSecond() == 0.0);
  CHECK(stats.PercentileMilliseconds(0.99) == 0.0);

  // The first swap has no frame time but may already have built pipelines.
  stats.Add(0, 7, 1500);
  CHECK(stats.frames() == 0);
  CHECK(stats.pipelines() == 7);
  CHECK(Near(stats.PipelineWaitMilliseconds(), 1.5, 1e-9));

  for (int i = 0; i < 980; ++i) {
    stats.Add(33'333, 0, 0);
  }
  for (int i = 0; i < 15; ++i) {
    stats.Add(60'000, 1, 20'000);
  }
  for (int i = 0; i < 5; ++i) {
    stats.Add(800'000, 10, 700'000);
  }
  CHECK(stats.frames() == 1000);
  CHECK(stats.late_frames() == 20);
  CHECK(stats.long_frames() == 5);
  CHECK(stats.pipelines() == 7 + 15 + 50);
  const double bucket = double(FrameTimeStats::kBucketMicroseconds) / 1000.0;
  CHECK(Near(stats.PercentileMilliseconds(0.5), 33.333, bucket));
  CHECK(Near(stats.PercentileMilliseconds(0.95), 33.333, bucket));
  CHECK(Near(stats.PercentileMilliseconds(0.99), 60.0, bucket));
  // Frames past the last bucket report the exact maximum.
  CHECK(stats.PercentileMilliseconds(1.0) == 800.0);
  CHECK(stats.MaximumMilliseconds() == 800.0);
  CHECK(Near(stats.FramesPerSecond(),
             1000.0 / (0.033333 * 980 + 0.06 * 15 + 0.8 * 5), 1e-6));

  const std::string text = bfbc2::FormatFrameTimeStats(stats);
  CHECK(text.find("1000 frames") != std::string::npos);
  CHECK(text.find("20 frames over 50 ms (5 over 100 ms)") != std::string::npos);
  CHECK(text.find("72 new pipelines") != std::string::npos);

  stats.Reset();
  CHECK(stats.frames() == 0 && stats.pipelines() == 0);
  CHECK(stats.PercentileMilliseconds(0.5) == 0.0);

  // The SDK hook: counters cover one swap and reset, and a removed observer is
  // not called again.
  int user = 0;
  rex::graphics::AddPipelineRequest();
  rex::graphics::NotifySwapIssued();
  rex::graphics::SetSwapTimingObserver(&Observe, &user);
  rex::graphics::AddPipelineRequest();
  rex::graphics::AddPipelineRequest();
  { rex::graphics::PipelineWaitScope wait; }
  rex::graphics::NotifySwapIssued();
  CHECK(g_observed == 1 && user == 1);
  CHECK(g_last.pipelines_requested == 2);
  rex::graphics::NotifySwapIssued();
  CHECK(g_observed == 2);
  CHECK(g_last.pipelines_requested == 0);
  CHECK(g_last.pipeline_wait_us == 0);
  rex::graphics::SetSwapTimingObserver(nullptr, nullptr);
  rex::graphics::NotifySwapIssued();
  CHECK(g_observed == 2);

  std::puts("session report tests passed");
  return 0;
}
