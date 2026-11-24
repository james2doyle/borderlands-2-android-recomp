// borderlands - selective Android thread-placement policy.
//
// Extracted from thread_affinity.cpp so the CPU selection and name matching can
// be tested without Android, sysfs, or a device.
#pragma once

#include <algorithm>
#include <cstdint>
#include <string_view>
#include <vector>

namespace borderlands {

struct CpuCapacity {
  int index;
  uint64_t capacity;  // cpu_capacity, or cpuinfo_max_freq when unavailable.
};

enum class AffinityAction {
  kNone,
  kLittle,
  kRestore,
};

// Returns the slowest cluster among the process's allowed CPUs. Zero means the
// policy must do nothing: homogeneous CPUs, unknown capacities, or a little
// cluster that would contain the entire allowed set are not useful targets.
inline uint64_t LittleCoreMask(const std::vector<CpuCapacity>& cpus, uint64_t allowed) {
  uint64_t lowest = UINT64_MAX;
  uint64_t highest = 0;
  size_t known = 0;
  for (const auto& cpu : cpus) {
    if (cpu.index < 0 || cpu.index >= 64 || ((allowed >> cpu.index) & 1u) == 0) {
      continue;
    }
    if (cpu.capacity == 0) {
      return 0;
    }
    lowest = std::min(lowest, cpu.capacity);
    highest = std::max(highest, cpu.capacity);
    ++known;
  }
  if (known < 2 || lowest == highest) {
    return 0;
  }
  uint64_t little = 0;
  for (const auto& cpu : cpus) {
    if (cpu.index >= 0 && cpu.index < 64 && ((allowed >> cpu.index) & 1u) != 0 &&
        cpu.capacity == lowest) {
      little |= uint64_t{1} << cpu.index;
    }
  }
  return little == allowed ? 0 : little;
}

inline bool MatchesThreadPrefix(std::string_view name, std::string_view prefixes) {
  size_t start = 0;
  while (start <= prefixes.size()) {
    size_t end = prefixes.find(',', start);
    if (end == std::string_view::npos) {
      end = prefixes.size();
    }
    std::string_view item = prefixes.substr(start, end - start);
    while (!item.empty() && item.front() == ' ') {
      item.remove_prefix(1);
    }
    while (!item.empty() && item.back() == ' ') {
      item.remove_suffix(1);
    }
    if (!item.empty() && name.substr(0, item.size()) == item) {
      return true;
    }
    if (end == prefixes.size()) {
      break;
    }
    start = end + 1;
  }
  return false;
}

inline AffinityAction DecideThreadPlacement(std::string_view name,
                                            std::string_view light_prefixes,
                                            uint64_t little_mask,
                                            uint64_t current_mask) {
  if (little_mask == 0) {
    return AffinityAction::kNone;
  }
  if (MatchesThreadPrefix(name, light_prefixes)) {
    return current_mask == little_mask ? AffinityAction::kNone : AffinityAction::kLittle;
  }
  return current_mask == little_mask ? AffinityAction::kRestore : AffinityAction::kNone;
}

}  // namespace borderlands
