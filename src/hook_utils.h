// borderlands - shared helpers for project-side guest hooks.
//
// Everything here is deliberately dependency-light: hooks run on guest threads
// and on hot paths, so the helpers avoid allocations and never assume a guest
// pointer is mapped just because TranslateVirtual returned non-null.
#pragma once

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <string>
#include <string_view>

#include <rex/logging.h>
#include <rex/ppc/function.h>
#include <rex/system/kernel_state.h>
#include <rex/system/xmemory.h>
#include <rex/types.h>

namespace borderlands::hooks {

// Guest addresses below this are reserved for the null/guard page. No valid
// kernel or guest structure lives there, so reject them before translating.
inline constexpr uint32_t kMinGuestAddress = 0x10000;

// True when [address, address + size) is inside one committed, readable heap.
// TranslateVirtual() does not validate; it happily returns membase_ + address
// for zero or unmapped pointers, which is how a missing null check turns into a
// PROT_NONE fault.
inline bool IsReadableGuestRange(uint32_t address, size_t size) {
  if (address < kMinGuestAddress) {
    return false;
  }
  if (size == 0) {
    return true;
  }
  const uint64_t end = static_cast<uint64_t>(address) + static_cast<uint64_t>(size);
  if (end > 0x1'0000'0000ull) {
    return false;
  }
  auto* memory = REX_KERNEL_MEMORY();
  if (!memory) {
    return false;
  }
  auto* heap = memory->LookupHeap(address);
  if (!heap) {
    return false;
  }
  const uint64_t heap_end =
      static_cast<uint64_t>(heap->heap_base()) + static_cast<uint64_t>(heap->heap_size());
  if (end > heap_end) {
    return false;
  }
  return heap->QueryRangeAccess(address, static_cast<uint32_t>(end - 1)) !=
         rex::memory::PageAccess::kNoAccess;
}

template <typename T>
T* GuestPtr(uint32_t address, size_t count = 1) {
  if (!IsReadableGuestRange(address, sizeof(T) * count)) {
    return nullptr;
  }
  return REX_KERNEL_MEMORY()->TranslateVirtual<T*>(address);
}

// Big-endian guest dword read. Returns 0xFFFFFFFF on an invalid range, matching
// the sentinel used by the movie-playlist probes.
inline uint32_t ReadGuestU32(uint32_t address) {
  auto* p = GuestPtr<uint8_t>(address, sizeof(uint32_t));
  if (!p) {
    return 0xFFFFFFFFu;
  }
  uint32_t value = 0;
  std::memcpy(&value, p, sizeof(value));
  return rex::byte_swap(value);
}

// Single-byte guest read. Returns 0xFFFFFFFF on an invalid range; opcodes are
// 0-255, so the sentinel cannot collide with a real value.
inline uint32_t ReadGuestU8(uint32_t address) {
  auto* p = GuestPtr<uint8_t>(address, 1);
  if (!p) {
    return 0xFFFFFFFFu;
  }
  return *p;
}

// Big-endian guest dword write. Returns false on an invalid range.
inline bool WriteGuestU32(uint32_t address, uint32_t value) {
  auto* p = GuestPtr<uint8_t>(address, sizeof(uint32_t));
  if (!p) {
    return false;
  }
  uint32_t be = rex::byte_swap(value);
  std::memcpy(p, &be, sizeof(be));
  return true;
}

// Bounded guest C-string read. Each byte is validated before it is touched, so
// an unterminated string stops at the first unreadable page instead of walking
// into it.
inline std::string ReadGuestCString(uint32_t address, size_t max_len) {
  max_len = std::min<size_t>(max_len, 4096);
  std::string out;
  out.reserve(max_len);
  for (size_t i = 0; i < max_len; ++i) {
    if (static_cast<uint64_t>(address) + i > 0xFFFF'FFFFull) {
      return {};
    }
    const uint32_t current = address + static_cast<uint32_t>(i);
    auto* p = GuestPtr<const char>(current);
    if (!p) {
      return {};
    }
    if (*p == '\0') {
      return out;
    }
    out.push_back(*p);
  }
  return {};
}

// Zero-allocation, case-insensitive substring search (ASCII path matching).
inline bool ContainsCI(std::string_view haystack, std::string_view needle) {
  if (needle.empty()) {
    return true;
  }
  if (needle.size() > haystack.size()) {
    return false;
  }
  auto equal_ci = [](char h, char n) {
    return std::tolower(static_cast<unsigned char>(h)) ==
           std::tolower(static_cast<unsigned char>(n));
  };
  return std::search(haystack.begin(), haystack.end(), needle.begin(), needle.end(), equal_ci) !=
         haystack.end();
}

inline bool EqualsCI(std::string_view a, std::string_view b) {
  if (a.size() != b.size()) {
    return false;
  }
  for (size_t i = 0; i < a.size(); ++i) {
    if (std::tolower(static_cast<unsigned char>(a[i])) !=
        std::tolower(static_cast<unsigned char>(b[i]))) {
      return false;
    }
  }
  return true;
}

inline bool EndsWithCI(std::string_view haystack, std::string_view suffix) {
  if (suffix.size() > haystack.size()) {
    return false;
  }
  return EqualsCI(haystack.substr(haystack.size() - suffix.size()), suffix);
}

// Guest ANSI paths may carry trailing spaces or embedded NUL bytes because the
// caller's length field is not trimmed. The SDK strips whitespace before using
// a path; mirror that here so suffix matching sees the real basename.
inline std::string_view TrimGuestPath(std::string_view path) {
  auto trim_char = [](char c) {
    return c == '\0' || std::isspace(static_cast<unsigned char>(c));
  };
  while (!path.empty() && trim_char(path.front())) {
    path.remove_prefix(1);
  }
  while (!path.empty() && trim_char(path.back())) {
    path.remove_suffix(1);
  }
  return path;
}

// True when `path`'s basename equals `basename` (case-insensitive).
inline bool BasenameEqualsCI(std::string_view path, std::string_view basename) {
  path = TrimGuestPath(path);
  const size_t slash = path.find_last_of("\\/");
  const std::string_view file = slash == std::string_view::npos ? path : path.substr(slash + 1);
  return EqualsCI(file, basename);
}

// Shared capped logging: first 20 calls, one note, then silence unless the
// SDK's log_detalhado cvar is enabled. A per-site static keeps counts separate.
class CappedLog {
 public:
  explicit CappedLog(const char* site) : site_(site) {}

