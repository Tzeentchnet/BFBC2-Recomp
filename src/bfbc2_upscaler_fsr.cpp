// bfbc2_recomp - ReXGlue Recompiled Project

#include "bfbc2_upscaler_fsr.h"

#include <algorithm>
#include <cmath>
#include <type_traits>

#include <Windows.h>

#include <fmt/format.h>
#include <rex/cvar.h>
#include <rex/filesystem.h>
#include <rex/logging.h>

REXCVAR_DECLARE(std::string, bfbc2_upscaler);
REXCVAR_DECLARE(int32_t, bfbc2_upscaler_sharpness);
REXCVAR_DECLARE(bool, bfbc2_upscaler_debug_view);

namespace bfbc2 {
namespace {

// A resized window keeps the old upscaling size for this long, because each new
// size needs new history textures.
constexpr auto kResizeDelay = std::chrono::milliseconds(400);

std::string ToUtf8(const wchar_t* text) {
  const int size = WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
  std::string result(size > 0 ? size_t(size) : 1, '\0');
  WideCharToMultiByte(CP_UTF8, 0, text, -1, result.data(), size, nullptr, nullptr);
  result.pop_back();
  return result;
}

void OnFfxMessage(uint32_t type, const wchar_t* message) {
  if (type == FFX_API_MESSAGE_TYPE_ERROR) {
    REXLOG_ERROR("FSR: {}", ToUtf8(message));
  } else {
    REXLOG_WARN("FSR: {}", ToUtf8(message));
  }
}

}  // namespace

bool FfxLibrary::Load() {
  if (tried_) {
    return loaded_;
  }
  tried_ = true;
  const auto path = rex::filesystem::GetExecutableFolder() / file_name_;
  const HMODULE library =
      LoadLibraryExW(path.c_str(), nullptr,
                     LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
  if (!library) {
    REXLOG_ERROR("Cannot load '{}' (error {})", ToUtf8(path.c_str()), GetLastError());
    return false;
  }
  const auto get = [library](auto& function, const char* name) {
    function = reinterpret_cast<std::remove_reference_t<decltype(function)>>(
        reinterpret_cast<void*>(GetProcAddress(library, name)));
    return function != nullptr;
  };
  loaded_ = get(create_context, "ffxCreateContext") &&
            get(destroy_context, "ffxDestroyContext") && get(configure, "ffxConfigure") &&
            get(query, "ffxQuery") && get(dispatch, "ffxDispatch");
  if (!loaded_) {
    REXLOG_ERROR("'{}' lacks a function of the FSR API", ToUtf8(path.c_str()));
  }
  return loaded_;
}

// Finds where everything was in the previous frame. The motion of the objects is
// known for almost all that is drawn; the rest is taken as a part of a world
// that stands still while the camera moves. Also finds where smoke and other
// see-through effects have changed the color of what is behind them: their own
// motion is not known, so that the history is of little use there.
const char kFsrMotionFunction[] = R"(
float3 Compress(float3 color) {
  color = max(color, float3(0.0, 0.0, 0.0));
  return color / (1.0 + max(color.r, max(color.g, color.b)));
}

void FindMotion(uint2 pixel) {
  float2 position = float2(pixel) + float2(0.5, 0.5);
  if (position.x > size.x || position.y > size.y) {
    return;
  }
  float2 motion = float2(0.0, 0.0);
  float2 object_motion = float2(no_object_motion, 0.0);
  if (has_object_motion != 0u) {
    object_motion = LOAD(object_motion_texture).rg;
  }
  if (has_previous != 0u && object_motion.x < no_object_motion) {
    motion = object_motion;
  } else if (has_previous != 0u) {
    float w = depth_scale / max(LOAD(depth_texture).r - depth_offset, 1.0e-9);
    float2 ndc = (position - jitter) / size * float2(2.0, -2.0) + float2(-1.0, 1.0);
    float4 current = float4(ndc * w, w, 1.0);
    float3 previous =
        float3(dot(previous_x, current), dot(previous_y, current), dot(previous_w, current));
    if (previous.z > 1.0e-4) {
      motion = clamp((previous.xy / previous.z - ndc) * float2(0.5, -0.5) * size, -size, size);
    }
  }
  STORE_MOTION(motion);

  float reactive = 0.0;
  if (has_effects != 0u) {
    float3 change = abs(Compress(LOAD(after_effects_texture).rgb) -
                        Compress(LOAD(before_effects_texture).rgb));
    // More than 0.9 shows the pixels of the smaller image.
    reactive = min(2.0 * max(change.r, max(change.g, change.b)), 0.9);
  }
  STORE_REACTIVE(reactive);
}
)";

rex::graphics::SceneDrawRole FsrUpscaler::OnDraw(const rex::graphics::GuestDrawObservation& draw) {
  if (!enabled_) {
    return rex::graphics::SceneDrawRole::kNone;
  }
  return frame_.OnDraw(draw);
}

bool FsrUpscaler::OnResolve(const rex::graphics::GuestResolveObservation& resolve) {
  return enabled_ && frame_.OnResolve(resolve);
}

void FsrUpscaler::OnSwap(bool presented) {
  // The jitter is for a frame that will be upscaled, so it starts only after
  // one was.
  history_ = presented;
  previous_camera_ = presented ? frame_.camera() : std::nullopt;
  if (presented) {
    ++jitter_index_;
  }
  UpdateJitter();
  frame_.EndFrame();
  const Clock::time_point now = Clock::now();
  frame_milliseconds_ = std::clamp(
      std::chrono::duration<float, std::milli>(now - last_swap_).count(), 1.0f, 200.0f);
  last_swap_ = now;

  const std::string mode = REXCVAR_GET(bfbc2_upscaler);
  if (mode != mode_) {
    mode_ = mode;
    failed_ = false;
  }
  enabled_ = (mode == "fsr" || mode == "fsr3") && !failed_;
}

std::optional<rex::graphics::SceneCameraChange> FsrUpscaler::GetCameraChange() const {
  const std::optional<SceneCameraView>& camera = frame_.camera();
  if (!history_ || !camera || !previous_camera_ || IsCameraCut(*previous_camera_, *camera)) {
    return std::nullopt;
  }
  return bfbc2::GetCameraChange(*previous_camera_, *camera);
}

bool FsrUpscaler::GetSceneTextures(uint32_t& color_fetch_index,
                                   std::array<uint32_t, 6>& depth_fetch) {
  if (!frame_.depth_fetch()) {
    return false;
  }
  color_fetch_index = frame_.color_fetch_index();
  depth_fetch = *frame_.depth_fetch();
  return true;
}

bool FsrUpscaler::Prepare(
    rex::graphics::SceneUpscaleRequest& request, void (*await_gpu_idle)(void* context),
    void* context, ffxCreateContextDescHeader& backend, void* device,
    const std::function<bool(const UpscaleSize& render)>& create_motion_pass) {
  const UpscaleSize render = {request.render_width, request.render_height};
  const UpscaleSize wanted = GetUpscaleSize(render, window_size_.Get());
  const bool debug = REXCVAR_GET(bfbc2_upscaler_debug_view);
  const Clock::time_point now = Clock::now();
  if (wanted != wanted_) {
    wanted_ = wanted;
    wanted_since_ = now;
  }
  const bool resize = wanted != output_ && now - wanted_since_ >= kResizeDelay;
  if (!context_ || render != render_ || mode_ != context_mode_ || debug != context_debug_ ||
      resize) {
    await_gpu_idle(context);
    DestroyContext();
    if (!CreateContext(backend, device, render, wanted, debug, create_motion_pass)) {
      DestroyContext();
      return false;
    }
  }
  request.output_width = output_.width;
  request.output_height = output_.height;
  return true;
}

FsrMotionConstants FsrUpscaler::GetMotionConstants(bool has_object_motion, float no_object_motion,
                                                   bool has_effects) {
  const std::optional<SceneCameraView>& camera = frame_.camera();
  const std::optional<rex::graphics::SceneCameraChange> camera_change = GetCameraChange();
  reset_ = !camera_change || new_context_;
  new_context_ = false;

  FsrMotionConstants constants = {};
  constants.size = {float(render_.width), float(render_.height)};
  constants.jitter = jitter_;
  constants.no_object_motion = no_object_motion;
  constants.has_object_motion = has_object_motion;
  constants.has_effects = has_effects;
  if (!reset_) {
    constants.has_previous = 1;
    constants.depth_offset = camera->depth_offset;
    constants.depth_scale = camera->depth_scale;
    constants.camera_change = *camera_change;
  }
  return constants;
}

void FsrUpscaler::Dispatch(ffxDispatchDescUpscale& dispatch) {
  const std::optional<SceneCameraView>& camera = frame_.camera();
  dispatch.header.type = FFX_API_DISPATCH_DESC_TYPE_UPSCALE;
  // Without this one too, the outlines of what was behind stay visible in smoke.
  dispatch.transparencyAndComposition = dispatch.reactive;
  dispatch.jitterOffset = {jitter_[0], jitter_[1]};
  dispatch.motionVectorScale = {1.0f, 1.0f};
  dispatch.renderSize = {render_.width, render_.height};
  dispatch.upscaleSize = {output_.width, output_.height};
  const float sharpness = float(REXCVAR_GET(bfbc2_upscaler_sharpness)) / 100.0f;
  dispatch.enableSharpening = sharpness > 0.0f;
  dispatch.sharpness = sharpness;
  dispatch.frameTimeDelta = frame_milliseconds_;
  dispatch.preExposure = 1.0f;
  dispatch.reset = reset_;
  dispatch.cameraNear = camera ? camera->near_plane() : 0.1f;
  dispatch.cameraFar = camera ? camera->far_plane() : 5000.0f;
  dispatch.cameraFovAngleVertical = 2.0f * std::atan(1.0f / (camera ? camera->scale_y : 2.4f));
  dispatch.viewSpaceToMetersFactor = 1.0f;
  dispatch.flags = context_debug_ ? FFX_UPSCALE_FLAG_DRAW_DEBUG_VIEW : 0;
  const ffxReturnCode_t result = ffx_.dispatch(&context_, &dispatch.header);
  if (result != FFX_API_RETURN_OK) {
    REXLOG_ERROR("FSR could not upscale a frame (error {})", result);
    Fail("FSR 1, because the newer FSR has failed");
  }
}

void FsrUpscaler::Fail(std::string status) {
  SetUpscalerStatus(std::move(status));
  failed_ = true;
}

void FsrUpscaler::DestroyContext() {
  if (context_) {
    ffx_.destroy_context(&context_, nullptr);
    context_ = nullptr;
  }
}

std::vector<std::pair<uint64_t, std::string>> FsrUpscaler::GetVersions(void* device) {
  uint64_t count = 0;
  ffxQueryDescGetVersions query = {};
  query.header.type = FFX_API_QUERY_DESC_TYPE_GET_VERSIONS;
  query.createDescType = FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE;
  query.device = device;
  query.outputCount = &count;
  if (ffx_.query(nullptr, &query.header) != FFX_API_RETURN_OK || !count) {
    return {};
  }
  std::vector<uint64_t> ids(count);
  std::vector<const char*> names(count);
  query.versionIds = ids.data();
  query.versionNames = names.data();
  if (ffx_.query(nullptr, &query.header) != FFX_API_RETURN_OK) {
    return {};
  }
  std::vector<std::pair<uint64_t, std::string>> versions;
  for (size_t i = 0; i < std::min<size_t>(count, ids.size()); ++i) {
    versions.emplace_back(ids[i], names[i] ? names[i] : "");
  }
  return versions;
}

bool FsrUpscaler::CreateContext(
    ffxCreateContextDescHeader& backend, void* device, const UpscaleSize& render,
    const UpscaleSize& output, bool debug,
    const std::function<bool(const UpscaleSize& render)>& create_motion_pass) {
  context_mode_ = mode_;
  context_debug_ = debug;
  if (!ffx_.Load()) {
    Fail(fmt::format("FSR 1, because {} is missing", ffx_.file_name()));
    return false;
  }

  ffxCreateContextDescUpscale create = {};
  create.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE;
  create.flags = FFX_UPSCALE_ENABLE_HIGH_DYNAMIC_RANGE | FFX_UPSCALE_ENABLE_DEPTH_INVERTED |
                 FFX_UPSCALE_ENABLE_AUTO_EXPOSURE;
  if (debug) {
    create.flags |= FFX_UPSCALE_ENABLE_DEBUG_CHECKING | FFX_UPSCALE_ENABLE_DEBUG_VISUALIZATION;
  }
  create.maxRenderSize = {render.width, render.height};
  create.maxUpscaleSize = {output.width, output.height};
  create.fpMessage = &OnFfxMessage;
  ffxCreateContextDescUpscaleVersion api_version = {};
  api_version.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE_VERSION;
  api_version.version = FFX_UPSCALER_VERSION;
  ffxOverrideVersion override_version = {};
  override_version.header.type = FFX_API_DESC_TYPE_OVERRIDE_VERSION;
  create.header.pNext = &backend;
  backend.pNext = &api_version.header;

  std::string available;
  for (const auto& [id, name] : GetVersions(device)) {
    available += (available.empty() ? "" : ", ") + name;
    // Without an override, the newest version that the card supports is used.
    if (mode_ == "fsr3" && name.starts_with("3.") && !override_version.versionId) {
      override_version.versionId = id;
      api_version.header.pNext = &override_version.header;
    }
  }
  REXLOG_INFO("FSR versions for this graphics card: {}", available);

  const ffxReturnCode_t result = ffx_.create_context(&context_, &create.header, nullptr);
  if (result != FFX_API_RETURN_OK) {
    REXLOG_ERROR("Cannot create the FSR upscaler (error {})", result);
    Fail("FSR 1, because the graphics card or its driver cannot use a newer one");
    context_ = nullptr;
    return false;
  }
  ffxQueryGetProviderVersion version = {};
  version.header.type = FFX_API_QUERY_DESC_TYPE_GET_PROVIDER_VERSION;
  const bool has_version =
      ffx_.query(&context_, &version.header) == FFX_API_RETURN_OK && version.versionName;

  if (!create_motion_pass(render)) {
    Fail("FSR 1, because there is not enough graphics memory for a newer one");
    return false;
  }

  ffxQueryDescUpscaleGetJitterPhaseCount phases = {};
  phases.header.type = FFX_API_QUERY_DESC_TYPE_UPSCALE_GETJITTERPHASECOUNT;
  phases.renderWidth = render.width;
  phases.displayWidth = output.width;
  phases.pOutPhaseCount = &jitter_phase_count_;
  if (ffx_.query(&context_, &phases.header) != FFX_API_RETURN_OK || jitter_phase_count_ < 1) {
    jitter_phase_count_ = 32;
  }
  render_ = render;
  output_ = output;
  new_context_ = true;
  SetUpscalerStatus(fmt::format("FSR {}, {}x{} to {}x{}", has_version ? version.versionName : "?",
                                render.width, render.height, output.width, output.height));
  return true;
}

void FsrUpscaler::UpdateJitter() {
  jitter_ = {};
  if (history_ && context_ && enabled_) {
    ffxQueryDescUpscaleGetJitterOffset query = {};
    query.header.type = FFX_API_QUERY_DESC_TYPE_UPSCALE_GETJITTEROFFSET;
    query.index = int32_t(jitter_index_ % uint32_t(jitter_phase_count_));
    query.phaseCount = jitter_phase_count_;
    query.pOutX = &jitter_[0];
    query.pOutY = &jitter_[1];
    if (ffx_.query(&context_, &query.header) != FFX_API_RETURN_OK) {
      jitter_ = {};
    }
    jitter_ndc_ = {2.0f * jitter_[0] / float(render_.width),
                   -2.0f * jitter_[1] / float(render_.height)};
    mip_bias_ = std::log2(float(render_.width) / float(output_.width)) - 1.0f;
  } else {
    jitter_ndc_ = {};
    mip_bias_ = 0.0f;
  }
}

}  // namespace bfbc2
