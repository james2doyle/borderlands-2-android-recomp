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
#include <algorithm>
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

namespace {

bool IsValidUtf8(std::string_view s) {
  size_t i = 0;
  const size_t n = s.size();
  while (i < n) {
    const unsigned char c = static_cast<unsigned char>(s[i]);
    size_t len;
    uint32_t cp;
    if (c < 0x80) { i++; continue; }
    if ((c & 0xE0) == 0xC0) { len = 2; cp = c & 0x1F; }
    else if ((c & 0xF0) == 0xE0) { len = 3; cp = c & 0x0F; }
    else if ((c & 0xF8) == 0xF0) { len = 4; cp = c & 0x07; }
    else return false;
    if (i + len > n) return false;
    for (size_t k = 1; k < len; k++) {
      const unsigned char cc = static_cast<unsigned char>(s[i + k]);
      if ((cc & 0xC0) != 0x80) return false;
      cp = (cp << 6) | (cc & 0x3F);
    }
    if ((len == 2 && cp < 0x80) || (len == 3 && cp < 0x800) || (len == 4 && cp < 0x10000) ||
        cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF))
      return false;
    i += len;
  }
  return true;
}

// Bounded hexdump for invalid guest strings (never walk past the supplied data).
std::string Hex(std::string_view bytes) {
  constexpr size_t kMaxBytes = 64;
  static const char* d = "0123456789ABCDEF";
  std::string out;
  const size_t n = std::min(bytes.size(), kMaxBytes);
  out.reserve(n * 3 + 4);
  auto b = reinterpret_cast<const unsigned char*>(bytes.data());
  for (size_t i = 0; i < n; i++) {
    out.push_back(d[b[i] >> 4]);
    out.push_back(d[b[i] & 0xF]);
    if (i + 1 < n) out.push_back(' ');
  }
  if (bytes.size() > n) out += " ...";
  return out;
}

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
