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
// XamContentCreateEx with an OVERLAPPED (async open of a save), the call
// returns ERROR_IO_PENDING, the game reuses that buffer (stack), and the
// dispatch thread later (after a deliberate delay) hashes / converts the now
// garbage "root name" -> utfcpp throws invalid_utf8 -> REX_FATAL.
//
// Fix: the exe defines its own __imp__XamContentCreateEx (shadows the SDK
// export, same mechanism as xam_input_lock.cpp). It copies the root name into
// process-lifetime host storage (interned; games use a handful of root names)
// and forwards to the SDK's unchanged XamContentCreateEx_entry with a
// MappedPtr<char> whose host pointer is that stable copy (the guest address is
// kept). XCONTENT_DATA is already copied by value inside the SDK, so only the
// root name needed this. Remove this file once the SDK captures std::string.

#include <atomic>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <set>
#include <string>
#include <string_view>

#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/types.h>

namespace rex::kernel::xam {
// Exported from rexruntime (see xam_content.cpp in the SDK source).
u32 XamContentCreateEx_entry(u32 user_index, mapped_string root_name, mapped_void content_data_ptr,
                             u32 flags, mapped_u32 disposition_ptr, mapped_u32 license_mask_ptr,
                             u32 cache_size, u64 content_size, mapped_void overlapped_ptr);
}  // namespace rex::kernel::xam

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

std::string Hex(const void* p, size_t n) {
  static const char* d = "0123456789ABCDEF";
  std::string out;
  auto b = static_cast<const unsigned char*>(p);
  for (size_t i = 0; i < n; i++) {
    out.push_back(d[b[i] >> 4]);
    out.push_back(d[b[i] & 0xF]);
    if (i + 1 < n) out.push_back(' ');
  }
  return out;
}

// Stable storage: std::set nodes never move, so c_str() stays valid forever.
const char* InternRootName(std::string_view name) {
  static std::mutex m;
  static std::set<std::string, std::less<>> names;
  std::lock_guard<std::mutex> lock(m);
  auto it = names.find(name);
  if (it == names.end()) it = names.emplace(name).first;
  return it->c_str();
}

void NoteActive() {
  static std::atomic<bool> logged{false};
  if (!logged.exchange(true)) {
    REXKRNL_INFO("[borderlands] XamContentCreateEx root-name copy hook active (async save-load fix)");
  }
}

u32 XamContentCreateEx_guarded(u32 user_index, mapped_string root_name,
                               mapped_void content_data_ptr, u32 flags,
                               mapped_u32 disposition_ptr, mapped_u32 license_mask_ptr,
                               u32 cache_size, u64 content_size, mapped_void overlapped_ptr) {
  NoteActive();

  const std::string_view root = root_name.value();
  std::string file_name;
  if (content_data_ptr) {
    // XCONTENT_DATA: device_id(4) content_type(4) display_name(256) file_name[42]
    const char* raw = content_data_ptr.as<const char*>() + 0x108;
    file_name.assign(raw, strnlen(raw, 42));
  }

  REXKRNL_INFO(
      "[borderlands] XamContentCreateEx user={} root='{}' file='{}' flags={:08X} overlapped={:08X}",
      user_index, IsValidUtf8(root) ? std::string(root) : std::string("<invalid>"),
      IsValidUtf8(file_name) ? file_name : std::string("<invalid>"), static_cast<uint32_t>(flags),
      overlapped_ptr.guest_address());
  if (!IsValidUtf8(root) || !IsValidUtf8(file_name)) {
    REXKRNL_WARN("[borderlands] XamContentCreateEx non-UTF-8 input: root=[{}] file=[{}]",
                 Hex(root.data(), root.size()), Hex(file_name.data(), file_name.size()));
  }

  mapped_string stable_root = root_name;
  if (root_name) {
    stable_root = mapped_string(const_cast<char*>(InternRootName(root)),
                                     root_name.guest_address());
  }
  return rex::kernel::xam::XamContentCreateEx_entry(user_index, stable_root, content_data_ptr, flags,
                                                    disposition_ptr, license_mask_ptr, cache_size,
                                                    content_size, overlapped_ptr);
}

}  // namespace

REX_HOOK_RAW(__imp__XamContentCreateEx) {
  rex::ppc::HostToGuestFunction<XamContentCreateEx_guarded>(ctx, base);
}
