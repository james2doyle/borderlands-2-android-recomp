// borderlands - selective Android thread placement, default off.
#include "thread_affinity.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

#include <rex/cvar.h>
#include <rex/logging.h>

#include "borderlands_cvars.h"
#include "cpu_affinity_policy.h"

#if defined(__ANDROID__)
#include <dirent.h>
#include <pthread.h>
#include <sched.h>
#include <unistd.h>
#endif

namespace borderlands {
namespace {

#if defined(__ANDROID__)
constexpr std::string_view kLightThreadPrefixes =
    "XMA Decoder,Audio Worker,Audio bomba,Vulkan Storage";
constexpr auto kScanInterval = std::chrono::milliseconds(250);

struct PlacementConfig {
  uint64_t allowed = 0;
  uint64_t little = 0;
};

uint64_t MaskOf(const cpu_set_t& set) {
  uint64_t mask = 0;
  for (int cpu = 0; cpu < 64 && cpu < CPU_SETSIZE; ++cpu) {
    if (CPU_ISSET(cpu, &set)) {
      mask |= uint64_t{1} << cpu;
    }
  }
  return mask;
}

cpu_set_t SetOf(uint64_t mask) {
  cpu_set_t set;
  CPU_ZERO(&set);
  for (int cpu = 0; cpu < 64 && cpu < CPU_SETSIZE; ++cpu) {
    if ((mask >> cpu) & 1u) {
      CPU_SET(cpu, &set);
    }
  }
  return set;
}

uint64_t ReadNumber(const std::string& path) {
  std::ifstream input(path);
  uint64_t value = 0;
  return input >> value ? value : 0;
}

PlacementConfig ReadPlacementConfig() {
  PlacementConfig config;
  cpu_set_t allowed;
  CPU_ZERO(&allowed);
  if (sched_getaffinity(getpid(), sizeof(allowed), &allowed) != 0) {
    return config;
  }
  config.allowed = MaskOf(allowed);
  std::vector<CpuCapacity> cpus;
  for (int cpu = 0; cpu < 64; ++cpu) {
    if (((config.allowed >> cpu) & 1u) == 0) {
      continue;
    }
    const std::string base = "/sys/devices/system/cpu/cpu" + std::to_string(cpu);
    uint64_t capacity = ReadNumber(base + "/cpu_capacity");
    if (capacity == 0) {
      capacity = ReadNumber(base + "/cpufreq/cpuinfo_max_freq");
    }
    cpus.push_back({cpu, capacity});
  }
  config.little = LittleCoreMask(cpus, config.allowed);
  return config;
}

std::string ReadThreadName(pid_t tid) {
  std::ifstream input("/proc/self/task/" + std::to_string(tid) + "/comm");
  std::string name;
  std::getline(input, name);
  return name;
}

void PlacementMonitor() {
  const PlacementConfig config = ReadPlacementConfig();
  if (config.little == 0) {
    REXKRNL_INFO("[borderlands] thread placement inactive: no distinct little cluster");
    return;
  }
  REXKRNL_INFO("[borderlands] thread placement active: allowed={:x} little={:x}",
               config.allowed, config.little);

  std::atomic<uint32_t> logged_actions{0};
  for (;;) {
    DIR* directory = opendir("/proc/self/task");
    if (directory == nullptr) {
      std::this_thread::sleep_for(kScanInterval);
      continue;
    }
    while (dirent* entry = readdir(directory)) {
      char* end = nullptr;
      const long parsed = std::strtol(entry->d_name, &end, 10);
      if (end == entry->d_name || *end != '\0' || parsed <= 0) {
        continue;
      }
      const pid_t tid = static_cast<pid_t>(parsed);
      const std::string name = ReadThreadName(tid);
      if (name.empty()) {
        continue;
      }
      cpu_set_t current;
      CPU_ZERO(&current);
      if (sched_getaffinity(tid, sizeof(current), &current) != 0) {
        continue;
      }
      const AffinityAction action = DecideThreadPlacement(
          name, kLightThreadPrefixes, config.little, MaskOf(current));
      if (action == AffinityAction::kNone) {
        continue;
      }
      const uint64_t target = action == AffinityAction::kLittle ? config.little : config.allowed;
      const cpu_set_t target_set = SetOf(target);
      if (sched_setaffinity(tid, sizeof(target_set), &target_set) != 0) {
        continue;
      }
      if (logged_actions.fetch_add(1, std::memory_order_relaxed) < 32) {
        REXKRNL_INFO("[borderlands] thread placement tid={} name={} action={} mask={:x}",
                     tid, name, action == AffinityAction::kLittle ? "little" : "restore", target);
      }
    }
    closedir(directory);
    std::this_thread::sleep_for(kScanInterval);
  }
}
#endif

}  // namespace

void ApplyThreadAffinity() {
  static std::atomic_flag started = ATOMIC_FLAG_INIT;
  if (!REXCVAR_GET(bl_thread_placement)) {
    return;
  }
  if (started.test_and_set()) {
    return;
  }
#if defined(__ANDROID__)
  try {
    std::thread monitor([] {
      pthread_setname_np(pthread_self(), "BL2 Affinity");
      PlacementMonitor();
    });
    monitor.detach();
  } catch (const std::system_error& error) {
    REXKRNL_WARN("[borderlands] could not start thread placement: {}", error.what());
  }
#else
  REXKRNL_INFO("[borderlands] thread placement requested but unsupported on this platform");
#endif
}

}  // namespace borderlands
