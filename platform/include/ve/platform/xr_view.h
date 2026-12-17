#pragma once
#include <ve/core/math/quat.h>

#include <cstdint>

// Phase 10.2 — the engine-side XR view vocabulary (AGENTS boundary 2): nothing
// here is an OpenXR type; these are the shapes gfx/game see of a headset. The
// real runtime fills them in platform/xr/; the mock fills them in
// platform/xr_mock/. They are deliberately shaped to land in gfx::eye_def and
// gfx::frustum with no conversion surprises:
//  - the head pose is RIG-LOCAL and fp64 (sim width, AGENTS #4): the rig sits
//    in the world (camera_rig::set_rig), the head sits in the rig;
//  - projection arrives as signed tans + near/far, never an aspect (#6 law);
//  - recommended target size comes from the runtime, never a window.
namespace ve::platform {

// Ordered-list semantics: eye index is semantic (instance eye index in 3.9;
// same convention as camera_rig::add_eye).
enum class xr_view_kind { left_eye, right_eye };

// Per-view projection recommendation, as tans (mirrors gfx::frustum fields).
struct xr_frustum_suggestion {
    // Signed tan half-angles: l<0<r, b<0<t for a normal eye.
    float l = 0.0f, r = 0.0f, b = 0.0f, t = 0.0f;
    float near_z = 0.1f;   // runtime recommendations set these explicitly
    float far_z = 1000.0f;
};

// One view: head pose in rig space + what the runtime recommends to render.
struct xr_view {
    xr_view_kind kind = xr_view_kind::left_eye;
    ve::core::math::trsd head_rig_local{};
    xr_frustum_suggestion fov{};
    std::uint32_t recommended_width = 0;
    std::uint32_t recommended_height = 0;
    // Mirrors OpenXR XrViewConfigurationView.recommendedViewportScale: a
    // runtime hint in [0,1] on how much of the recommendation to actually
    // render (foveated/adaptive budgets land here, not in window math).
    float recommended_viewport_scale = 1.0f;
};

// Pixel size a view asks for: the runtime's per-eye recommendation scaled by
// its viewport scale — NEVER derived from a window aspect (#6 law). Half-up
// rounding keeps equal inputs round to equal sizes for both eyes, so an
// asymmetric pair only ever differs by what the runtime actually recommended.
struct xr_view_target_size {
    int width;
    int height;
};

constexpr xr_view_target_size xr_target_size(const xr_view& v) {
    return {static_cast<int>(v.recommended_width * v.recommended_viewport_scale + 0.5f),
            static_cast<int>(v.recommended_height * v.recommended_viewport_scale + 0.5f)};
}

} // namespace ve::platform
