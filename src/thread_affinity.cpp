// borderlands - optional game-thread CPU pinning, default off.
#include "thread_affinity.h"

#include <atomic>

#include <rex/cvar.h>
#include <rex/logging.h>

#include "borderlands_cvars.h"
#include "cpu_affinity_policy.h"

#if defined(__ANDROID__)
#include <sched.h>
#include <unistd.h>
#endif

namespace borderlands {

void ApplyThreadAffinity() {
  static std::atomic<bool> logged{false};
  if (!REXCVAR_GET(bl_thread_pin_middle)) {
    return;
  }
#if defined(__ANDROID__)
  std::vector<int> cpus;
  // Middle cluster only (cpus 3-6): skip prime tier + little cores.
  // If the device has fewer than 7 cpus, fall back to all-but-cpu0.
  if (!MiddleClusterCpus(sysconf(_SC_NPROCESSORS_CONF), cpus)) {
    return;
  }
  cpu_set_t set;
  CPU_ZERO(&set);
  for (const int cpu : cpus) {
    CPU_SET(cpu, &set);
  }
  if (sched_setaffinity(0, sizeof(set), &set) != 0) {
    if (!logged.exchange(true)) {
      REXKRNL_WARN("[borderlands] thread pinning failed (errno preserved)");
    }
    return;
  }
  if (!logged.exchange(true)) {
    REXKRNL_INFO("[borderlands] thread pinning active: middle cluster");
  }
#else
  if (!logged.exchange(true)) {
    REXKRNL_INFO("[borderlands] thread pinning requested but not supported on this platform");
  }
#endif
}

}  // namespace borderlands
