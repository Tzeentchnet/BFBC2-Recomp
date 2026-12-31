// bfbc2_recomp - ReXGlue Recompiled Project
//
// FSR 3.1 and FSR 4 on Direct3D 12.

#include "bfbc2_upscaler_fsr.h"

#include <array>
#include <memory>
#include <string>

#include <d3d12.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <dx12/ffx_api_dx12.h>

#include <rex/logging.h>

namespace bfbc2 {
namespace {

using Microsoft::WRL::ComPtr;

constexpr D3D12_RESOURCE_STATES kReadState =
    D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;

constexpr char kMotionShaderStart[] = R"(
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
#define LOAD(image) image[pixel]
#define STORE_MOTION(value) motion_texture[pixel] = value
#define STORE_REACTIVE(value) reactive_texture[pixel] = value
)";
constexpr char kMotionShaderEnd[] = R"(
[numthreads(8, 8, 1)]
void main(uint2 pixel : SV_DispatchThreadID) {
  FindMotion(pixel);
}
)";
constexpr UINT kMotionConstantCount = sizeof(FsrMotionConstants) / sizeof(uint32_t);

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
              const FsrMotionConstants& constants) {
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
    const std::string source =
        std::string(kMotionShaderStart) + kFsrMotionFunction + kMotionShaderEnd;
    if (FAILED(D3DCompile(source.data(), source.size(), "bfbc2_motion", nullptr, nullptr, "main",
                          "cs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &shader, &errors))) {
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

class FsrUpscalerD3D12 final : public FsrUpscaler {
 public:
  explicit FsrUpscalerD3D12(const WindowSize& window_size)
      : FsrUpscaler(window_size, "amd_fidelityfx_loader_dx12.dll") {}

  bool PrepareD3D12(ID3D12Device* device, rex::graphics::SceneUpscaleRequest& request,
                    void (*await_gpu_idle)(void* context), void* context) override {
    ffxCreateBackendDX12Desc backend = {};
    backend.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_DX12;
    backend.device = device;
    return Prepare(request, await_gpu_idle, context, backend.header, device,
                   [this, device](const UpscaleSize& render) {
                     return motion_pass_.Create(device, render.width, render.height);
                   });
  }

  void RecordD3D12(const rex::graphics::SceneUpscaleInputsD3D12& inputs) override {
    motion_pass_.Record(inputs, GetMotionConstants(inputs.object_motion, inputs.kNoObjectMotion,
                                                   inputs.color_before_effects));

    const auto get_input = [](ID3D12Resource* texture) {
      return ffxApiGetResourceDX12(texture, FFX_API_RESOURCE_STATE_PIXEL_COMPUTE_READ);
    };
    ffxDispatchDescUpscale dispatch = {};
    dispatch.commandList = inputs.command_list;
    dispatch.color = get_input(inputs.color);
    dispatch.depth = get_input(inputs.depth);
    dispatch.motionVectors = get_input(motion_pass_.motion());
    dispatch.reactive = get_input(motion_pass_.reactive());
    dispatch.output = ffxApiGetResourceDX12(inputs.output, FFX_API_RESOURCE_STATE_UNORDERED_ACCESS);
    Dispatch(dispatch);
  }

  void ReleaseD3D12() override {
    DestroyContext();
    motion_pass_.Release();
  }

 private:
  MotionPass motion_pass_;
};

}  // namespace

std::unique_ptr<rex::graphics::SceneUpscaler> CreateFsrUpscalerD3D12(
    const WindowSize& window_size) {
  return std::make_unique<FsrUpscalerD3D12>(window_size);
}

}  // namespace bfbc2