  bool operator()() { return rex::LogRepetido(count_, site_); }

 private:
  const char* site_;
  std::atomic<uint32_t> count_{0};
};

// PPC registry override used for dynamic XexGetProcedureAddress lookups. The
// generated code links direct imports itself; only ordinal/name lookups need
// the registry entry swapped.
struct PPCOverride {
  const char* name;
  ::PPCFunc* func;
};

// Applies every entry, logs any expected name that is missing, and warns when
// the registry is empty (the Windows EXE/DLL split: GetPPCFuncRegistry() is a
// header inline with module-local storage).
inline size_t OverrideRegistryEntries(std::initializer_list<PPCOverride> entries) {
  auto& registry = rex::ppc::GetPPCFuncRegistry();
  if (registry.empty()) {
    REXKRNL_WARN(
        "[borderlands] PPC function registry is empty; dynamic ordinal lookups cannot be "
        "overridden in this module (Windows EXE/DLL split)");
    return 0;
  }
  size_t applied = 0;
  for (const auto& entry : entries) {
    bool found = false;
    for (auto& [name, func] : registry) {
      if (std::strcmp(name, entry.name) == 0) {
        func = entry.func;
        found = true;
        ++applied;
      }
    }
    if (!found) {
      REXKRNL_WARN("[borderlands] PPC registry entry '{}' not found", entry.name);
    }
  }
  return applied;
}

}  // namespace borderlands::hooks
