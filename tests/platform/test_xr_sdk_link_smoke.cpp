// Phase 10.1 — OpenXR SDK link smoke (docs/phase-10-openxr/checklist.md 10.1).
// The headless gate host has no XR runtime registered. Pinned on the host
// itself (2026-12-17): the 1.1.65 loader answers BOTH enumeration and
// xrCreateInstance with XR_ERROR_RUNTIME_UNAVAILABLE (-51), printing its own
// "failed to determine active runtime file path" log lines to stderr —
// expected noise, not a failure. No crash, no hang. A box with a real runtime
// may instead get loader_resolved; both outcomes are well-defined.
// unexpected_result means the SDK story broke — fail loud (8.8 doctrine).
#include <ve/xr/sdk_probe.h>

#include <doctest/doctest.h>

TEST_CASE("xr_sdk_link_smoke: loader resolves, no-runtime path pinned") {
    const auto s = ve::xr::probe_loader();
    MESSAGE("probe_loader -> ", static_cast<int>(s));
    CHECK(s == ve::xr::sdk_probe_status::runtime_unavailable); // gate host pin
    CHECK(s != ve::xr::sdk_probe_status::unexpected_result);   // any-host floor
}
