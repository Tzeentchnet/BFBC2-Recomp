// bfbc2_recomp - ReXGlue Recompiled Project

#include "bfbc2_frame_capture.h"

#include <algorithm>
#include <mutex>
#include <span>

#include <rex/crypto/sha256.h>
#include <rex/graphics/native_guest_renderer.h>
#include <rex/logging.h>
#include <rex/runtime.h>

namespace bfbc2 {
namespace {

constexpr char kGameSha256[] =
    "d42a913aeb1ae6ff1251d7b4913c8bba046426912a8a9c058f43bd0ec8d27b31";

std::mutex g_frame_boundary_mutex;
FrameCapture *g_active_capture = nullptr;

} // namespace

FrameCapture::~FrameCapture() { Shutdown(); }

bool FrameCapture::Start(rex::Runtime &runtime) {
  if (started_) {
    return runtime_ == &runtime;
  }
  runtime_ = &runtime;
  const auto game_path = runtime.game_data_root() / "Game.xex";
  const std::string game_hash = rex::crypto::sha256_file(game_path);
  if (game_hash.empty()) {
    REXLOG_ERROR("BFBC2 frame capture cannot hash '{}'",
                 game_path.string());
    runtime_ = nullptr;
    return false;
  }
  if (game_hash != kGameSha256) {
    REXLOG_ERROR(
        "BFBC2 frame capture does not support Game.xex SHA-256 {}",
        game_hash);
    runtime_ = nullptr;
    return false;
  }
  revision_verified_ = true;
  {
    std::lock_guard lock(g_frame_boundary_mutex);
    g_active_capture = this;
  }
  rex::graphics::SetGuestFrameBoundaryObserver(
      &FrameCapture::FrameBoundaryThunk, this);
  rex::graphics::SetGuestDrawObserver(&FrameCapture::DrawThunk, this);
  started_ = true;
  REXLOG_INFO(
      "BFBC2 frame capture registered revision-checked guest frame boundary "
      "for Game.xex SHA-256 {}",
      kGameSha256);
  return true;
}

bool FrameCapture::OnPostLaunchModule() {
  if (!started_ || !runtime_) {
    REXLOG_ERROR("BFBC2 frame capture received a module before startup");
    return false;
  }
  return true;
}

void FrameCapture::Shutdown() {
  if (!started_) {
    return;
  }
  rex::graphics::SetGuestFrameBoundaryObserver(nullptr, nullptr);
  rex::graphics::SetGuestDrawObserver(nullptr, nullptr);
  {
    std::lock_guard lock(g_frame_boundary_mutex);
    if (g_active_capture == this) {
      g_active_capture = nullptr;
    }
  }
  collector_.Reset();
  runtime_ = nullptr;
  frame_token_ = 0;
  started_ = false;
  revision_verified_ = false;
  first_frame_logged_ = false;
  first_complete_frame_logged_ = false;
  first_draw_logged_ = false;
  first_camera_logged_ = false;
  cached_camera_.reset();
  cached_camera_constants_.fill(0);
  has_cached_camera_constants_ = false;
}

void FrameCapture::FrameBoundaryThunk(void *user_data) {
  std::lock_guard lock(g_frame_boundary_mutex);
  if (g_active_capture == user_data) {
    g_active_capture->OnFrameBoundary();
  }
}

void FrameCapture::DrawThunk(
    const rex::graphics::GuestDrawObservation &observation,
    void *user_data) {
  std::lock_guard lock(g_frame_boundary_mutex);
  if (g_active_capture == user_data) {
    g_active_capture->OnGuestDraw(observation);
  }
}

void FrameCapture::OnFrameBoundary() {
  if (cached_camera_) {
    collector_.RecordCamera(cached_camera_->camera);
  }
  const auto snapshot = collector_.Publish(++frame_token_);
  if (!first_frame_logged_) {
    REXLOG_INFO(
        "BFBC2 scene publication reached guest frame token {} "
        "(snapshot state {})",
        snapshot->frame_token, static_cast<uint32_t>(snapshot->state));
    first_frame_logged_ = true;
  }
  if (snapshot->complete() && !first_complete_frame_logged_) {
    REXLOG_INFO(
        "BFBC2 scene publication completed at guest frame token {} "
        "with {} static instances",
        snapshot->frame_token, snapshot->static_instances->size());
    first_complete_frame_logged_ = true;
  }
}

void FrameCapture::OnGuestDraw(
    const rex::graphics::GuestDrawObservation &observation) {
  constexpr size_t kFirstCameraWord = 188 * 4;
  if (!first_draw_logged_) {
    REXLOG_INFO(
        "BFBC2 draw-scoped Xenos observation active (pitch {}, {} "
        "indices, VS {}, PS {})",
        observation.surface_pitch, observation.index_count,
        observation.has_vertex_shader, observation.has_pixel_shader);
    first_draw_logged_ = true;
  }
  if (!observation.shader_float_constants ||
      observation.shader_float_constant_count < 196) {
    return;
  }

  const std::span constants(
      observation.shader_float_constants,
      size_t(observation.shader_float_constant_count) * 4);
  const std::span camera_constants =
      constants.subspan(kFirstCameraWord,
                        cached_camera_constants_.size());
  const bool constants_unchanged =
      has_cached_camera_constants_ &&
      std::equal(camera_constants.begin(), camera_constants.end(),
                 cached_camera_constants_.begin());
  if (constants_unchanged) {
    return;
  }

  std::copy(camera_constants.begin(), camera_constants.end(),
            cached_camera_constants_.begin());
  has_cached_camera_constants_ = true;
  const auto candidate = DecodeXenosCameraConstants(constants);
  if (!candidate) {
    return;
  }

  cached_camera_ = candidate;
  if (!first_camera_logged_) {
    REXLOG_INFO(
        "BFBC2 captured draw-scoped camera from Xenos c188-c195 "
        "at position ({:.3f}, {:.3f}, {:.3f}), surface pitch {}, "
        "{} indices",
        cached_camera_->camera_to_world[12],
        cached_camera_->camera_to_world[13],
        cached_camera_->camera_to_world[14],
        observation.surface_pitch, observation.index_count);
    first_camera_logged_ = true;
  }
}

} // namespace bfbc2
