// bfbc2_recomp - ReXGlue Recompiled Project
//
// FSR 3.1 and FSR 4 on Vulkan.

#include <array>
#include <memory>
#include <string>
#include <vector>

#include <rex/graphics/vulkan/scene_upscale_inputs.h>
#include <rex/logging.h>
#include <rex/ui/vulkan/device.h>
#include <rex/ui/vulkan/util.h>

#include <vk/ffx_api_vk.h>

#include "bfbc2_upscaler_fsr.h"

namespace bfbc2 {
namespace {

using rex::graphics::vulkan::HostImage;
using rex::graphics::vulkan::SceneUpscaleDeviceVulkan;
using rex::graphics::vulkan::SceneUpscaleInputsVulkan;
using rex::ui::vulkan::VulkanDevice;
namespace util = rex::ui::vulkan::util;

constexpr char kMotionShaderStart[] = R"(#version 450
#extension GL_EXT_samplerless_texture_functions : require
#define float2 vec2
#define float3 vec3
#define float4 vec4
#define uint2 uvec2
layout(local_size_x = 8, local_size_y = 8) in;
layout(push_constant, std430) uniform Constants {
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
layout(set = 0, binding = 0) uniform texture2D depth_texture;
layout(set = 0, binding = 1) uniform texture2D object_motion_texture;
layout(set = 0, binding = 2) uniform texture2D before_effects_texture;
layout(set = 0, binding = 3) uniform texture2D after_effects_texture;
layout(set = 0, binding = 4, rg16f) uniform writeonly image2D motion_texture;
layout(set = 0, binding = 5, r8) uniform writeonly image2D reactive_texture;
#define LOAD(image) texelFetch(image, ivec2(pixel), 0)
#define STORE_MOTION(value) imageStore(motion_texture, ivec2(pixel), float4(value, 0.0, 0.0))
#define STORE_REACTIVE(value) imageStore(reactive_texture, ivec2(pixel), float4(value))
)";
constexpr char kMotionShaderEnd[] = R"(
void main() {
  FindMotion(gl_GlobalInvocationID.xy);
}
)";

class MotionPass {
 public:
  bool Create(const SceneUpscaleDeviceVulkan& device, uint32_t width, uint32_t height) {
    device_ = device.device;
    if ((pipeline_ || CreatePipeline(device)) &&
        CreateTexture(VK_FORMAT_R16G16_SFLOAT, width, height, motion_) &&
        CreateTexture(VK_FORMAT_R8_UNORM, width, height, reactive_)) {
      return true;
    }
    Release();
    return false;
  }

  // The GPU must be idle.
  void Release() {
    if (!device_) {
      return;
    }
    ReleaseTexture(motion_);
    ReleaseTexture(reactive_);
    const VulkanDevice::Functions& vk = device_->functions();
    const VkDevice device = device_->device();
    util::DestroyAndNullHandle(vk.vkDestroyPipeline, device, pipeline_);
    util::DestroyAndNullHandle(vk.vkDestroyPipelineLayout, device, pipeline_layout_);
    util::DestroyAndNullHandle(vk.vkDestroyDescriptorPool, device, descriptor_pool_);
    util::DestroyAndNullHandle(vk.vkDestroyDescriptorSetLayout, device, descriptor_set_layout_);
    device_ = nullptr;
  }

