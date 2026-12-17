#include <ve/xr/sdk_probe.h>

// The only OpenXR include in the engine (boundary 2). ve_xr links
// openxr_loader PRIVATE, so this include path exists nowhere else.
#include <openxr/openxr.h>

#include <cstdint>
#include <cstdio>

namespace ve::xr {

sdk_probe_status probe_loader() {
    // xrEnumerateInstanceExtensionProperties is answered by the loader
    // itself: success here proves the fetch/link, with or without a runtime.
    // std::uint32_t matches the API's uint32_t count-out (the SDK header has
    // no Xruint32 typedef at this tag).
    // NOTE (measured on the runtime-less gate host, 2026-12-17): the 1.1.65
    // loader resolves the default runtime *before answering enumeration*, so
    // this call itself returns XR_ERROR_RUNTIME_UNAVAILABLE (-51) with no
    // runtime registered. That is the clean no-runtime path, not a link
    // failure — accept it; the create_instance mapping below is the pin.
    std::uint32_t ext_count = 0;
    const XrResult enum_r = xrEnumerateInstanceExtensionProperties(nullptr, 0, &ext_count, nullptr);
    if (enum_r != XR_SUCCESS && enum_r != XR_ERROR_RUNTIME_UNAVAILABLE)
        return sdk_probe_status::unexpected_result;

    // Zero everything, then set: brace-init of only .type trips
    // -Werror=missing-field-initializers on the C struct.
    XrInstanceCreateInfo ici{};
    ici.type = XR_TYPE_INSTANCE_CREATE_INFO;
    ici.applicationInfo.apiVersion = XR_CURRENT_API_VERSION;
    std::snprintf(ici.applicationInfo.applicationName, XR_MAX_APPLICATION_NAME_SIZE, "ve_probe");
    std::snprintf(ici.applicationInfo.engineName, XR_MAX_ENGINE_NAME_SIZE, "void_engine");

    XrInstance instance = XR_NULL_HANDLE;
    const XrResult r = xrCreateInstance(&ici, &instance);
    if (r == XR_SUCCESS) { // a real runtime answered (dev workstation): tear straight down
        xrDestroyInstance(instance);
        return sdk_probe_status::loader_resolved;
    }
    // XR_ERROR_RUNTIME_UNAVAILABLE observed on the runtime-less headless gate
    // host (10.1 spike, 2026-12-16): loader present, no runtime manifest —
    // the spec's clean no-runtime failure. Any other code is a surprise.
    if (r == XR_ERROR_RUNTIME_UNAVAILABLE)
        return sdk_probe_status::runtime_unavailable;
    return sdk_probe_status::unexpected_result;
}

} // namespace ve::xr
