#pragma once
// Phase 10.1: the OpenXR SDK link seam. Lives inside ve_xr so no OpenXR type
// (XrResult et al.) can cross AGENTS boundary 2 — callers see engine statuses
// only. This is the first thing in the engine that talks to the loader; the
// 10.2 session interface builds on the same containment.
namespace ve::xr {

enum class sdk_probe_status {
    runtime_unavailable, // loader answered; no XR runtime registered (headless gate host)
    loader_resolved,     // loader answered AND a runtime answered: instance created, torn down
    unexpected_result,   // anything else — the fetch/link story broke; fail loud
};

// Enumerate loader instance extensions (loader itself answers, no runtime
// needed), then attempt xrCreateInstance. Never throws, never crashes,
// returns a mapped status either way.
sdk_probe_status probe_loader();

} // namespace ve::xr
