// borderlands - rex-free guest address arithmetic shared by the hooks and the
// offline unit tests (tests/tier_a_tests.cpp).
//
// Keep this header standard-library-only: hook_utils.h re-exports the names as
// borderlands::hooks::kMinGuestAddress so the guest-memory readers there keep
// their existing spelling.
#pragma once

#include <cstdint>

namespace borderlands {

// Guest addresses below this are reserved for the null/guard page. No valid
// kernel or guest structure lives there, so reject them before translating.
inline constexpr uint32_t kMinGuestAddress = 0x10000;

// Adds a field offset to a validated object base without wrapping.
inline bool FieldAddress(uint32_t base, uint32_t offset, uint32_t& out) {
  if (base < kMinGuestAddress) {
    return false;
  }
  const uint64_t address = static_cast<uint64_t>(base) + static_cast<uint64_t>(offset);
  if (address > 0xFFFF'FFFFull) {
    return false;
  }
  out = static_cast<uint32_t>(address);
  return true;
}

}  // namespace borderlands
