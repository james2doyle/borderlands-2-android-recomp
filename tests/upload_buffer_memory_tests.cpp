// Offline behavioral test for the expanded-allocation memory-type selection in
// tools/rexglue-sdk-android/src/ui/vulkan/vulkan_upload_buffer_pool.cpp.
//
// The pool implementation is compiled unchanged and driven through its real
// public Request() path against a fake VulkanDevice/function table. The fake
// reports different VkMemoryRequirements for the original and expanded buffers,
// so the test can prove which memory type production selected and that an
// unusable expanded buffer falls back to the original one instead of failing
// page creation.
//
// Run with tools/run_upload_buffer_memory_tests.sh.

#include <cstdint>
#include <cstdio>
#include <unordered_map>
#include <vector>

#include <rex/logging.h>

// The production pool logs with REXLOG_ERROR. This offline harness has no
// logging backend, so neutralize only that macro for this translation unit; the
// production control flow under test is compiled unchanged. The SDK headers
// still inline fmt logging helpers, so the runner links the system libfmt.
#undef REXLOG_ERROR
#define REXLOG_ERROR(...) ((void)0)

#include "../tools/rexglue-sdk-android/src/ui/graphics_upload_buffer_pool.cpp"
#include "../tools/rexglue-sdk-android/src/ui/vulkan/vulkan_upload_buffer_pool.cpp"

// The pool implementation calls these; the offline harness supplies them so the
// production translation unit links without the SDK's logging/math backends.
namespace rex {
bool bit_scan_forward(uint32_t v, uint32_t* out_first_set_index) {
  if (v == 0) {
    return false;
  }
  *out_first_set_index = static_cast<uint32_t>(__builtin_ctz(v));
  return true;
}

bool bit_scan_forward(uint64_t v, uint32_t* out_first_set_index) {
  if (v == 0) {
    return false;
  }
  *out_first_set_index = static_cast<uint32_t>(__builtin_ctzll(v));
  return true;
}
}  // namespace rex

namespace rex {
namespace ui {
namespace vulkan {
namespace util {
void FlushMappedMemoryRange(const VulkanDevice*, VkDeviceMemory, uint32_t, VkDeviceSize, VkDeviceSize,
                           VkDeviceSize) {}
}  // namespace util
}  // namespace vulkan
}  // namespace ui
}  // namespace rex

