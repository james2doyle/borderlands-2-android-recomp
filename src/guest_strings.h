// borderlands - guest path/string logic, standard-library only.
//
// These helpers used to live in the hook files and hook_utils.h. They are pure
// (no REX_KERNEL_MEMORY, no cvars) so tests/tier_a_tests.cpp can exercise them
// without the SDK, a guest image, or a device. hook_utils.h re-exports them as
// borderlands::hooks::* for the existing call sites; the hooks pass their cvar
// values in explicitly instead of reading them here.
#pragma once

#include <algorithm>
#include <array>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace borderlands::strings {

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

// Exact startup-movie names, compared after stripping directory and .bik.
// Do not go back to a substring match such as "_int": localized cutscenes
// (for example Prologue_INT) would match and be skipped.
inline constexpr std::array<std::string_view, 9> kStartupMovieNames = {
    "megaintro", "megaintro_int", "nvidia", "nvidia_int", "startup",
    "startup_int", "2k_logo",     "gearbox_logo", "_int",
};

inline std::string_view MovieBasename(std::string_view name) {
  name = TrimGuestPath(name);
  const size_t slash = name.find_last_of("\\/");
  if (slash != std::string_view::npos) {
    name = name.substr(slash + 1);
  }
  if (EndsWithCI(name, ".bik")) {
    name.remove_suffix(4);
  }
  return name;
}

inline bool IsStartupMovieName(std::string_view name) {
  const std::string_view basename = MovieBasename(name);
  // Attract is a deliberate menu movie; skipping it stalls the title.
  if (EqualsCI(basename, "attract")) {
    return false;
  }
  for (const std::string_view candidate : kStartupMovieNames) {
    if (EqualsCI(basename, candidate)) {
      return true;
    }
  }
  return false;
}

// Open-path rewrites applied before the SDK sees the guest path. The hooks fill
// this from the bl_* cvars so the decision itself stays testable.
struct RewritePolicy {
  bool empty_movie_basename = true;  // ...\Movies\.bik -> ...\Movies\Attract.bik
  bool menumap = true;               // MenuMap.umap -> CookedXbox360/Menumap.xxx
};

// Returns the replacement path for a guest open, or nullopt to forward the
// original. Only open dispositions reach here (the caller filters those).
inline std::optional<std::string> RewriteOpenPath(std::string_view path, RewritePolicy policy) {
  path = TrimGuestPath(path);
  const size_t slash = path.find_last_of("\\/");
  if (slash == std::string_view::npos) {
    return std::nullopt;
  }
  const std::string_view file = path.substr(slash + 1);
  const std::string_view dir = path.substr(0, slash + 1);

  // Empty basename: ...\Movies\.bik -> ...\Movies\Attract.bik.
  if (EqualsCI(file, ".bik")) {
    if (!policy.empty_movie_basename || !ContainsCI(dir, "movies")) {
      return std::nullopt;
    }
    return std::string(dir) + "Attract.bik";
  }

  // MenuMap.umap -> CookedXbox360/Menumap.xxx.
  if (EqualsCI(file, "MenuMap.umap")) {
    if (!policy.menumap) {
      return std::nullopt;
    }
    if (EndsWithCI(dir, "CookedXbox360\\") || EndsWithCI(dir, "CookedXbox360/")) {
      return std::string(dir) + "Menumap.xxx";
    }
    return std::string(dir) + "CookedXbox360" + dir.back() + "Menumap.xxx";
  }
  return std::nullopt;
}

// Strict UTF-8 check for guest strings that the SDK will hash/convert (utfcpp
// throws invalid_utf8, which becomes REX_FATAL on the dispatch thread).
inline bool IsValidUtf8(std::string_view s) {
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
inline std::string Hex(std::string_view bytes) {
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

}  // namespace borderlands::strings