  // Leaves the textures readable in compute shaders.
  void Record(const SceneUpscaleInputsVulkan& inputs, const FsrMotionConstants& constants) {
    const VulkanDevice::Functions& vk = device_->functions();
    // The textures may be other ones in each frame.
    const VkDescriptorSet descriptor_set = descriptor_sets_[next_slot_++ % kSlotCount];
    // The color is the one after the effects if nothing was drawn after them. The
    // others are not read if they are missing.
    const auto get_view = [&](const HostImage& image) {
      return image.view ? image.view : inputs.color.view;
    };
    const std::array<VkImageView, kBindingCount> views = {
        inputs.depth.view,
        get_view(inputs.object_motion),
        get_view(inputs.color_before_effects),
        get_view(inputs.color_after_effects),
        motion_.image.view,
        reactive_.image.view,
    };
    std::array<VkDescriptorImageInfo, kBindingCount> images = {};
    std::array<VkWriteDescriptorSet, kBindingCount> writes = {};
    for (uint32_t i = 0; i < kBindingCount; ++i) {
      images[i].imageView = views[i];
      images[i].imageLayout = i < kTextureCount ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL
                                                : VK_IMAGE_LAYOUT_GENERAL;
      writes[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
      writes[i].dstSet = descriptor_set;
      writes[i].dstBinding = i;
      writes[i].descriptorCount = 1;
      writes[i].descriptorType = GetDescriptorType(i);
      writes[i].pImageInfo = &images[i];
    }
    vk.vkUpdateDescriptorSets(device_->device(), kBindingCount, writes.data(), 0, nullptr);

    // Nothing of the old contents is needed.
    Transition(inputs.command_buffer, VK_ACCESS_SHADER_READ_BIT, VK_IMAGE_LAYOUT_UNDEFINED,
               VK_ACCESS_SHADER_WRITE_BIT, VK_IMAGE_LAYOUT_GENERAL);
    vk.vkCmdBindPipeline(inputs.command_buffer, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline_);
    vk.vkCmdBindDescriptorSets(inputs.command_buffer, VK_PIPELINE_BIND_POINT_COMPUTE,
                               pipeline_layout_, 0, 1, &descriptor_set, 0, nullptr);
    vk.vkCmdPushConstants(inputs.command_buffer, pipeline_layout_, VK_SHADER_STAGE_COMPUTE_BIT, 0,
                          sizeof(constants), &constants);
    vk.vkCmdDispatch(inputs.command_buffer, (uint32_t(constants.size[0]) + 7) / 8,
                     (uint32_t(constants.size[1]) + 7) / 8, 1);
    Transition(inputs.command_buffer, VK_ACCESS_SHADER_WRITE_BIT, VK_IMAGE_LAYOUT_GENERAL,
               VK_ACCESS_SHADER_READ_BIT, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
  }

  const HostImage& motion() const { return motion_.image; }
  // 0 to 0.9: how little the history should be used.
  const HostImage& reactive() const { return reactive_.image; }

 private:
  // More than the frames that the GPU can be behind.
  static constexpr uint32_t kSlotCount = 8;
  static constexpr uint32_t kTextureCount = 4;
  static constexpr uint32_t kOutputCount = 2;
  static constexpr uint32_t kBindingCount = kTextureCount + kOutputCount;

  struct Texture {
    HostImage image;
    VkDeviceMemory memory = VK_NULL_HANDLE;
  };

  static VkDescriptorType GetDescriptorType(uint32_t binding) {
    return binding < kTextureCount ? VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE
                                   : VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
  }

  bool CreateTexture(VkFormat format, uint32_t width, uint32_t height, Texture& texture) {
    ReleaseTexture(texture);
    VkImageCreateInfo image_info = {};
    image_info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    image_info.imageType = VK_IMAGE_TYPE_2D;
    image_info.format = format;
    image_info.extent = {width, height, 1};
    image_info.mipLevels = 1;
    image_info.arrayLayers = 1;
    image_info.samples = VK_SAMPLE_COUNT_1_BIT;
    image_info.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT;
    if (!util::CreateDedicatedAllocationImage(device_, image_info,
                                              util::MemoryPurpose::kDeviceLocal,
                                              texture.image.image, texture.memory)) {
      return false;
    }
    VkImageViewCreateInfo view_info = {};
    view_info.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    view_info.image = texture.image.image;
    view_info.viewType = VK_IMAGE_VIEW_TYPE_2D;
    view_info.format = format;
    view_info.subresourceRange = util::InitializeSubresourceRange();
    texture.image.format = format;
    texture.image.width = width;
    texture.image.height = height;
    return device_->functions().vkCreateImageView(device_->device(), &view_info, nullptr,
                                                  &texture.image.view) == VK_SUCCESS;
  }

  void ReleaseTexture(Texture& texture) {
    const VulkanDevice::Functions& vk = device_->functions();
    const VkDevice device = device_->device();
    util::DestroyAndNullHandle(vk.vkDestroyImageView, device, texture.image.view);
    util::DestroyAndNullHandle(vk.vkDestroyImage, device, texture.image.image);
    util::DestroyAndNullHandle(vk.vkFreeMemory, device, texture.memory);
  }

  bool CreatePipeline(const SceneUpscaleDeviceVulkan& compiler) {
    const VulkanDevice::Functions& vk = device_->functions();
    const VkDevice device = device_->device();
    std::vector<uint32_t> shader;
    std::string error;
    if (!compiler.compile_shader(
            VK_SHADER_STAGE_COMPUTE_BIT,
            std::string(kMotionShaderStart) + kFsrMotionFunction + kMotionShaderEnd, shader,
            error)) {
      REXLOG_ERROR("Cannot compile the motion shader: {}", error);
      return false;
    }

    std::array<VkDescriptorSetLayoutBinding, kBindingCount> bindings = {};
    for (uint32_t i = 0; i < kBindingCount; ++i) {
      bindings[i].binding = i;
      bindings[i].descriptorType = GetDescriptorType(i);
      bindings[i].descriptorCount = 1;
      bindings[i].stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
    }
    VkDescriptorSetLayoutCreateInfo set_layout_info = {};
    set_layout_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    set_layout_info.bindingCount = kBindingCount;
    set_layout_info.pBindings = bindings.data();
    if (vk.vkCreateDescriptorSetLayout(device, &set_layout_info, nullptr,
                                       &descriptor_set_layout_) != VK_SUCCESS) {
      return false;
    }
    const std::array<VkDescriptorPoolSize, 2> pool_sizes = {{
        {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, kSlotCount * kTextureCount},
        {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, kSlotCount * kOutputCount},
    }};
    VkDescriptorPoolCreateInfo pool_info = {};
    pool_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    pool_info.maxSets = kSlotCount;
    pool_info.poolSizeCount = uint32_t(pool_sizes.size());
    pool_info.pPoolSizes = pool_sizes.data();
    if (vk.vkCreateDescriptorPool(device, &pool_info, nullptr, &descriptor_pool_) != VK_SUCCESS) {
      return false;
    }
    std::array<VkDescriptorSetLayout, kSlotCount> set_layouts;
    set_layouts.fill(descriptor_set_layout_);
    VkDescriptorSetAllocateInfo set_info = {};
    set_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    set_info.descriptorPool = descriptor_pool_;
    set_info.descriptorSetCount = kSlotCount;
    set_info.pSetLayouts = set_layouts.data();
    if (vk.vkAllocateDescriptorSets(device, &set_info, descriptor_sets_.data()) != VK_SUCCESS) {
      return false;
    }

    VkPushConstantRange constant_range = {};
    constant_range.stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
    constant_range.size = sizeof(FsrMotionConstants);
    // What all devices support.
    static_assert(sizeof(FsrMotionConstants) <= 128);
    VkPipelineLayoutCreateInfo layout_info = {};
    layout_info.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    layout_info.setLayoutCount = 1;
    layout_info.pSetLayouts = &descriptor_set_layout_;
    layout_info.pushConstantRangeCount = 1;
    layout_info.pPushConstantRanges = &constant_range;
    if (vk.vkCreatePipelineLayout(device, &layout_info, nullptr, &pipeline_layout_) !=
        VK_SUCCESS) {
      return false;
    }
    pipeline_ = util::CreateComputePipeline(device_, pipeline_layout_, shader.data(),
                                            shader.size() * sizeof(uint32_t));
    return pipeline_ != VK_NULL_HANDLE;
  }

  void Transition(VkCommandBuffer command_buffer, VkAccessFlags old_access,
                  VkImageLayout old_layout, VkAccessFlags new_access, VkImageLayout new_layout) {
    std::array<VkImageMemoryBarrier, kOutputCount> barriers = {};
    const std::array<VkImage, kOutputCount> images = {motion_.image.image, reactive_.image.image};
    for (uint32_t i = 0; i < kOutputCount; ++i) {
      barriers[i].sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
      barriers[i].srcAccessMask = old_access;
      barriers[i].dstAccessMask = new_access;
      barriers[i].oldLayout = old_layout;
      barriers[i].newLayout = new_layout;
      barriers[i].srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
      barriers[i].dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
      barriers[i].image = images[i];
      barriers[i].subresourceRange = util::InitializeSubresourceRange();
    }
    device_->functions().vkCmdPipelineBarrier(
        command_buffer, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
        0, 0, nullptr, 0, nullptr, kOutputCount, barriers.data());
  }

  const VulkanDevice* device_ = nullptr;
  VkDescriptorSetLayout descriptor_set_layout_ = VK_NULL_HANDLE;
  VkDescriptorPool descriptor_pool_ = VK_NULL_HANDLE;
  std::array<VkDescriptorSet, kSlotCount> descriptor_sets_ = {};
  VkPipelineLayout pipeline_layout_ = VK_NULL_HANDLE;
  VkPipeline pipeline_ = VK_NULL_HANDLE;
  Texture motion_;
  Texture reactive_;
  uint32_t next_slot_ = 0;
};

FfxApiResource GetResource(const HostImage& image, uint32_t state, VkImageUsageFlags usage) {
  VkImageCreateInfo info = {};
  info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
  info.imageType = VK_IMAGE_TYPE_2D;
  info.format = image.format;
  info.extent = {image.width, image.height, 1};
  info.mipLevels = 1;
  info.arrayLayers = 1;
  info.usage = usage;
  return ffxApiGetResourceVK(static_cast<void*>(image.image),
                             ffxApiGetImageResourceDescriptionVK(image.image, info, 0), state);
}

class FsrUpscalerVulkan final : public FsrUpscaler {
 public:
  explicit FsrUpscalerVulkan(const WindowSize& window_size)
      : FsrUpscaler(window_size, "amd_fidelityfx_loader_vk.dll") {}

  bool PrepareVulkan(const SceneUpscaleDeviceVulkan& upscale_device,
                     rex::graphics::SceneUpscaleRequest& request,
                     void (*await_gpu_idle)(void* context), void* context) override {
    const VulkanDevice* device = upscale_device.device;
    const VulkanDevice::Properties& properties = device->properties();
    // AMD's shaders use these without asking for them.
    if (properties.apiVersion < VK_API_VERSION_1_3 || !properties.shaderInt16 ||
        !properties.computeDerivativeGroupLinear) {
      Fail("FSR 1, because the graphics card or its driver cannot use a newer one");
      return false;
    }
    ffxCreateBackendVKDesc backend = {};
    backend.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_VK;
    backend.deviceContext.vkDevice = device->device();
    backend.deviceContext.vkPhysicalDevice = device->physical_device();
    backend.deviceContext.vkDeviceProcAddr =
        device->vulkan_instance()->functions().vkGetDeviceProcAddr;
    return Prepare(request, await_gpu_idle, context, backend.header, &backend.deviceContext,
                   [this, &upscale_device](const UpscaleSize& render) {
                     return motion_pass_.Create(upscale_device, render.width, render.height);
                   });
  }

  void RecordVulkan(const SceneUpscaleInputsVulkan& inputs) override {
    motion_pass_.Record(
        inputs, GetMotionConstants(inputs.object_motion.image != VK_NULL_HANDLE,
                                   inputs.kNoObjectMotion,
                                   inputs.color_before_effects.image != VK_NULL_HANDLE));

    const auto get_input = [](const HostImage& image) {
      return GetResource(image, FFX_API_RESOURCE_STATE_COMPUTE_READ, VK_IMAGE_USAGE_SAMPLED_BIT);
    };
    ffxDispatchDescUpscale dispatch = {};
    dispatch.commandList = inputs.command_buffer;
    dispatch.color = get_input(inputs.color);
    dispatch.depth = get_input(inputs.depth);
    dispatch.motionVectors = get_input(motion_pass_.motion());
    dispatch.reactive = get_input(motion_pass_.reactive());
    dispatch.output =
        GetResource(inputs.output, FFX_API_RESOURCE_STATE_UNORDERED_ACCESS,
                    VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT);
    Dispatch(dispatch);
  }

  void ReleaseVulkan() override {
    DestroyContext();
    motion_pass_.Release();
  }

 private:
  MotionPass motion_pass_;
};

}  // namespace

std::unique_ptr<rex::graphics::SceneUpscaler> CreateFsrUpscalerVulkan(
    const WindowSize& window_size) {
  return std::make_unique<FsrUpscalerVulkan>(window_size);
}

}  // namespace bfbc2