namespace {

int g_passed = 0;
int g_failed = 0;

void ReportFailure(const char* file, int line, const char* expression) {
  std::fprintf(stderr, "FAIL %s:%d: %s\n", file, line, expression);
  ++g_failed;
}

template <typename Actual, typename Expected>
void CheckEq(const Actual& actual, const Expected& expected, const char* actual_expr,
             const char* expected_expr, const char* file, int line) {
  if (actual == expected) {
    ++g_passed;
    return;
  }
  std::fprintf(stderr, "FAIL %s:%d: %s == %s (got %llu, want %llu)\n", file, line, actual_expr,
               expected_expr, static_cast<unsigned long long>(actual),
               static_cast<unsigned long long>(expected));
  ++g_failed;
}

#define CHECK(condition)                                              \
  do {                                                               \
    if (condition) {                                                 \
      ++g_passed;                                                    \
    } else {                                                         \
      ReportFailure(__FILE__, __LINE__, #condition);                  \
    }                                                                \
  } while (false)

#define CHECK_EQ(actual, expected)                                     \
  CheckEq((actual), (expected), #actual, #expected, __FILE__, __LINE__)

// Minimal Vulkan function-table stand-in. The pool only calls these seven
// entry points, and the fake models the one constraint that matters: a buffer
// can only be bound to a memory type listed in its VkMemoryRequirements.
struct Mock {
  struct Allocation {
    uint32_t memory_type = 0;
    VkDeviceSize size = 0;
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
  };

  std::unordered_map<VkBuffer, VkDeviceSize> buffer_sizes;
  std::unordered_map<VkBuffer, uint32_t> allowed_bits;
  std::unordered_map<VkDeviceMemory, uint32_t> memory_types;
  std::vector<VkBuffer> created_buffers;
  std::vector<VkBuffer> destroyed_buffers;
  std::vector<Allocation> allocations;

  VkMemoryRequirements original_req{};
  VkMemoryRequirements expanded_req{};

  uint64_t create_calls = 0;
};

Mock* g_mock = nullptr;

// These are Linux-only definitions: the vendored Vulkan headers in this
// tree do not define VKAPIENTRY, and the host test build uses the C calling
// convention, which is what PFN_vk* uses here.
VkResult MockCreateBuffer(VkDevice, const VkBufferCreateInfo* create_info,
                         const VkAllocationCallbacks*, VkBuffer* buffer_out) {
  auto* mock = g_mock;
  ++mock->create_calls;
  const VkBuffer buffer = reinterpret_cast<VkBuffer>(0x1000 + mock->create_calls * 0x1000);
  mock->buffer_sizes[buffer] = create_info->size;
  mock->created_buffers.push_back(buffer);
  *buffer_out = buffer;
  return VK_SUCCESS;
}

void MockGetBufferMemoryRequirements(VkDevice, VkBuffer buffer,
                                    VkMemoryRequirements* requirements_out) {
  auto* mock = g_mock;
  const auto size_it = mock->buffer_sizes.find(buffer);
  if (size_it == mock->buffer_sizes.end()) {
    return;
  }
  if (mock->created_buffers.size() > 1 && buffer == mock->created_buffers.back()) {
    *requirements_out = mock->expanded_req;
  } else {
    *requirements_out = mock->original_req;
  }
  mock->allowed_bits[buffer] = requirements_out->memoryTypeBits;
}

VkResult MockAllocateMemory(VkDevice, const VkMemoryAllocateInfo* allocate_info,
                           const VkAllocationCallbacks*, VkDeviceMemory* memory_out) {
  auto* mock = g_mock;
  VkBuffer dedicated_buffer = VK_NULL_HANDLE;
  const void* next = allocate_info->pNext;
  while (next != nullptr) {
    const auto* info = reinterpret_cast<const VkBaseInStructure*>(next);
    if (info->sType == VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO) {
      dedicated_buffer = reinterpret_cast<const VkMemoryDedicatedAllocateInfo*>(info)->buffer;
    }
    next = info->pNext;
  }
  const VkDeviceMemory memory =
      reinterpret_cast<VkDeviceMemory>(0x8000 + (mock->allocations.size() + 1) * 0x1000);
  mock->memory_types[memory] = allocate_info->memoryTypeIndex;
  mock->allocations.push_back(
      {allocate_info->memoryTypeIndex, allocate_info->allocationSize, dedicated_buffer, memory});
  *memory_out = memory;
  return VK_SUCCESS;
}

VkResult MockBindBufferMemory(VkDevice, VkBuffer buffer, VkDeviceMemory memory,
                            VkDeviceSize) {
  auto* mock = g_mock;
  const auto bits_it = mock->allowed_bits.find(buffer);
  const auto type_it = mock->memory_types.find(memory);
  if (bits_it == mock->allowed_bits.end() || type_it == mock->memory_types.end()) {
    return VK_ERROR_INITIALIZATION_FAILED;
  }
  return ((bits_it->second >> type_it->second) & 1u) != 0 ? VK_SUCCESS : VK_ERROR_INITIALIZATION_FAILED;
}

alignas(64) uint8_t kMappingStorage[4 * 1024 * 1024];

VkResult MockMapMemory(VkDevice, VkDeviceMemory, VkDeviceSize, VkDeviceSize,
                      VkMemoryPropertyFlags, void** data_out) {
  *data_out = kMappingStorage;
  return VK_SUCCESS;
}

void MockDestroyBuffer(VkDevice, VkBuffer buffer, const VkAllocationCallbacks*) {
  g_mock->destroyed_buffers.push_back(buffer);
}

void MockFreeMemory(VkDevice, VkDeviceMemory, const VkAllocationCallbacks*) {}

struct Fixture {
  rex::ui::vulkan::VulkanDevice device;
  Mock mock;

  Fixture() {
    device.properties_.nonCoherentAtomSize = 64;
    device.extensions_.ext_1_1_KHR_dedicated_allocation = true;
    device.device_ = reinterpret_cast<VkDevice>(0x1234);
    // Type 0 is host-visible and host-cached; type 1 is host-visible only.
    device.memory_types_.host_visible = (1u << 0) | (1u << 1);
    device.memory_types_.host_cached = (1u << 0);

    device.functions_.vkCreateBuffer = &MockCreateBuffer;
    device.functions_.vkGetBufferMemoryRequirements = &MockGetBufferMemoryRequirements;
    device.functions_.vkAllocateMemory = &MockAllocateMemory;
    device.functions_.vkBindBufferMemory = &MockBindBufferMemory;
    device.functions_.vkMapMemory = &MockMapMemory;
    device.functions_.vkDestroyBuffer = &MockDestroyBuffer;
    device.functions_.vkFreeMemory = &MockFreeMemory;
  }
};

void SetRequirements(Mock& mock, uint32_t original_bits, uint32_t expanded_bits) {
  mock.original_req.size = 0x2000;  // larger than the 0x1000 page, forcing expansion
  mock.original_req.alignment = 64;
  mock.original_req.memoryTypeBits = original_bits;
  mock.expanded_req.size = 0x2000;  // <= original allocation, so expansion is allowed
  mock.expanded_req.alignment = 64;
  mock.expanded_req.memoryTypeBits = expanded_bits;
}

void LogAllocationFailure(const Fixture& fixture) {
  std::fprintf(stderr, "  allocations=%zu created_buffers=%zu\n", fixture.mock.allocations.size(),
               fixture.mock.created_buffers.size());
  if (fixture.mock.allocations.size() != 1) {
    return;
  }
  const auto& allocation = fixture.mock.allocations[0];
  const auto bits_it = fixture.mock.allowed_bits.find(allocation.buffer);
  std::fprintf(stderr, "  allocation: type=%u size=0x%llx buffer=0x%llx allowed_bits=0x%x\n",
               allocation.memory_type, static_cast<unsigned long long>(allocation.size),
               static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(allocation.buffer)),
               bits_it == fixture.mock.allowed_bits.end() ? 0u : bits_it->second);
}

void TestExpandedBufferUsesExpandedMemoryType() {
  Fixture fixture;
  SetRequirements(fixture.mock, /*original_bits=*/0x1, /*expanded_bits=*/0x2);
  Mock* saved_mock = g_mock;
  g_mock = &fixture.mock;

  {
    rex::ui::vulkan::VulkanUploadBufferPool pool(
        &fixture.device, VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
        0x1000);
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceSize offset = 0;
    uint8_t* mapping = pool.Request(0, 0x100, 16, buffer, offset);

    CHECK(mapping != nullptr);
    if (mapping == nullptr) {
      LogAllocationFailure(fixture);
      return;
    }
    CHECK_EQ(fixture.mock.allocations.size(), 1u);
    if (fixture.mock.allocations.size() == 1) {
      // Only the expanded buffer's memoryTypeBits contains type 1. Selecting
      // type 0 here would fail MockBindBufferMemory and page creation.
      CHECK_EQ(fixture.mock.allocations[0].memory_type, 1u);
      CHECK_EQ(fixture.mock.allocations[0].size, VkDeviceSize{0x2000});
      CHECK_EQ(reinterpret_cast<uintptr_t>(fixture.mock.allocations[0].buffer),
             reinterpret_cast<uintptr_t>(fixture.mock.created_buffers[1]));
    }
    CHECK_EQ(fixture.mock.created_buffers.size(), 2u);
    mapping[0] = 0xA5;  // the mapping is usable
  }

  g_mock = saved_mock;
}

void TestUnusableExpandedBufferFallsBackToOriginal() {
  Fixture fixture;
  SetRequirements(fixture.mock, /*original_bits=*/0x1, /*expanded_bits=*/0x0);
  Mock* saved_mock = g_mock;
  g_mock = &fixture.mock;

  {
    rex::ui::vulkan::VulkanUploadBufferPool pool(
        &fixture.device, VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
        0x1000);
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceSize offset = 0;
    uint8_t* mapping = pool.Request(0, 0x100, 16, buffer, offset);

    CHECK(mapping != nullptr);
    if (mapping == nullptr) {
      LogAllocationFailure(fixture);
      return;
    }
    CHECK_EQ(fixture.mock.allocations.size(), 1u);
    if (fixture.mock.allocations.size() == 1) {
      // The expanded buffer was rejected (no host-visible type); the original
      // buffer and its type must still be used.
      CHECK_EQ(fixture.mock.allocations[0].memory_type, 0u);
      CHECK_EQ(reinterpret_cast<uintptr_t>(fixture.mock.allocations[0].buffer),
             reinterpret_cast<uintptr_t>(fixture.mock.created_buffers[0]));
    }
    CHECK_EQ(fixture.mock.created_buffers.size(), 2u);  // expanded was tried, then discarded
    CHECK_EQ(fixture.mock.destroyed_buffers.size(), 1u);
    if (fixture.mock.destroyed_buffers.size() == 1) {
      CHECK_EQ(reinterpret_cast<uintptr_t>(fixture.mock.destroyed_buffers[0]),
               reinterpret_cast<uintptr_t>(fixture.mock.created_buffers[1]));
    }
  }

  g_mock = saved_mock;
}

}  // namespace

int main() {
  TestExpandedBufferUsesExpandedMemoryType();
  TestUnusableExpandedBufferFallsBackToOriginal();

  std::printf("%d passed, %d failed\n", g_passed, g_failed);
  return g_failed == 0 ? 0 : 1;
}