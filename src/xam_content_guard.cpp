// borderlands - project-side fix for a ReXGlue 0.10.0 use-after-scope in
// XamContentCreateEx (crash: "Dispatch thread: deferred completion threw
// 'Invalid UTF-8'" when loading a save from the main menu / Single Player).
//
// Cause (SDK src/kernel/xam/xam_content.cpp, xeXamContentCreate):
//   auto run = [..., root_name = root_name.value(), ...](...) { ... };
//   ...
//   CompleteOverlappedDeferredEx(run, overlapped_ptr);   // runs later
// mapped_string::value() returns a std::string_view that points straight into
// guest memory, so the lambda captures a *view* of the caller's buffer, not a
// copy (Xenia copies it into a std::string). When the game calls
// XamContentCreate* with an OVERLAPPED (async open of a save), the call
// returns ERROR_IO_PENDING, the game reuses that buffer (stack), and the
// dispatch thread later (after a deliberate delay) hashes / converts the now
// garbage "root name" -> utfcpp throws invalid_utf8 -> REX_FATAL.
//
// Fix: copy the root name into process-lifetime host storage (interned; games
// use a handful of root names) and forward to the SDK's unchanged
// XamContent*_entry with a MappedPtr<char> whose host pointer is that stable
// copy (the guest address is kept). XCONTENT_DATA is already copied by value
// inside the SDK, so only the root name needed this. Remove this file once the
// SDK captures std::string.
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <set>
#include <string>
#include <string_view>

#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/system/xtypes.h>
#include <rex/system/xam/content_manager.h>
#include <rex/types.h>

#include "borderlands_cvars.h"
#include "hook_utils.h"
#include "sdk_internal_decls.h"

using rex::X_RESULT;
using borderlands::strings::Hex;
using borderlands::strings::IsValidUtf8;

