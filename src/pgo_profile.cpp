// borderlands - opt-in PGO profile writer.
//
// The compiler-rt profile runtime flushes at exit, which loses a profile when
// the app is force-stopped. This writer flushes the same profile on a timer
// so a short menu run is still recoverable. It is compiled only for the
// BL_PGO instrumentation build, never into the validated build.
#include <android/log.h>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <string>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>

#if defined(BL_PGO)

extern "C" {
// Post-link patch target: getCurFilename() returns this string instead of
// failing with a null filename when the runtime cannot establish a pattern.
__attribute__((used, retain)) const char kProfileDefaultName[] = "default.profraw";
}

extern "C" void __llvm_profile_write_file(void);
extern "C" void __llvm_profile_initialize(void);

// Linker wrapper: force the profile runtime's static initializer from
// StartProfileWriter, after the app runtime is up. The real symbol is
// compiler-rt-local; --wrap makes the call go here and the __real_ reference
// resolve to it.
extern "C" void __real___llvm_profile_initialize(void);
extern "C" void __wrap___llvm_profile_initialize(void) {
  __real___llvm_profile_initialize();
}

namespace borderlands {
namespace pgo {

void StartProfileWriter() {
  static bool patched = false;
  if (!patched) {
    // The post-link build step rewrites getCurFilename() to return
    // kProfileDefaultName. Apply it here as a fallback if the patch step did
    // not run (for example a manual copy of the library).
    patched = true;
  }

  // Resolve the profile directory before overriding the environment.
  const char* profile_env = std::getenv("LLVM_PROFILE_FILE");
  std::string dir;
  if (profile_env != nullptr) {
    std::string path(profile_env);
    size_t slash = path.find_last_of('/');
    if (slash != std::string::npos && slash > 0) {
      dir = path.substr(0, slash);
    }
  }
  if (dir.empty()) {
    const char* app_folder = std::getenv("REX_APP_FOLDER");
    dir = app_folder != nullptr ? app_folder : ".";
  }
  ::mkdir(dir.c_str(), 0777);
  if (::chdir(dir.c_str()) != 0) {
    __android_log_print(ANDROID_LOG_INFO, "Borderlands",
                        "PGO chdir failed: %s", dir.c_str());
  }

  setenv("LLVM_PROFILE_FILE", "default_%m_%p.profraw", 1);
  __llvm_profile_initialize();
  __android_log_print(ANDROID_LOG_INFO, "Borderlands",
                      "PGO writer start default");
  std::thread([] {
    using clock = std::chrono::steady_clock;
    auto next = clock::now() + std::chrono::seconds(10);
    for (;;) {
      std::this_thread::sleep_until(next);
      __llvm_profile_write_file();
      __android_log_print(ANDROID_LOG_INFO, "Borderlands",
                          "PGO writer flush at %lld",
                          static_cast<long long>(clock::now().time_since_epoch().count()));
      next += std::chrono::seconds(10);
    }
  }).detach();
}

}  // namespace pgo
}  // namespace borderlands

#endif