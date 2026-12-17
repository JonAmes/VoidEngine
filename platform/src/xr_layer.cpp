#include <ve/platform/xr_layer.h>

#include <ve/core/math/mat4.h>
#include <ve/core/math/quat.h>

namespace ve::platform {

namespace {

using namespace ve::core::math;

// Rigid mat4 from an authored trsd: scale must be exactly 1 (a layer's size
// channel is its half-extents, never pose scale), and the quaternion must be
// unit — both checked, a bad pose is an error value, never an approximation
// (half-applied transforms desync every later pin — 10.3 doctrine).
std::optional<mat4<double>> rigid(const trsd& t) {
    if (t.scale.x != 1.0 || t.scale.y != 1.0 || t.scale.z != 1.0) return std::nullopt;
    if (!invert_unit(t.rotation)) return std::nullopt;  // unit check, side-effect free
    return translation(t.position) * to_mat4(t.rotation);
}

} // namespace

std::optional<mat4<double>> compose_xr_layer(const xr_view& view, const xr_layer& layer) {
    const auto pose = rigid(layer.pose);
    if (!pose) return std::nullopt;
    if (layer.anchor == xr_layer_anchor::rig) {
        // Head-locked: the authored pose IS the head-space pose — it tracks
        // every head motion by construction.
        return pose;
    }
    const auto head = rigid(view.head_rig_local);
    if (!head) return std::nullopt;
    const auto head_inv = invert_rigid(*head);
    if (!head_inv) return std::nullopt;
    return *head_inv * *pose;
}

} // namespace ve::platform