namespace {

// Process-lifetime interned storage: std::set nodes never move, and allocating
// the containers with new means static destruction cannot run while a deferred
// dispatch thread still holds a c_str() pointer into them.
std::set<std::string, std::less<>>& InternedRootNames() {
  static auto* names = new std::set<std::string, std::less<>>();
  return *names;
}

std::mutex& InternMutex() {
  static auto* mutex = new std::mutex();
  return *mutex;
}

const char* InternRootName(std::string_view name) {
  std::lock_guard<std::mutex> lock(InternMutex());
  auto& names = InternedRootNames();
  auto it = names.find(name);
  if (it == names.end()) it = names.emplace(name).first;
  return it->c_str();
}

void NoteActive() {
  static std::atomic<bool> logged{false};
  if (!logged.exchange(true)) {
    REXKRNL_INFO("[borderlands] XamContentCreate* root-name copy hook active (async save-load fix)");
  }
}

struct RootNameCopy {
  std::string storage;
  bool present = false;
  bool readable = true;
};

// Reads the guest root name into stable host storage before the SDK's deferred
// lambda can outlive the caller's buffer. Rejects zero/unmapped names instead
// of letting mapped_string::value() run strlen on them.
RootNameCopy ReadRootName(mapped_string root_name) {
  RootNameCopy copy;
  if (!root_name) {
    return copy;
  }
  copy.present = true;
  auto* first = borderlands::hooks::GuestPtr<char>(root_name.guest_address());
  if (!first) {
    copy.readable = false;
    return copy;
  }
  copy.storage = borderlands::hooks::ReadGuestCString(root_name.guest_address(), 128);
  if (copy.storage.empty() && *first != '\0') {
    copy.readable = false;
  }
  return copy;
}

std::string_view ContentFileName(mapped_void content_data_ptr) {
  if (!content_data_ptr) {
    return {};
  }
  const uint32_t offset = offsetof(rex::system::xam::XCONTENT_DATA, file_name_raw);
  auto* raw = borderlands::hooks::GuestPtr<const char>(content_data_ptr.guest_address() + offset,
                                                       0x2A);
  if (!raw) {
    return {};
  }
  size_t len = 0;
  while (len < 0x2A && raw[len] != '\0') {
    ++len;
  }
  return std::string_view(raw, len);
}

mapped_string StableRootName(mapped_string original, const RootNameCopy& copy) {
  if (!REXCVAR_GET(bl_content_root_intern) || !copy.present || !copy.readable) {
    return original;
  }
  return mapped_string(const_cast<char*>(InternRootName(copy.storage)),
                       original.guest_address());
}

void LogCreate(const char* symbol, u32 user_index, const RootNameCopy& root,
               std::string_view file, u32 flags, mapped_void overlapped) {
  REXKRNL_INFO("[borderlands] {} user={} root='{}' file='{}' flags={:08X} overlapped={:08X}",
               symbol, user_index,
               root.readable ? std::string_view(root.storage) : std::string_view("<invalid>"), file,
               static_cast<uint32_t>(flags), overlapped.guest_address());
  if (!root.readable || !IsValidUtf8(root.storage) || !IsValidUtf8(file)) {
    REXKRNL_WARN("[borderlands] {} non-UTF-8/unreadable input: root=[{}] file=[{}]", symbol,
                 Hex(root.storage), Hex(file));
  }
}

u32 XamContentCreateEx_guarded(u32 user_index, mapped_string root_name,
                               mapped_void content_data_ptr, u32 flags,
                               mapped_u32 disposition_ptr, mapped_u32 license_mask_ptr,
                               u32 cache_size, u64 content_size, mapped_void overlapped_ptr) {
  NoteActive();
  RootNameCopy root = ReadRootName(root_name);
  if (!root.readable) {
    return X_ERROR_INVALID_PARAMETER;
  }
  const std::string_view file = ContentFileName(content_data_ptr);
  LogCreate("XamContentCreateEx", user_index, root, file, flags, overlapped_ptr);
  return rex::kernel::xam::XamContentCreateEx_entry(
      user_index, StableRootName(root_name, root), content_data_ptr, flags, disposition_ptr,
      license_mask_ptr, cache_size, content_size, overlapped_ptr);
}

u32 XamContentCreate_guarded(u32 user_index, mapped_string root_name,
                             mapped_void content_data_ptr, u32 flags,
                             mapped_u32 disposition_ptr, mapped_u32 license_mask_ptr,
                             mapped_void overlapped_ptr) {
  NoteActive();
  RootNameCopy root = ReadRootName(root_name);
  if (!root.readable) {
    return X_ERROR_INVALID_PARAMETER;
  }
  const std::string_view file = ContentFileName(content_data_ptr);
  LogCreate("XamContentCreate", user_index, root, file, flags, overlapped_ptr);
  return rex::kernel::xam::XamContentCreate_entry(
      user_index, StableRootName(root_name, root), content_data_ptr, flags, disposition_ptr,
      license_mask_ptr, overlapped_ptr);
}

u32 XamContentCreateInternal_guarded(mapped_string root_name, mapped_void content_data_ptr,
                                     u32 flags, mapped_u32 disposition_ptr,
                                     mapped_u32 license_mask_ptr, u32 cache_size, u64 content_size,
                                     mapped_void overlapped_ptr) {
  NoteActive();
  RootNameCopy root = ReadRootName(root_name);
  if (!root.readable) {
    return X_ERROR_INVALID_PARAMETER;
  }
  const std::string_view file = ContentFileName(content_data_ptr);
  LogCreate("XamContentCreateInternal", 0xFE, root, file, flags, overlapped_ptr);
  return rex::kernel::xam::XamContentCreateInternal_entry(
      StableRootName(root_name, root), content_data_ptr, flags, disposition_ptr, license_mask_ptr,
      cache_size, content_size, overlapped_ptr);
}

}  // namespace

REX_HOOK_RAW(__imp__XamContentCreateEx) {
  rex::ppc::HostToGuestFunction<XamContentCreateEx_guarded>(ctx, base);
}

REX_HOOK_RAW(__imp__XamContentCreate) {
  rex::ppc::HostToGuestFunction<XamContentCreate_guarded>(ctx, base);
}

REX_HOOK_RAW(__imp__XamContentCreateInternal) {
  rex::ppc::HostToGuestFunction<XamContentCreateInternal_guarded>(ctx, base);
}
