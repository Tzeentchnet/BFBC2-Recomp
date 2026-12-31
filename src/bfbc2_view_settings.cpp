#include "bfbc2_view_settings.h"

#include <bit>
#include <chrono>
#include <cstdint>
#include <optional>

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/runtime.h>
#include <rex/system/function_dispatcher.h>

#include "generated/default/bfbc2_recomp_init.h"

#include "bfbc2_undergrowth.h"
#include "bfbc2_view_options.h"

REXCVAR_DEFINE_INT32(bfbc2_field_of_view, bfbc2::kDefaultFieldOfView, "BFBC2",
                     "Horizontal field of view in degrees on a 16:9 screen; 73 is the game's own")
    .range(bfbc2::kMinFieldOfView, bfbc2::kMaxFieldOfView);
REXCVAR_DEFINE_INT32(bfbc2_shadow_distance, bfbc2::kDefaultShadowDistance, "BFBC2",
                     "Distance in meters up to which shadows are drawn; 100 is the game's own")
    .range(bfbc2::kMinShadowDistance, bfbc2::kMaxShadowDistance);

namespace bfbc2 {
namespace {

// Game.xex: gives the renderer the camera of the next frame. The renderer keeps
// a copy of the camera, with the limits of its settings applied to it.
constexpr uint32_t kSetRenderCameraAddress = 0x82D83B60;
constexpr uint32_t kRendererCamera = 16;
constexpr uint32_t kCameraAngle = 12;  // Radians from top to bottom.
constexpr uint32_t kSetCameraAngleAddress = 0x833ABDA8;

// Game.xex: the "WorldRender" settings, which the renderer reads every frame.
constexpr uint32_t kWorldRenderSettingsPointer = 0x836F5104;
constexpr uint32_t kWorldRenderSettingsVtable = 0x82A91DCC;
constexpr uint32_t kShadowmapViewDistance = 168;

PPCFunc* g_set_render_camera = nullptr;
PPCFunc* g_set_camera_angle = nullptr;

float LoadFloat(uint8_t* base, uint32_t address) {
  return std::bit_cast<float>(uint32_t(REX_LOAD_U32(address)));
}

void ApplyShadowDistance(uint8_t* base) {
  static GameValueOverride value;  // Only one thread sets the camera.
  const uint32_t settings = REX_LOAD_U32(kWorldRenderSettingsPointer);
  if (!settings || REX_LOAD_U32(settings) != kWorldRenderSettingsVtable) {
    return;
  }
  const int distance = REXCVAR_GET(bfbc2_shadow_distance);
  const auto change = value.Update(
      settings, LoadFloat(base, settings + kShadowmapViewDistance),
      distance != kDefaultShadowDistance ? std::optional(float(distance)) : std::nullopt);
  if (change) {
    REX_STORE_U32(settings + kShadowmapViewDistance, std::bit_cast<uint32_t>(*change));
  }
}

void SetRenderCamera(PPCContext& ctx, uint8_t* base) {
  const uint32_t camera = ctx.r3.u32 + kRendererCamera;
  g_set_render_camera(ctx, base);

  const int field_of_view = REXCVAR_GET(bfbc2_field_of_view);
  if (field_of_view != kDefaultFieldOfView) {
    const PPCContext saved = ctx;
    ctx.r3.u64 = camera;
    ctx.f1.f64 = ScaleCameraAngle(LoadFloat(base, camera + kCameraAngle), field_of_view);
    g_set_camera_angle(ctx, base);
    ctx = saved;
  }
  ApplyShadowDistance(base);
}

bool Install(rex::runtime::FunctionDispatcher& dispatcher) {
  g_set_camera_angle = dispatcher.GetFunction(kSetCameraAngleAddress);
  g_set_render_camera = dispatcher.GetFunction(kSetRenderCameraAddress);
  return g_set_camera_angle && g_set_render_camera &&
         dispatcher.SetFunction(kSetRenderCameraAddress, &SetRenderCamera);
}

}  // namespace

void ViewSettings::Start(rex::Runtime* runtime) {
  if (thread_.joinable()) {
    return;
  }
  thread_ = std::thread([this, dispatcher = runtime->function_dispatcher()] {
    std::unique_lock lock(mutex_);
    // Splash.xex has the same base address, but it ends before this function.
    while (!dispatcher->GetFunction(kSetCameraAngleAddress)) {
      if (stop_condition_.wait_for(lock, std::chrono::milliseconds(50), [this] { return stop_; })) {
        return;
      }
    }
    if (Install(*dispatcher)) {
      REXLOG_INFO("View settings: field of view {}, shadow distance {} m",
                  REXCVAR_GET(bfbc2_field_of_view), REXCVAR_GET(bfbc2_shadow_distance));
    } else {
      REXLOG_ERROR("The field of view and shadow distance settings cannot be used");
    }
    if (!InstallUndergrowthMaskFix(*dispatcher)) {
      REXLOG_ERROR("The masks of the grass cannot be waited for");
    }
  });
}

void ViewSettings::Shutdown() {
  {
    std::lock_guard lock(mutex_);
    stop_ = true;
  }
  stop_condition_.notify_all();
  if (thread_.joinable()) {
    thread_.join();
  }
}

}  // namespace bfbc2
