// bfbc2_recomp - ReXGlue Recompiled Project
//
// The scene upscaler with AMD's FSR SDK 2.4 on Direct3D 12. AMD's signed upscaler
// DLL holds several versions of FSR, and picks FSR 4 with the model that suits
// the graphics card, or FSR 3.1 if the card can't run FSR 4.

#include "bfbc2_upscaler.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstring>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <Windows.h>
#include <d3d12.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <dx12/ffx_api_dx12.h>
#include <ffx_api.h>
#include <ffx_upscale.h>

#include <fmt/format.h>
#include <rex/cvar.h>
#include <rex/filesystem.h>
#include <rex/graphics/scene_upscaler.h>
#include <rex/logging.h>

#include "bfbc2_scene_frame.h"

REXCVAR_DECLARE(std::string, bfbc2_upscaler);
REXCVAR_DECLARE(int32_t, bfbc2_upscaler_sharpness);
REXCVAR_DECLARE(bool, bfbc2_upscaler_debug_view);

namespace bfbc2 {
namespace {

using Clock = std::chrono::steady_clock;
using Microsoft::WRL::ComPtr;

constexpr D3D12_RESOURCE_STATES kReadState =
    D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;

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

// AMD's API, loaded from beside the executable when it's first needed.
class FfxLibrary {
 public:
  // Tries only once.
  bool Load() {
    if (tried_) {
      return loaded_;
    }
    tried_ = true;
    const auto path = rex::filesystem::GetExecutableFolder() / "amd_fidelityfx_loader_dx12.dll";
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

  PfnFfxCreateContext create_context = nullptr;
  PfnFfxDestroyContext destroy_context = nullptr;
  PfnFfxConfigure configure = nullptr;
  PfnFfxQuery query = nullptr;
  PfnFfxDispatch dispatch = nullptr;

 private:
  bool tried_ = false;
  bool loaded_ = false;
};

// Finds where everything was in the previous frame. The motion of the objects is
// known for almost all that is drawn; the rest is taken as a part of a world
// that stands still while the camera moves. Also finds where smoke and other
// see-through effects have changed the color of what is behind them: their own
// motion is not known, so that the history is of little use there.
constexpr char kMotionShader[] = R"(
cbuffer Constants : register(b0) {
  // The rows of SceneCameraChange.
  float4 previous_x;
  float4 previous_y;
  float4 previous_w;
  float2 size;
  float2 jitter;
  float depth_offset;
  float depth_scale;
  float no_object_motion;
  uint has_previous;
  uint has_object_motion;
  uint has_effects;
};
Texture2D<float> depth_texture : register(t0);
Texture2D<float2> object_motion_texture : register(t1);
Texture2D<float4> before_effects_texture : register(t2);
Texture2D<float4> after_effects_texture : register(t3);
RWTexture2D<float2> motion_texture : register(u0);
RWTexture2D<unorm float> reactive_texture : register(u1);

float3 LoadCompressed(Texture2D<float4> color_texture, uint2 pixel) {
  float3 color = max(color_texture[pixel].rgb, 0.0);
  return color / (1.0 + max(color.r, max(color.g, color.b)));
}

[numthreads(8, 8, 1)]
void main(uint2 pixel : SV_DispatchThreadID) {
  if (any(float2(pixel) >= size)) {
    return;
  }
  float2 motion = 0.0;
  float2 object_motion = has_object_motion ? object_motion_texture[pixel] : no_object_motion;
  if (has_previous && object_motion.x < no_object_motion) {
    motion = object_motion;
  } else if (has_previous) {
    float w = depth_scale / max(depth_texture[pixel] - depth_offset, 1.0e-9);
    float2 ndc = (float2(pixel) + 0.5 - jitter) / size * float2(2.0, -2.0) + float2(-1.0, 1.0);
    float4 position = float4(ndc * w, w, 1.0);
    float3 previous =
        float3(dot(previous_x, position), dot(previous_y, position), dot(previous_w, position));
    if (previous.z > 1.0e-4) {
      motion = clamp((previous.xy / previous.z - ndc) * float2(0.5, -0.5) * size, -size, size);
    }
  }
  motion_texture[pixel] = motion;

  float reactive = 0.0;
  if (has_effects) {
    float3 change = abs(LoadCompressed(after_effects_texture, pixel) -
                        LoadCompressed(before_effects_texture, pixel));
    // More than 0.9 shows the pixels of the smaller image.
    reactive = min(2.0 * max(change.r, max(change.g, change.b)), 0.9);
  }
  reactive_texture[pixel] = reactive;
}
)";

struct MotionConstants {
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
constexpr UINT kMotionConstantCount = sizeof(MotionConstants) / sizeof(uint32_t);

class MotionPass {
 public:
  bool Create(ID3D12Device* device, uint32_t width, uint32_t height) {
    if (!pipeline_ && !CreatePipeline(device)) {
      return false;
    }
    D3D12_HEAP_PROPERTIES heap = {};
    heap.Type = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC desc = {};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    desc.Width = width;
    desc.Height = height;
    desc.DepthOrArraySize = 1;
    desc.MipLevels = 1;
    desc.SampleDesc.Count = 1;
    desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    const auto create = [&](DXGI_FORMAT format, ComPtr<ID3D12Resource>& texture) {
      desc.Format = format;
      texture.Reset();
      return SUCCEEDED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
                                                       kReadState, nullptr,
                                                       IID_PPV_ARGS(&texture)));
    };
    return create(DXGI_FORMAT_R16G16_FLOAT, motion_) && create(DXGI_FORMAT_R8_UNORM, reactive_);
  }

