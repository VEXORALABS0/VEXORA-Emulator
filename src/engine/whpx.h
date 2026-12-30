// VEXORA Emulator — WHPX capability probe.
#pragma once

namespace vexora {

// Returns true if Windows Hypervisor Platform is present and enabled on this host.
// Loads WinHvPlatform.dll dynamically so the app runs (with TCG fallback) on hosts
// where the optional feature is not installed.
bool whpxAvailable();

}  // namespace vexora
