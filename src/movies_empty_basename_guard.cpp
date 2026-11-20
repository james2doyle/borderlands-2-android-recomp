// borderlands - project-side guard for the empty movie basename race.
//
// Guest sometimes attempts base movie open with an empty FString from a
// racy Coalesced_INT StartupMovies/SkippableMovies lookup, producing
// 'D:\WillowGame\Movies\.bik' -> 0xc000000f and no Bink slot completion
// (idle pool/Bink waiters). Rewrite that exact path to Attract.bik
// (SkippableMovies=NVidia,Attract,MegaIntro; Attract.bik present on disk).
// Narrow match only: empty basename, Movies dir, open dispositions.
//
// Second rewrite in same hooks: guest asks for MenuMap.umap but the cooked
// payload is loose at CookedXbox360/Menumap.xxx (see xam_mount_shadow.cpp).
// Narrow match only: basename exactly MenuMap.umap, open dispositions.
//
// Rewrites never touch the caller's buffer: a scoped system-heap copy of
// X_OBJECT_ATTRIBUTES + X_ANSI_STRING + path is forwarded to the SDK and freed
// when the open returns. That is safe for read-only guest .rdata and for tight
// ansi->maximum_length values.
#include <cstdint>
#include <cstring>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/system/kernel_state.h>
#include <rex/system/xio.h>
#include <rex/system/xthread.h>
#include <rex/types.h>

#include "borderlands_cvars.h"
#include "hook_utils.h"
#include "sdk_internal_decls.h"

using rex::system::X_ANSI_STRING;
using rex::system::X_IO_STATUS_BLOCK;
using rex::system::X_OBJECT_ATTRIBUTES;

namespace {

struct GuestAnsiPath {
  const X_ANSI_STRING* ansi = nullptr;
  std::string_view path;
};

bool ReadAnsiPath(ppc_ptr_t<X_OBJECT_ATTRIBUTES> object_attrs, GuestAnsiPath* out) {
  if (!object_attrs || object_attrs->name_ptr == 0) {
    return false;
  }
  auto* ansi = borderlands::hooks::GuestPtr<X_ANSI_STRING>(object_attrs->name_ptr);
  if (!ansi || ansi->pointer == 0 || ansi->length == 0) {
    return false;
  }
  auto* buf = borderlands::hooks::GuestPtr<char>(ansi->pointer, ansi->length);
  if (!buf) {
    return false;
  }
  out->ansi = ansi;
  out->path = borderlands::hooks::TrimGuestPath(std::string_view(buf, ansi->length));
  return true;
}

// Returns the guest path if it mentions something worth probing, else empty.
std::string ProbePath(ppc_ptr_t<X_OBJECT_ATTRIBUTES> object_attrs) {
  GuestAnsiPath guest;
  if (!ReadAnsiPath(object_attrs, &guest)) {
    return {};
  }
  if (!borderlands::hooks::ContainsCI(guest.path, "menumap") &&
      !borderlands::hooks::ContainsCI(guest.path, ".bik")) {
    return {};
  }
  return std::string(guest.path);
}

std::optional<std::string> RewritePath(std::string_view path) {
  path = borderlands::hooks::TrimGuestPath(path);
  const size_t slash = path.find_last_of("\\/");
  if (slash == std::string_view::npos) {
    return std::nullopt;
  }
  const std::string_view file = path.substr(slash + 1);
  const std::string_view dir = path.substr(0, slash + 1);

  // Empty basename: ...\Movies\.bik -> ...\Movies\Attract.bik.
  if (borderlands::hooks::EqualsCI(file, ".bik")) {
    if (!REXCVAR_GET(bl_movie_basename_rewrite) ||
        !borderlands::hooks::ContainsCI(dir, "movies")) {
      return std::nullopt;
    }
    return std::string(dir) + "Attract.bik";
  }

  // MenuMap.umap -> CookedXbox360/Menumap.xxx.
  if (borderlands::hooks::EqualsCI(file, "MenuMap.umap")) {
    if (!REXCVAR_GET(bl_menumap_rewrite)) {
      return std::nullopt;
    }
    if (borderlands::hooks::EndsWithCI(dir, "CookedXbox360\\") ||
        borderlands::hooks::EndsWithCI(dir, "CookedXbox360/")) {
      return std::string(dir) + "Menumap.xxx";
    }
    return std::string(dir) + "CookedXbox360" + dir.back() + "Menumap.xxx";
  }
  return std::nullopt;
}

// Owns a guest system-heap copy of the object attributes, ANSI string and path.
class ScopedGuestPath {
 public:
  ScopedGuestPath() = default;
  ~ScopedGuestPath() {
    if (storage_ != 0) {
      REX_KERNEL_MEMORY()->SystemHeapFree(storage_);
    }
  }
  ScopedGuestPath(const ScopedGuestPath&) = delete;
  ScopedGuestPath& operator=(const ScopedGuestPath&) = delete;