  void Release() { *this = MotionPass(); }

  // Leaves the textures in kReadState.
  void Record(const rex::graphics::SceneUpscaleInputsD3D12& inputs,
              const MotionConstants& constants) {
    ID3D12Device* device = inputs.device;
    ID3D12GraphicsCommandList* list = inputs.command_list;
    // The textures may be other ones in each frame.
    const UINT slot = next_slot_++ % kSlotCount;
    D3D12_CPU_DESCRIPTOR_HANDLE cpu = heap_->GetCPUDescriptorHandleForHeapStart();
    cpu.ptr += SIZE_T(slot) * kDescriptorCount * descriptor_size_;
    D3D12_GPU_DESCRIPTOR_HANDLE gpu = heap_->GetGPUDescriptorHandleForHeapStart();
    gpu.ptr += UINT64(slot) * kDescriptorCount * descriptor_size_;
    D3D12_SHADER_RESOURCE_VIEW_DESC srv = {};
    srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    srv.Texture2D.MipLevels = 1;
    const auto create_srv = [&](ID3D12Resource* texture, DXGI_FORMAT format) {
      srv.Format = format;
      device->CreateShaderResourceView(texture, &srv, cpu);
      cpu.ptr += descriptor_size_;
    };
    create_srv(inputs.depth, DXGI_FORMAT_R32_FLOAT);
    create_srv(inputs.object_motion, DXGI_FORMAT_R16G16_FLOAT);
    create_srv(inputs.color_before_effects, DXGI_FORMAT_R16G16B16A16_FLOAT);
    create_srv(inputs.color_after_effects ? inputs.color_after_effects : inputs.color,
               DXGI_FORMAT_R16G16B16A16_FLOAT);
    for (ID3D12Resource* texture : {motion_.Get(), reactive_.Get()}) {
      device->CreateUnorderedAccessView(texture, nullptr, nullptr, cpu);
      cpu.ptr += descriptor_size_;
    }

    Transition(list, kReadState, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    ID3D12DescriptorHeap* heaps[] = {heap_.Get()};
    list->SetDescriptorHeaps(1, heaps);
    list->SetComputeRootSignature(root_signature_.Get());
    list->SetPipelineState(pipeline_.Get());
    list->SetComputeRoot32BitConstants(0, kMotionConstantCount, &constants, 0);
    list->SetComputeRootDescriptorTable(1, gpu);
    list->Dispatch((UINT(constants.size[0]) + 7) / 8, (UINT(constants.size[1]) + 7) / 8, 1);
    Transition(list, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, kReadState);
  }

  ID3D12Resource* motion() const { return motion_.Get(); }
  // 0 to 0.9: how little the history should be used.
  ID3D12Resource* reactive() const { return reactive_.Get(); }

 private:
  // More than the frames that the GPU can be behind.
  static constexpr UINT kSlotCount = 8;
  static constexpr UINT kTextureCount = 4;
  static constexpr UINT kOutputCount = 2;
  static constexpr UINT kDescriptorCount = kTextureCount + kOutputCount;

  bool CreatePipeline(ID3D12Device* device) {
    ComPtr<ID3DBlob> shader, errors;
    if (FAILED(D3DCompile(kMotionShader, sizeof(kMotionShader) - 1, "bfbc2_motion", nullptr,
                          nullptr, "main", "cs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &shader,
                          &errors))) {
      REXLOG_ERROR("Cannot compile the motion shader: {}",
                   errors ? static_cast<const char*>(errors->GetBufferPointer()) : "");
      return false;
    }
    D3D12_DESCRIPTOR_RANGE ranges[2] = {};
    ranges[0].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    ranges[0].NumDescriptors = kTextureCount;
    ranges[1].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_UAV;
    ranges[1].NumDescriptors = kOutputCount;
    ranges[1].OffsetInDescriptorsFromTableStart = kTextureCount;
    D3D12_ROOT_PARAMETER parameters[2] = {};
    parameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    parameters[0].Constants.Num32BitValues = kMotionConstantCount;
    parameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    parameters[1].DescriptorTable.NumDescriptorRanges = 2;
    parameters[1].DescriptorTable.pDescriptorRanges = ranges;
    D3D12_ROOT_SIGNATURE_DESC root_desc = {};
    root_desc.NumParameters = 2;
    root_desc.pParameters = parameters;
    ComPtr<ID3DBlob> root_blob;
    if (FAILED(D3D12SerializeRootSignature(&root_desc, D3D_ROOT_SIGNATURE_VERSION_1, &root_blob,
                                           &errors)) ||
        FAILED(device->CreateRootSignature(0, root_blob->GetBufferPointer(),
                                           root_blob->GetBufferSize(),
                                           IID_PPV_ARGS(&root_signature_)))) {
      return false;
    }
    D3D12_COMPUTE_PIPELINE_STATE_DESC pipeline_desc = {};
    pipeline_desc.pRootSignature = root_signature_.Get();
    pipeline_desc.CS = {shader->GetBufferPointer(), shader->GetBufferSize()};
    D3D12_DESCRIPTOR_HEAP_DESC heap_desc = {};
    heap_desc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    heap_desc.NumDescriptors = kSlotCount * kDescriptorCount;
    heap_desc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    descriptor_size_ =
        device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    return SUCCEEDED(device->CreateDescriptorHeap(&heap_desc, IID_PPV_ARGS(&heap_))) &&
           SUCCEEDED(device->CreateComputePipelineState(&pipeline_desc, IID_PPV_ARGS(&pipeline_)));
  }

  void Transition(ID3D12GraphicsCommandList* list, D3D12_RESOURCE_STATES before,
                  D3D12_RESOURCE_STATES after) {
    D3D12_RESOURCE_BARRIER barriers[kOutputCount] = {};
    barriers[0].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barriers[0].Transition.pResource = motion_.Get();
    barriers[0].Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    barriers[0].Transition.StateBefore = before;
    barriers[0].Transition.StateAfter = after;
    barriers[1] = barriers[0];
    barriers[1].Transition.pResource = reactive_.Get();
    list->ResourceBarrier(kOutputCount, barriers);
  }

  ComPtr<ID3D12RootSignature> root_signature_;
  ComPtr<ID3D12PipelineState> pipeline_;
  ComPtr<ID3D12DescriptorHeap> heap_;
  ComPtr<ID3D12Resource> motion_;
  ComPtr<ID3D12Resource> reactive_;
  UINT descriptor_size_ = 0;
  UINT next_slot_ = 0;
};

class FsrUpscaler final : public rex::graphics::SceneUpscaler {
 public:
  explicit FsrUpscaler(const WindowSize& window_size) : window_size_(window_size) {}

