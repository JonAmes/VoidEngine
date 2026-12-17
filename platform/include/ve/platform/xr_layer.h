#pragma once

// Phase 10.6 — XR composition layers: engine-side model of anchored
// world-space quad panels (the rail diegetic / world-space UI rides these).
// Pure platform logic: no XR API, no Vulkan — the renderer turns a composed
// layer into geometry through the normal pass machinery.

#include <ve/core/math/mat4.h>
#include <ve/core/math/quat.h>

#include "xr_view.h"

#include <optional>
#include <vector>

namespace ve::platform {

// What a layer's authored pose is expressed relative to.
//   world: pinned in world space — it does NOT move with the head; the
//          composed head-space pose changes as the head moves (the anchor
//          "holds" in the world).
//   rig:   pinned to the head rig (head-locked, e.g. a follow panel) — the
//          composed head-space pose is the authored pose itself, so it
//          tracks head motion exactly.
enum class xr_layer_anchor { world, rig };

// One composition layer: a quad panel of half-extents (half_width,
// half_height) meters at `pose` in its anchor's space. The pose's scale is
// ignored by design — extent IS the size channel — composition treats it as
// rigid (rotation about the panel center, then translation).
struct xr_layer {
    ve::core::math::trsd pose{};
    xr_layer_anchor anchor = xr_layer_anchor::world;
    float half_width = 0.0f;
    float half_height = 0.0f;
};

// Layer list is an ordered container (determinism, AGENTS #5): composition
// order is z-order, never map-iteration order.

// The layer transform in THIS view's head space — what the renderer
// multiplies quad geometry by. world: inv(head_rig_local) * pose; rig: pose.
// Returns nullopt (error value, never a throw) when either pose carries a
// non-unit quaternion or a non-rigid scale — a half-applied transform
// desyncs every later pin, so a bad pose is reported, not approximated.
std::optional<ve::core::math::mat4<double>> compose_xr_layer(const xr_view& view,
                                                      const xr_layer& layer);

} // namespace ve::platform
