#pragma once

// Test-only stand-in for rex/ui/vulkan/device.h.
//
// The pool implementation only touches the device's properties, extensions,
// VkDevice handle, memory types, and Vulkan function table. The real VulkanDevice
// is constructed from a Vulkan instance and physical device, which an offline
// test does not have, so the build puts this header ahead of the SDK's device.h.
//
// Keep this in sync with the fields the pool implementation reads:
//   - properties().nonCoherentAtomSize
//   - extensions().ext_1_1_KHR_dedicated_allocation
//   - device()
//   - functions().vkCreateBuffer / vkGetBufferMemoryRequirements /
//     vkAllocateMemory / vkBindBufferMemory / vkMapMemory / vkDestroyBuffer /
//     vkFreeMemory
//   - memory_types()

#include <cstddef>
#include <cstdint>

#include <vulkan/vulkan.h>

namespace rex {
namespace ui {
namespace vulkan {

class VulkanDevice {
 public:
  struct Properties {
    size_t nonCoherentAtomSize = 64;
    uint32_t maxImageDimension2D = 4096;
    uint32_t maxFramebufferWidth = 4096;
    uint32_t maxFramebufferHeight = 4096;
  };

  struct Extensions {
    bool ext_1_1_KHR_dedicated_allocation = false;
  };

  struct MemoryTypes {
    uint32_t device_local = 0;
    uint32_t host_visible = 0;
    uint32_t host_cached = 0;
  };

  struct Functions {
    PFN_vkCreateBuffer vkCreateBuffer = nullptr;
    PFN_vkGetBufferMemoryRequirements vkGetBufferMemoryRequirements = nullptr;
    PFN_vkAllocateMemory vkAllocateMemory = nullptr;
    PFN_vkBindBufferMemory vkBindBufferMemory = nullptr;
    PFN_vkMapMemory vkMapMemory = nullptr;
    PFN_vkDestroyBuffer vkDestroyBuffer = nullptr;
    PFN_vkFreeMemory vkFreeMemory = nullptr;
    PFN_vkCreateShaderModule vkCreateShaderModule = nullptr;
  };

  const Properties& properties() const {
    return properties_;
  }
  const Extensions& extensions() const {
    return extensions_;
  }
  VkDevice device() const {
    return device_;
  }
  const Functions& functions() const {
    return functions_;
  }
  const MemoryTypes& memory_types() const {
    return memory_types_;
  }

  Properties properties_;
  Extensions extensions_;
  VkDevice device_ = VK_NULL_HANDLE;
  Functions functions_;
  MemoryTypes memory_types_;
};

}  // namespace vulkan
}  // namespace ui
}  // namespace rex