  rex::graphics::SceneDrawRole OnDraw(
      const rex::graphics::GuestDrawObservation& draw) override {
    if (!enabled_) {
      return rex::graphics::SceneDrawRole::kNone;
    }
    return frame_.OnDraw(draw);
  }

  rex::graphics::SceneColorCopy GetColorCopy() const override { return frame_.color_copy(); }

  bool OnResolve(const rex::graphics::GuestResolveObservation& resolve) override {
    return enabled_ && frame_.OnResolve(resolve);
  }

  void OnSwap(bool presented) override {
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

  bool IsEnabled() const override { return enabled_; }
  std::array<float, 2> GetJitterNdc() const override { return jitter_ndc_; }
  float GetMipBias() const override { return mip_bias_; }
  bool NeedsObjectMotion() const override { return enabled_ && context_; }

  // Nothing if there's no history to use.
  std::optional<rex::graphics::SceneCameraChange> GetCameraChange() const override {
    const std::optional<SceneCameraView>& camera = frame_.camera();
    if (!history_ || !camera || !previous_camera_ || IsCameraCut(*previous_camera_, *camera)) {
      return std::nullopt;
    }
    return bfbc2::GetCameraChange(*previous_camera_, *camera);
  }

  bool GetSceneTextures(uint32_t& color_fetch_index,
                        std::array<uint32_t, 6>& depth_fetch) override {
    if (!frame_.depth_fetch()) {
      return false;
    }
    color_fetch_index = frame_.color_fetch_index();
    depth_fetch = *frame_.depth_fetch();
    return true;
  }

  bool PrepareD3D12(ID3D12Device* device, rex::graphics::SceneUpscaleRequest& request,
                    void (*await_gpu_idle)(void* context), void* context) override {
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
      if (!CreateContext(device, render, wanted, debug)) {
        DestroyContext();
        failed_ = true;
        return false;
      }
    }
    request.output_width = output_.width;
    request.output_height = output_.height;
    return true;
  }

