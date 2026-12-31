// bfbc2_recomp - ReXGlue Recompiled Project
//
// The scene upscaler with AMD's FSR SDK 2.4, without the parts that depend on
// the graphics API. AMD's signed upscaler DLLs hold several versions of FSR, and
// pick FSR 4 with the model that suits the graphics card, or FSR 3.1 if the card
// can't run FSR 4.

#pragma once

#include <array>
#include <chrono>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <ffx_api.h>
#include <ffx_upscale.h>

#include <rex/graphics/scene_upscaler.h>

#include "bfbc2_scene_frame.h"
#include "bfbc2_upscaler.h"

namespace bfbc2 {

// AMD's API, loaded from beside the executable when it's first needed.
class FfxLibrary {
 public:
  explicit FfxLibrary(const char* file_name) : file_name_(file_name) {}

  // Tries only once.
  bool Load();
  const char* file_name() const { return file_name_; }

  PfnFfxCreateContext create_context = nullptr;
  PfnFfxDestroyContext destroy_context = nullptr;
  PfnFfxConfigure configure = nullptr;
  PfnFfxQuery query = nullptr;
  PfnFfxDispatch dispatch = nullptr;

 private:
  const char* file_name_;
  bool tried_ = false;
  bool loaded_ = false;
};

// The constants of the motion shader, for 8x8 pixels in each thread group.
struct FsrMotionConstants {
  rex::graphics::SceneCameraChange camera_change;
  std::array<float, 2> size;
  std::array<float, 2> jitter;
  float depth_offset;
  float depth_scale;
  float no_object_motion;
  uint32_t has_previous;
  uint32_t has_object_motion;
  uint32_t has_effects;
};

// The part of the motion shader that is the same in HLSL and GLSL: the function
// FindMotion(uint2 pixel). Before it must come the constants with the names
// above, the HLSL names of the vector types, LOAD(texture) for the pixel of
// depth_texture, object_motion_texture, before_effects_texture and
// after_effects_texture, and STORE_MOTION(float2) and STORE_REACTIVE(float).
extern const char kFsrMotionFunction[];

class FsrUpscaler : public rex::graphics::SceneUpscaler {
 public:
  rex::graphics::SceneDrawRole OnDraw(const rex::graphics::GuestDrawObservation& draw) override;
  rex::graphics::SceneColorCopy GetColorCopy() const override { return frame_.color_copy(); }
  bool OnResolve(const rex::graphics::GuestResolveObservation& resolve) override;
  void OnSwap(bool presented) override;

  bool IsEnabled() const override { return enabled_; }
  std::array<float, 2> GetJitterNdc() const override { return jitter_ndc_; }
  float GetMipBias() const override { return mip_bias_; }
  bool NeedsObjectMotion() const override { return enabled_ && context_; }
  // Nothing if there's no history to use.
  std::optional<rex::graphics::SceneCameraChange> GetCameraChange() const override;
  bool GetSceneTextures(uint32_t& color_fetch_index,
                        std::array<uint32_t, 6>& depth_fetch) override;

 protected:
  // The library is AMD's loader DLL for the graphics API.
  FsrUpscaler(const WindowSize& window_size, const char* library)
      : window_size_(window_size), ffx_(library) {}

  // Creates the FSR context again if something has changed. The backend is the
  // description of the graphics API for AMD's API, and the device what AMD's
  // API takes as one. create_motion_pass makes the textures of the motion pass.
  bool Prepare(rex::graphics::SceneUpscaleRequest& request,
               void (*await_gpu_idle)(void* context), void* context,
               ffxCreateContextDescHeader& backend, void* device,
               const std::function<bool(const UpscaleSize& render)>& create_motion_pass);

  // Starts the upscaling of a frame.
  FsrMotionConstants GetMotionConstants(bool has_object_motion, float no_object_motion,
                                        bool has_effects);
  // Records it. The caller has set the command list and the textures.
  void Dispatch(ffxDispatchDescUpscale& dispatch);

  // Uses FSR 1 until the setting is changed.
  void Fail(std::string status);

  // The GPU must be idle.
  void DestroyContext();

 private:
  bool CreateContext(ffxCreateContextDescHeader& backend, void* device, const UpscaleSize& render,
                     const UpscaleSize& output, bool debug,
                     const std::function<bool(const UpscaleSize& render)>& create_motion_pass);
  // The IDs and names of the versions that the DLL has for this graphics card.
  std::vector<std::pair<uint64_t, std::string>> GetVersions(void* device);
  void UpdateJitter();

  using Clock = std::chrono::steady_clock;

  const WindowSize& window_size_;
  FfxLibrary ffx_;
  ffxContext context_ = nullptr;
  std::string context_mode_;
  bool context_debug_ = false;
  bool new_context_ = false;
  UpscaleSize render_;
  UpscaleSize output_;
  UpscaleSize wanted_;
  Clock::time_point wanted_since_;

  std::string mode_ = "off";
  bool enabled_ = false;
  bool failed_ = false;

  SceneFrameTracker frame_;
  std::optional<SceneCameraView> previous_camera_;
  bool history_ = false;
  bool reset_ = false;
  Clock::time_point last_swap_;
  float frame_milliseconds_ = 33.3f;

  int32_t jitter_phase_count_ = 32;
  uint32_t jitter_index_ = 0;
  std::array<float, 2> jitter_ = {};
  std::array<float, 2> jitter_ndc_ = {};
  float mip_bias_ = 0.0f;
};

}  // namespace bfbc2