  bool Build(ppc_ptr_t<X_OBJECT_ATTRIBUTES> source, std::string_view path) {
    if (path.size() >= 0xFFFF) {
      return false;
    }
    constexpr size_t kAttrsSize = sizeof(X_OBJECT_ATTRIBUTES);
    constexpr size_t kAnsiSize = sizeof(X_ANSI_STRING);
    const size_t total = kAttrsSize + kAnsiSize + path.size() + 1;
    const uint32_t storage = REX_KERNEL_MEMORY()->SystemHeapAlloc(static_cast<uint32_t>(total));
    if (storage == 0) {
      return false;
    }
    auto* host = REX_KERNEL_MEMORY()->TranslateVirtual<uint8_t*>(storage);
    if (!host) {
      REX_KERNEL_MEMORY()->SystemHeapFree(storage);
      return false;
    }
    auto* attrs = reinterpret_cast<X_OBJECT_ATTRIBUTES*>(host);
    auto* ansi = reinterpret_cast<X_ANSI_STRING*>(host + kAttrsSize);
    char* text = reinterpret_cast<char*>(host + kAttrsSize + kAnsiSize);
    // Copy the raw guest fields (root_directory and attributes); name_ptr is
    // replaced below with the scratch string.
    *attrs = *source;
    std::memcpy(text, path.data(), path.size());
    text[path.size()] = '\0';
    ansi->length = static_cast<uint16_t>(path.size());
    ansi->maximum_length = static_cast<uint16_t>(path.size() + 1);
    ansi->pointer = storage + kAttrsSize + kAnsiSize;
    attrs->name_ptr = storage + kAttrsSize;
    storage_ = storage;
    attrs_ = ppc_ptr_t<X_OBJECT_ATTRIBUTES>(attrs, storage);
    return true;
  }

  ppc_ptr_t<X_OBJECT_ATTRIBUTES> get() const { return attrs_; }

 private:
  uint32_t storage_ = 0;
  ppc_ptr_t<X_OBJECT_ATTRIBUTES> attrs_{};
};

struct OpenTarget {
  ppc_ptr_t<X_OBJECT_ATTRIBUTES> attrs;
  std::string rewritten_path;
  ScopedGuestPath scratch;
};

void PrepareOpenTarget(ppc_ptr_t<X_OBJECT_ATTRIBUTES> object_attrs, OpenTarget* target) {
  target->attrs = object_attrs;
  GuestAnsiPath guest;
  if (!ReadAnsiPath(object_attrs, &guest)) {
    return;
  }
  auto rewritten = RewritePath(guest.path);
  if (!rewritten) {
    return;
  }
  if (!target->scratch.Build(object_attrs, *rewritten)) {
    static borderlands::hooks::CappedLog warn("movies rewrite scratch allocation failed");
    if (warn()) {
      REXKRNL_WARN("[borderlands] Movies/MenuMap rewrite skipped: SystemHeapAlloc failed for '{}'",
                   guest.path);
    }
    return;
  }
  target->attrs = target->scratch.get();
  target->rewritten_path = std::move(*rewritten);
}

void LogProbe(const char* site, u32 creation_disposition, const std::string& before,
              const std::string& rewritten, u32 result, bool has_disposition) {
  static borderlands::hooks::CappedLog probe_log("NtCreateFile/NtOpenFile path probe");
  if (before.empty() || !probe_log()) {
    return;
  }
  const std::string_view after = rewritten.empty() ? std::string_view(before)
                                                   : std::string_view(rewritten);
  auto* th = rex::system::XThread::GetCurrentThread();
  const uint32_t tid = th ? th->thread_id() : 0;
  uint32_t lr = 0;
  if (th && th->thread_state() && th->thread_state()->context()) {
    lr = static_cast<uint32_t>(th->thread_state()->context()->lr);
  }
  if (has_disposition) {
    REXKRNL_INFO(
        "[borderlands][probe] {} disp={} tid={} lr={:08X} path='{}' rewritten='{}' -> {:#010x}",
        site, creation_disposition, tid, lr, before, after, result);
  } else {
    REXKRNL_INFO("[borderlands][probe] {} tid={} lr={:08X} path='{}' rewritten='{}' -> {:#010x}",
                 site, tid, lr, before, after, result);
  }
}

u32 NtCreateFile_guarded(mapped_u32 handle_out, u32 desired_access,
                         ppc_ptr_t<X_OBJECT_ATTRIBUTES> object_attrs,
                         ppc_ptr_t<X_IO_STATUS_BLOCK> io_status_block,
                         mapped_u64 allocation_size_ptr, u32 file_attributes, u32 share_access,
                         u32 creation_disposition, u32 create_options) {
  const std::string probe = ProbePath(object_attrs);
  OpenTarget target;
  // Only open dispositions (kOpen=1, kOpenIf=3).
  if (creation_disposition == 1 || creation_disposition == 3) {
    PrepareOpenTarget(object_attrs, &target);
  } else {
    target.attrs = object_attrs;
  }
  u32 result = rex::kernel::xboxkrnl::NtCreateFile_entry(
      handle_out, desired_access, target.attrs, io_status_block, allocation_size_ptr,
      file_attributes, share_access, creation_disposition, create_options);
  LogProbe("NtCreateFile", creation_disposition, probe, target.rewritten_path, result, true);
  return result;
}

u32 NtOpenFile_guarded(mapped_u32 handle_out, u32 desired_access,
                       ppc_ptr_t<X_OBJECT_ATTRIBUTES> object_attributes,
                       ppc_ptr_t<X_IO_STATUS_BLOCK> io_status_block, u32 open_options) {
  const std::string probe = ProbePath(object_attributes);
  OpenTarget target;
  PrepareOpenTarget(object_attributes, &target);
  u32 result = rex::kernel::xboxkrnl::NtOpenFile_entry(handle_out, desired_access, target.attrs,
                                                       io_status_block, open_options);
  LogProbe("NtOpenFile", 0, probe, target.rewritten_path, result, false);
  return result;
}

}  // namespace

REX_HOOK_RAW(__imp__NtCreateFile) {
  rex::ppc::HostToGuestFunction<NtCreateFile_guarded>(ctx, base);
}

REX_HOOK_RAW(__imp__NtOpenFile) {
  rex::ppc::HostToGuestFunction<NtOpenFile_guarded>(ctx, base);
}