  void RecordD3D12(const rex::graphics::SceneUpscaleInputsD3D12& inputs) override {
    const std::optional<SceneCameraView>& camera = frame_.camera();
    const std::optional<rex::graphics::SceneCameraChange> camera_change = GetCameraChange();
    const bool reset = !camera_change || new_context_;
    new_context_ = false;

    MotionConstants constants = {};
    constants.size = {float(inputs.render_width), float(inputs.render_height)};
    constants.jitter = jitter_;
    constants.has_object_motion = inputs.object_motion != nullptr;
    constants.no_object_motion = inputs.kNoObjectMotion;
    constants.has_effects = inputs.color_before_effects != nullptr;
    if (!reset) {
      constants.has_previous = 1;
      constants.depth_offset = camera->depth_offset;
      constants.depth_scale = camera->depth_scale;
      constants.camera_change = *camera_change;
    }
    motion_pass_.Record(inputs, constants);

    ffxDispatchDescUpscale dispatch = {};
    dispatch.header.type = FFX_API_DISPATCH_DESC_TYPE_UPSCALE;
    dispatch.commandList = inputs.command_list;
    dispatch.color =
        ffxApiGetResourceDX12(inputs.color, FFX_API_RESOURCE_STATE_PIXEL_COMPUTE_READ);
    dispatch.depth =
        ffxApiGetResourceDX12(inputs.depth, FFX_API_RESOURCE_STATE_PIXEL_COMPUTE_READ);
    dispatch.motionVectors =
        ffxApiGetResourceDX12(motion_pass_.motion(), FFX_API_RESOURCE_STATE_PIXEL_COMPUTE_READ);
    dispatch.reactive =
        ffxApiGetResourceDX12(motion_pass_.reactive(), FFX_API_RESOURCE_STATE_PIXEL_COMPUTE_READ);
    // Without this one too, the outlines of what was behind stay visible in smoke.
    dispatch.transparencyAndComposition = dispatch.reactive;
    dispatch.output = ffxApiGetResourceDX12(inputs.output, FFX_API_RESOURCE_STATE_UNORDERED_ACCESS);
    dispatch.jitterOffset = {jitter_[0], jitter_[1]};
    dispatch.motionVectorScale = {1.0f, 1.0f};
    dispatch.renderSize = {inputs.render_width, inputs.render_height};
    dispatch.upscaleSize = {inputs.output_width, inputs.output_height};
    const float sharpness = float(REXCVAR_GET(bfbc2_upscaler_sharpness)) / 100.0f;
    dispatch.enableSharpening = sharpness > 0.0f;
    dispatch.sharpness = sharpness;
    dispatch.frameTimeDelta = frame_milliseconds_;
    dispatch.preExposure = 1.0f;
    dispatch.reset = reset;
    dispatch.cameraNear = camera ? camera->near_plane() : 0.1f;
    dispatch.cameraFar = camera ? camera->far_plane() : 5000.0f;
    dispatch.cameraFovAngleVertical = 2.0f * std::atan(1.0f / (camera ? camera->scale_y : 2.4f));
    dispatch.viewSpaceToMetersFactor = 1.0f;
    dispatch.flags = context_debug_ ? FFX_UPSCALE_FLAG_DRAW_DEBUG_VIEW : 0;
    const ffxReturnCode_t result = ffx_.dispatch(&context_, &dispatch.header);
    if (result != FFX_API_RETURN_OK) {
      REXLOG_ERROR("FSR could not upscale a frame (error {})", result);
      SetUpscalerStatus("FSR 1, because the newer FSR has failed");
      failed_ = true;
    }
  }

