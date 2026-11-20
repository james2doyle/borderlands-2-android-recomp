// borderlands - central registration of project hook overrides.
//
// GetPPCFuncRegistry() is a header inline with module-local storage, so it must
// be touched from the same module that runs the hooks. Doing all overrides in
// one place (called from OnPostInitLogging) also means the registry is populated
// and logging is live, unlike per-file static initializers.
#include "hook_registry.h"

#include <cstddef>
#include <cstdint>

#include <rex/logging.h>
#include <rex/ppc/func.h>

#include "hook_utils.h"

REX_EXTERN(__imp__XamInputGetCapabilities);
REX_EXTERN(__imp__XamInputGetCapabilitiesEx);
REX_EXTERN(__imp__XamInputGetState);
REX_EXTERN(__imp__XamInputSetState);
REX_EXTERN(__imp__XamInputGetKeystroke);
REX_EXTERN(__imp__XamInputGetKeystrokeEx);

REX_EXTERN(__imp__XamContentCreateEx);
REX_EXTERN(__imp__XamContentCreate);
REX_EXTERN(__imp__XamContentCreateInternal);

REX_EXTERN(__imp__NtCreateFile);
REX_EXTERN(__imp__NtOpenFile);

REX_EXTERN(__imp__XamTaskSchedule);
REX_EXTERN(__imp__KeWaitForSingleObject);

REX_EXTERN(__imp__XamContentMountPackage);
REX_EXTERN(__imp__XamContentCreateAndMountPackage);
REX_EXTERN(__imp__XamContentOpenPackageFile);
REX_EXTERN(__imp__XamContentClosePackageFile);
REX_EXTERN(__imp__XamContentOpenFileInternal);
REX_EXTERN(__imp__XamContentGetMountedPackageByRootName);

REX_EXTERN(__imp__XamMediaVerificationCreate);
REX_EXTERN(__imp__XamMediaVerificationClose);
REX_EXTERN(__imp__XamMediaVerificationVerify);
REX_EXTERN(__imp__XamMediaVerificationFailedBlocks);
REX_EXTERN(__imp__XamMediaVerificationInject);

REX_EXTERN(__imp__XamUserGetDeviceId);
REX_EXTERN(__imp__XamContentGetDefaultDevice);

REX_EXTERN(__imp__XamVoiceSetMicArrayIdleUsers);

REX_EXTERN(__imp__XexCheckExecutablePrivilege);

REX_EXTERN(__imp__XamShowDirtyDiscErrorUI);
REX_EXTERN(__imp__XamLoaderLaunchTitle);
REX_EXTERN(__imp__XamLoaderTerminateTitle);

namespace borderlands::hooks {

void RegisterPPCOverrides() {
  const size_t applied = OverrideRegistryEntries({
      {"__imp__XamInputGetCapabilities", &__imp__XamInputGetCapabilities},
      {"__imp__XamInputGetCapabilitiesEx", &__imp__XamInputGetCapabilitiesEx},
      {"__imp__XamInputGetState", &__imp__XamInputGetState},
      {"__imp__XamInputSetState", &__imp__XamInputSetState},
      {"__imp__XamInputGetKeystroke", &__imp__XamInputGetKeystroke},
      {"__imp__XamInputGetKeystrokeEx", &__imp__XamInputGetKeystrokeEx},
      {"__imp__XamContentCreateEx", &__imp__XamContentCreateEx},
      {"__imp__XamContentCreate", &__imp__XamContentCreate},
      {"__imp__XamContentCreateInternal", &__imp__XamContentCreateInternal},
      {"__imp__NtCreateFile", &__imp__NtCreateFile},
      {"__imp__NtOpenFile", &__imp__NtOpenFile},
      {"__imp__XamTaskSchedule", &__imp__XamTaskSchedule},
      {"__imp__KeWaitForSingleObject", &__imp__KeWaitForSingleObject},
      {"__imp__XamContentMountPackage", &__imp__XamContentMountPackage},
      {"__imp__XamContentCreateAndMountPackage", &__imp__XamContentCreateAndMountPackage},
      {"__imp__XamContentOpenPackageFile", &__imp__XamContentOpenPackageFile},
      {"__imp__XamContentClosePackageFile", &__imp__XamContentClosePackageFile},
      {"__imp__XamContentOpenFileInternal", &__imp__XamContentOpenFileInternal},
      {"__imp__XamContentGetMountedPackageByRootName", &__imp__XamContentGetMountedPackageByRootName},
      {"__imp__XamMediaVerificationCreate", &__imp__XamMediaVerificationCreate},
      {"__imp__XamMediaVerificationClose", &__imp__XamMediaVerificationClose},
      {"__imp__XamMediaVerificationVerify", &__imp__XamMediaVerificationVerify},
      {"__imp__XamMediaVerificationFailedBlocks", &__imp__XamMediaVerificationFailedBlocks},
      {"__imp__XamMediaVerificationInject", &__imp__XamMediaVerificationInject},
      {"__imp__XamUserGetDeviceId", &__imp__XamUserGetDeviceId},
      {"__imp__XamContentGetDefaultDevice", &__imp__XamContentGetDefaultDevice},
      {"__imp__XamVoiceSetMicArrayIdleUsers", &__imp__XamVoiceSetMicArrayIdleUsers},
      {"__imp__XexCheckExecutablePrivilege", &__imp__XexCheckExecutablePrivilege},
      {"__imp__XamShowDirtyDiscErrorUI", &__imp__XamShowDirtyDiscErrorUI},
      {"__imp__XamLoaderLaunchTitle", &__imp__XamLoaderLaunchTitle},
      {"__imp__XamLoaderTerminateTitle", &__imp__XamLoaderTerminateTitle},
  });
  REXKRNL_INFO("[borderlands] PPC registry overrides applied: {}/31", applied);
}

}  // namespace borderlands::hooks
