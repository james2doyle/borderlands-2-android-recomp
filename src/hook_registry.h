// borderlands - central registration of project hook overrides.
#pragma once

namespace borderlands::hooks {

// Swaps the project's hook bodies into the SDK PPC function registry so the
// guest's dynamic XexGetProcedureAddress lookups reach them. Call once, after
// logging is initialized (BorderlandsApp::OnPostInitLogging).
void RegisterPPCOverrides();

}  // namespace borderlands::hooks