  void ReleaseD3D12() override {
    DestroyContext();
    motion_pass_.Release();
  }

 private:
  // The IDs and names of the versions that the DLL has for this graphics card.
  std::vector<std::pair<uint64_t, std::string>> GetVersions(ID3D12Device* device) {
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

  bool CreateContext(ID3D12Device* device, const UpscaleSize& render, const UpscaleSize& output,
                     bool debug) {
    context_mode_ = mode_;
    context_debug_ = debug;
    if (!ffx_.Load()) {
      SetUpscalerStatus("FSR 1, because amd_fidelityfx_loader_dx12.dll is missing");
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
    ffxCreateBackendDX12Desc backend = {};
    backend.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_DX12;
    backend.device = device;
    ffxCreateContextDescUpscaleVersion api_version = {};
    api_version.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE_VERSION;
    api_version.version = FFX_UPSCALER_VERSION;
    ffxOverrideVersion override_version = {};
    override_version.header.type = FFX_API_DESC_TYPE_OVERRIDE_VERSION;
    create.header.pNext = &backend.header;
    backend.header.pNext = &api_version.header;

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

    ffxReturnCode_t result = ffx_.create_context(&context_, &create.header, nullptr);
    if (result != FFX_API_RETURN_OK) {
      REXLOG_ERROR("Cannot create the FSR upscaler (error {})", result);
      SetUpscalerStatus("FSR 1, because the graphics card or its driver cannot use a newer one");
      context_ = nullptr;
      return false;
    }
    ffxQueryGetProviderVersion version = {};
    version.header.type = FFX_API_QUERY_DESC_TYPE_GET_PROVIDER_VERSION;
    const bool has_version =
        ffx_.query(&context_, &version.header) == FFX_API_RETURN_OK && version.versionName;

    if (!motion_pass_.Create(device, render.width, render.height)) {
      SetUpscalerStatus("FSR 1, because there is not enough graphics memory for a newer one");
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

  // The GPU must be idle.
  void DestroyContext() {
    if (context_) {
      ffx_.destroy_context(&context_, nullptr);
      context_ = nullptr;
    }
  }

  void UpdateJitter() {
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

  const WindowSize& window_size_;
  FfxLibrary ffx_;
  ffxContext context_ = nullptr;
  std::string context_mode_;
  bool context_debug_ = false;
  bool new_context_ = false;
  MotionPass motion_pass_;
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
  Clock::time_point last_swap_;
  float frame_milliseconds_ = 33.3f;

  int32_t jitter_phase_count_ = 32;
  uint32_t jitter_index_ = 0;
  std::array<float, 2> jitter_ = {};
  std::array<float, 2> jitter_ndc_ = {};
  float mip_bias_ = 0.0f;
};

}  // namespace

std::unique_ptr<rex::graphics::SceneUpscaler> CreateFsrUpscaler(const WindowSize& window_size) {
  return std::make_unique<FsrUpscaler>(window_size);
}

}  // namespace bfbc2
