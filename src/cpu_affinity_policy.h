// borderlands - CPU selection for the optional middle-cluster pinning policy.
//
// Extracted from thread_affinity.cpp so the policy is testable off-device.
#pragma once

#include <vector>

namespace borderlands {

// Fills `out` with the CPUs bl_thread_pin_middle selects on a device reporting
// `ncpu` configured CPUs, and returns false when pinning should not be
// attempted. cpus 3-6 are the middle cluster on big.LITTLE phones; a device
// with fewer than 7 CPUs falls back to everything but cpu0.
inline bool MiddleClusterCpus(long ncpu, std::vector<int>& out) {
  out.clear();
  if (ncpu >= 7) {
    out = {3, 4, 5, 6};
    return true;
  }
  if (ncpu > 1) {
    for (long c = 1; c < ncpu; ++c) {
      out.push_back(static_cast<int>(c));
    }
    return true;
  }
  return false;
}

}  // namespace borderlands
