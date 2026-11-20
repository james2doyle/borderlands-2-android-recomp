// borderlands - single source of truth for SDK *_entry declarations.
//
// These functions are exported by rexruntime but are not declared in the public
// SDK headers. Keeping every forward declaration here means an SDK update that
// changes a signature breaks in one place instead of drifting silently across
// the hook files.
#pragma once

#include <cstdint>

#include <rex/input/input.h>
#include <rex/system/xio.h>
#include <rex/types.h>

namespace rex::kernel::xam {

// Mirrors the private SDK struct in src/kernel/xam/xam_task.cpp. Only its size
// matters here; the pointer is forwarded unchanged to the SDK.
struct XTASK_MESSAGE {
  uint8_t _unused[0x1C];
};
static_assert(sizeof(XTASK_MESSAGE) == 0x1C, "XTASK_MESSAGE layout");

u32 XamInputGetCapabilities_entry(u32 user_index, u32 flags,
                                  ppc_ptr_t<rex::input::X_INPUT_CAPABILITIES> caps);
u32 XamInputGetCapabilitiesEx_entry(u32 unk, u32 user_index, u32 flags,
                                    ppc_ptr_t<rex::input::X_INPUT_CAPABILITIES> caps);
u32 XamInputGetState_entry(u32 user_index, u32 flags,
                           ppc_ptr_t<rex::input::X_INPUT_STATE> input_state);
u32 XamInputSetState_entry(u32 user_index, u32 unk,
                           ppc_ptr_t<rex::input::X_INPUT_VIBRATION> vibration);
u32 XamInputGetKeystroke_entry(u32 user_index, u32 flags,
                               ppc_ptr_t<rex::input::X_INPUT_KEYSTROKE> keystroke);
u32 XamInputGetKeystrokeEx_entry(mapped_u32 user_index_ptr, u32 flags,
                                 ppc_ptr_t<rex::input::X_INPUT_KEYSTROKE> keystroke);

u32 XamContentCreateEx_entry(u32 user_index, mapped_string root_name,
                             mapped_void content_data_ptr, u32 flags, mapped_u32 disposition_ptr,
                             mapped_u32 license_mask_ptr, u32 cache_size, u64 content_size,
                             mapped_void overlapped_ptr);
u32 XamContentCreate_entry(u32 user_index, mapped_string root_name, mapped_void content_data_ptr,
                           u32 flags, mapped_u32 disposition_ptr, mapped_u32 license_mask_ptr,
                           mapped_void overlapped_ptr);
u32 XamContentCreateInternal_entry(mapped_string root_name, mapped_void content_data_ptr,
                                   u32 flags, mapped_u32 disposition_ptr,
                                   mapped_u32 license_mask_ptr, u32 cache_size, u64 content_size,
                                   mapped_void overlapped_ptr);

u32 XamTaskSchedule_entry(mapped_void callback, ppc_ptr_t<XTASK_MESSAGE> message,
                          mapped_u32 unknown, mapped_u32 handle_ptr);

void XamLoaderLaunchTitle_entry(mapped_string raw_name_ptr, u32 flags);
void XamLoaderTerminateTitle_entry();

void XamShowDirtyDiscErrorUI_entry(u32 user_index);

}  // namespace rex::kernel::xam

namespace rex::kernel::xboxkrnl {

u32 KeWaitForSingleObject_entry(mapped_void object_ptr, u32 wait_reason, u32 processor_mode,
                                u32 alertable, mapped_u64 timeout_ptr);

u32 XexCheckExecutablePrivilege_entry(u32 privilege);

u32 NtCreateFile_entry(mapped_u32 handle_out, u32 desired_access,
                       ppc_ptr_t<rex::system::X_OBJECT_ATTRIBUTES> object_attrs,
                       ppc_ptr_t<rex::system::X_IO_STATUS_BLOCK> io_status_block,
                       mapped_u64 allocation_size_ptr, u32 file_attributes, u32 share_access,
                       u32 creation_disposition, u32 create_options);
u32 NtOpenFile_entry(mapped_u32 handle_out, u32 desired_access,
                     ppc_ptr_t<rex::system::X_OBJECT_ATTRIBUTES> object_attributes,
                     ppc_ptr_t<rex::system::X_IO_STATUS_BLOCK> io_status_block, u32 open_options);

}  // namespace rex::kernel::xboxkrnl
