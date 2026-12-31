// bfbc2_recomp - ReXGlue Recompiled Project

#include "bfbc2_session_report.h"

#include <algorithm>
#include <cmath>
#include <mutex>
#include <string_view>
#include <thread>

#include <fmt/format.h>

#include <rex/cvar.h>
#include <rex/graphics/swap_timing.h>
#include <rex/logging.h>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <dxgi.h>
#include <wrl/client.h>
#endif

#ifndef BFBC2_VERSION
#define BFBC2_VERSION "unknown"
#endif

REXCVAR_DEFINE_BOOL(
    bfbc2_session_report, true, "BFBC2",
    "Log the host, the effective settings, and frame-time summaries, so that a "
    "log file is enough to look into a performance report")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

namespace bfbc2 {
namespace {

constexpr uint64_t kSummaryIntervalMicroseconds = 60'000'000;
constexpr uint32_t kMaximumLongFrameLinesPerInterval = 10;

// The settings that affect frame pacing, load, or rendering. Paths and other
// personal values are left out on purpose.
constexpr std::string_view kReportedSettings[] = {
    "user_language",
    "gpu_backend",
    "vsync",
    "prevent_tearing",
    "d3d12_strict_vsync_present",
    "d3d12_present_frame_limiter",
    "d3d12_present_frame_limiter_fps",
    "resolution",
    "draw_resolution_scale_x",
    "draw_resolution_scale_y",
    "fullscreen",
    "monitor",
    "anisotropic_override",
    "bfbc2_upscaler",
    "bfbc2_upscaler_sharpness",
    "swap_post_effect",
    "native_2x_msaa",
    "bfbc2_field_of_view",
    "bfbc2_shadow_distance",
    "texture_overrides",
    "readback_resolve",
    "async_shader_compilation",
    "store_shaders",
    "bfbc2_native_render_mode",
    "input_backend",
    "mnk_mode",
    "audio_device_sample_frames",
};

// Held while a report handles a swap, so Shutdown cannot return while the
// command-processor thread is still using it.
std::mutex g_active_mutex;
SessionReport* g_active_report = nullptr;

std::string SettingsText() {
  std::string text;
  for (const std::string_view name : kReportedSettings) {
    const rex::cvar::FlagEntry* entry = rex::cvar::GetFlagInfo(name);
    if (!entry) {
      continue;
    }
    if (!text.empty()) {
      text += ", ";
    }
    const std::string value = entry->getter();
    text += fmt::format("{}={}", name, value.empty() ? "(default)" : value);
  }
  return text;
}

#ifdef _WIN32
std::string Utf8FromWide(const wchar_t* text) {
  const int bytes =
      WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
  if (bytes <= 1) {
    return {};
  }
  std::string result(size_t(bytes), '\0');
  WideCharToMultiByte(CP_UTF8, 0, text, -1, result.data(), bytes, nullptr,
                      nullptr);
  result.resize(size_t(bytes - 1));
  return result;
}

std::string RegistryString(const wchar_t* key, const wchar_t* value) {
  wchar_t buffer[256] = {};
  DWORD size = sizeof(buffer);
  if (RegGetValueW(HKEY_LOCAL_MACHINE, key, value, RRF_RT_REG_SZ, nullptr,
                   buffer, &size) != ERROR_SUCCESS) {
    return "unknown";
  }
  std::string text = Utf8FromWide(buffer);
  // Processor names are padded with spaces.
  text.erase(text.find_last_not_of(' ') + 1);
  return text;
}

void LogHost() {
  MEMORYSTATUSEX memory{};
  memory.dwLength = sizeof(memory);
  const bool has_memory = GlobalMemoryStatusEx(&memory) != FALSE;
  SYSTEM_POWER_STATUS power{};
  const bool on_battery =
      GetSystemPowerStatus(&power) && power.ACLineStatus == 0;
  DEVMODEW mode{};
  mode.dmSize = sizeof(mode);
  const bool has_mode =
      EnumDisplaySettingsW(nullptr, ENUM_CURRENT_SETTINGS, &mode) != FALSE;
  REXLOG_INFO(
      "[Report] Host: Windows build {}, {} ({} threads), {} RAM, primary "
      "display {}, {} power",
      RegistryString(L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion",
                     L"CurrentBuildNumber"),
      RegistryString(L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0",
                     L"ProcessorNameString"),
      std::thread::hardware_concurrency(),
      has_memory ? fmt::format("{:.0f} GiB", double(memory.ullTotalPhys) /
                                                 (1024.0 * 1024.0 * 1024.0))
                 : std::string("unknown"),
      has_mode ? fmt::format("{}x{} at {} Hz", mode.dmPelsWidth,
                             mode.dmPelsHeight, mode.dmDisplayFrequency)
               : std::string("unknown"),
      on_battery ? "battery" : "mains");

  Microsoft::WRL::ComPtr<IDXGIFactory1> factory;
  if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) {
    return;
  }
  Microsoft::WRL::ComPtr<IDXGIAdapter1> adapter;
  for (UINT index = 0; SUCCEEDED(factory->EnumAdapters1(
           index, adapter.ReleaseAndGetAddressOf()));
       ++index) {
    DXGI_ADAPTER_DESC1 description{};
    if (FAILED(adapter->GetDesc1(&description)) ||
        (description.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)) {
      continue;
    }
    LARGE_INTEGER driver{};
    std::string driver_text = "unknown";
    if (SUCCEEDED(adapter->CheckInterfaceSupport(__uuidof(IDXGIDevice),
                                                 &driver))) {
      const uint64_t version = uint64_t(driver.QuadPart);
      driver_text = fmt::format("{}.{}.{}.{}", version >> 48,
                                (version >> 32) & 0xFFFF,
                                (version >> 16) & 0xFFFF, version & 0xFFFF);
    }
    REXLOG_INFO("[Report] GPU {}: {}, driver {}, {} MiB dedicated memory",
                index, Utf8FromWide(description.Description), driver_text,
                description.DedicatedVideoMemory / (1024 * 1024));
  }
}
#else
void LogHost() {}
#endif

}  // namespace

