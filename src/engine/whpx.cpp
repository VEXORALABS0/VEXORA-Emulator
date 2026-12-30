// VEXORA Emulator — WHPX capability probe.
#include "engine/whpx.h"

#include <windows.h>

namespace vexora {

namespace {
using WHvGetCapabilityFn = HRESULT(WINAPI*)(int capabilityCode, void* capabilityBuffer,
                                            UINT32 bufferSizeInBytes, UINT32* writtenSize);
constexpr int kCapabilityCodeHypervisorPresent = 0x00000000;
}  // namespace

bool whpxAvailable() {
    HMODULE mod = LoadLibraryW(L"WinHvPlatform.dll");
    if (!mod) return false;
    bool present = false;
    auto fn = reinterpret_cast<WHvGetCapabilityFn>(GetProcAddress(mod, "WHvGetCapability"));
    if (fn) {
        BOOL hypervisorPresent = FALSE;
        UINT32 written = 0;
        HRESULT hr = fn(kCapabilityCodeHypervisorPresent, &hypervisorPresent, sizeof(hypervisorPresent), &written);
        present = SUCCEEDED(hr) && hypervisorPresent != FALSE;
    }
    FreeLibrary(mod);
    return present;
}

}  // namespace vexora