void FrameTimeStats::Add(uint64_t frame_time_us, uint32_t pipelines,
                         uint64_t pipeline_wait_us) {
  pipelines_ += pipelines;
  pipeline_wait_us_ += pipeline_wait_us;
  if (!frame_time_us) {
    return;
  }
  ++buckets_[size_t(std::min<uint64_t>(frame_time_us / kBucketMicroseconds,
                                       kBucketCount - 1))];
  ++frames_;
  total_us_ += frame_time_us;
  maximum_us_ = std::max(maximum_us_, frame_time_us);
  late_frames_ += frame_time_us > kLateFrameMicroseconds;
  long_frames_ += frame_time_us > kLongFrameMicroseconds;
}

double FrameTimeStats::FramesPerSecond() const {
  return total_us_ ? double(frames_) * 1'000'000.0 / double(total_us_) : 0.0;
}

double FrameTimeStats::PercentileMilliseconds(double quantile) const {
  if (!frames_) {
    return 0.0;
  }
  // The nearest-rank frame, reported as the upper edge of its bucket.
  const uint64_t rank = std::max<uint64_t>(
      1, uint64_t(std::ceil(std::clamp(quantile, 0.0, 1.0) * double(frames_))));
  uint64_t seen = 0;
  for (size_t bucket = 0; bucket + 1 < kBucketCount; ++bucket) {
    seen += buckets_[bucket];
    if (seen >= rank) {
      return std::min(double((bucket + 1) * kBucketMicroseconds) / 1000.0,
                      MaximumMilliseconds());
    }
  }
  return MaximumMilliseconds();
}

std::string FormatFrameTimeStats(const FrameTimeStats& stats) {
  return fmt::format(
      "{:.0f} s, {} frames, {:.1f} FPS, frame time median {:.1f} p95 {:.1f} "
      "p99 {:.1f} max {:.1f} ms, {} frames over 50 ms ({} over 100 ms), {} new "
      "pipelines, {:.0f} ms blocked on them",
      double(stats.total_microseconds()) / 1'000'000.0, stats.frames(),
      stats.FramesPerSecond(), stats.PercentileMilliseconds(0.5),
      stats.PercentileMilliseconds(0.95), stats.PercentileMilliseconds(0.99),
      stats.MaximumMilliseconds(), stats.late_frames(), stats.long_frames(),
      stats.pipelines(), stats.PipelineWaitMilliseconds());
}

SessionReport::~SessionReport() { Shutdown(); }

void SessionReport::Start(bool has_swap_timing) {
  if (started_ || !REXCVAR_GET(bfbc2_session_report)) {
    return;
  }
  REXLOG_INFO("[Report] BFBC2 Recomp {}", BFBC2_VERSION);
  LogHost();
  REXLOG_INFO("[Report] Settings: {}", SettingsText());
  if (!has_swap_timing) {
    REXLOG_INFO("[Report] Frame times are not available with this graphics system");
    return;
  }
  {
    std::lock_guard lock(g_active_mutex);
    g_active_report = this;
  }
  rex::graphics::SetSwapTimingObserver(&SessionReport::SwapThunk, this);
  started_ = true;
}

void SessionReport::Shutdown() {
  if (!started_) {
    return;
  }
  started_ = false;
  rex::graphics::SetSwapTimingObserver(nullptr, nullptr);
  std::lock_guard lock(g_active_mutex);
  if (g_active_report == this) {
    g_active_report = nullptr;
  }
  if (session_.frames()) {
    REXLOG_INFO("[Report] Whole session: {}", FormatFrameTimeStats(session_));
  }
}

void SessionReport::SwapThunk(
    const rex::graphics::SwapTimingObservation& observation, void* user_data) {
  std::lock_guard lock(g_active_mutex);
  if (g_active_report && g_active_report == user_data) {
    g_active_report->OnSwap(observation);
  }
}

void SessionReport::OnSwap(
    const rex::graphics::SwapTimingObservation& observation) {
  interval_.Add(observation.frame_time_us, observation.pipelines_requested,
                observation.pipeline_wait_us);
  session_.Add(observation.frame_time_us, observation.pipelines_requested,
               observation.pipeline_wait_us);
  if (observation.frame_time_us > FrameTimeStats::kLongFrameMicroseconds &&
      interval_long_frame_lines_ < kMaximumLongFrameLinesPerInterval) {
    ++interval_long_frame_lines_;
    REXLOG_INFO(
        "[Report] Long frame: {:.0f} ms, of which {:.0f} ms blocked on {} new "
        "pipelines{}",
        double(observation.frame_time_us) / 1000.0,
        double(observation.pipeline_wait_us) / 1000.0,
        observation.pipelines_requested,
        interval_long_frame_lines_ == kMaximumLongFrameLinesPerInterval
            ? " (further long frames are only counted until the next summary)"
            : "");
  }
  if (interval_.total_microseconds() >= kSummaryIntervalMicroseconds) {
    REXLOG_INFO("[Report] Last {}", FormatFrameTimeStats(interval_));
    interval_.Reset();
    interval_long_frame_lines_ = 0;
  }
}

}  // namespace bfbc2
