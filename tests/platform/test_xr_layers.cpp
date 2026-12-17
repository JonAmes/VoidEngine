// Phase 10.6 — composition layers: anchored quad panels recomposed per frame.
// Pure Tier-1: the mock's scripted head motion drives the law — a
// world-anchored layer HOLDS its world position (its head-space pose changes
// as the head moves); a rig-anchored layer TRACKS the head (its head-space
// pose is constant). Deterministic throughout: scripted frames only, ordered
// layer list, error values for bad poses.
#include <doctest/doctest.h>

#include <ve/core/math/mat4.h>
#include <ve/core/math/quat.h>
#include <ve/platform/xr_layer.h>
#include <ve/xr_mock/xr_mock.h>

#include <cmath>
#include <vector>

namespace {

using namespace ve::core::math;
// fp64 math aliases (AGENTS #5: poses are fp64; the repo aliases only the
// fp32 trio, so double instantiations are spelled out).
using vec3d = ve::core::math::vec3<double>;
using mat4d = ve::core::math::mat4<double>;
using ve::platform::compose_xr_layer;
using ve::platform::xr_layer;
using ve::platform::xr_layer_anchor;

bool mat_eq(const mat4<double>& a, const mat4<double>& b) {
    for (int i = 0; i < 16; ++i) {
        if (a.m[i] != b.m[i]) return false;
    }
    return true;
}

vec3d center_of(const mat4<double>& head_local) {
    return transform_point(head_local, vec3d{0.0, 0.0, 0.0});
}

} // namespace

TEST_CASE("xr_layers_anchored") {
    auto session = ve::xr_mock::create_mock_session({});
    using ve::platform::xr_session_state;
    REQUIRE(session->script_state(xr_session_state::synchronized).has_value());
    REQUIRE(session->script_state(xr_session_state::visible).has_value());
    REQUIRE(session->script_state(xr_session_state::focused).has_value());

    // Two panels: a world-pinned dash-sized quad and a head-locked HUD.
    xr_layer world_panel{};
    world_panel.anchor = xr_layer_anchor::world;
    world_panel.pose.position = {2.0, 1.0, -3.0};
    world_panel.pose.rotation = quat_yaw(0.5);
    world_panel.half_width = 0.4f;
    world_panel.half_height = 0.3f;

    xr_layer rig_hud{};
    rig_hud.anchor = xr_layer_anchor::rig;
    rig_hud.pose.position = {0.0, -0.3, -0.6};
    rig_hud.pose.rotation = quat_yaw(-0.2);
    rig_hud.half_width = 0.1f;
    rig_hud.half_height = 0.1f;

    // Ordered layer list (z-order law): composition iterates this order,
    // never an unordered container (AGENTS #5).
    const std::vector<xr_layer> layers{world_panel, rig_hud};

    // ---- Frame 1: head at origin (mock default). --------------------------
    auto ctx1 = session->wait_frame();
    REQUIRE(ctx1.has_value());
    auto views1 = session->begin_frame(*ctx1);
    REQUIRE(views1.has_value());
    REQUIRE(views1->size() == 2u);

    mat4<double> world1, rig1;
    for (const xr_layer& l : layers) {
        auto c = compose_xr_layer((*views1)[0], l);
        REQUIRE(c.has_value());
        if (l.anchor == xr_layer_anchor::world) world1 = *c; else rig1 = *c;
    }
    // Head identity => the world panel's head-space center is its authored
    // world position; the HUD's is its authored head-space position.
    CHECK(center_of(world1).x == doctest::Approx(2.0));
    CHECK(center_of(world1).y == doctest::Approx(1.0));
    CHECK(center_of(world1).z == doctest::Approx(-3.0));
    CHECK(center_of(rig1).x == doctest::Approx(0.0));
    CHECK(center_of(rig1).y == doctest::Approx(-0.3));
    CHECK(center_of(rig1).z == doctest::Approx(-0.6));
    // Authored yaw survives composition (basis_x of the panel = yaw(0.5) of
    // world +x): rotation is not dropped by the compose.
    const vec3d bx = center_of(world1);
    const vec3d bx1 = transform_point(world1, vec3d{1.0, 0.0, 0.0});
    const vec3d expect_bx{std::cos(0.5), 0.0, -std::sin(0.5)};
    const vec3d got_bx{bx1.x - bx.x, bx1.y - bx.y, bx1.z - bx.z};
    CHECK(got_bx.x == doctest::Approx(expect_bx.x).epsilon(1e-12));
    CHECK(got_bx.z == doctest::Approx(expect_bx.z).epsilon(1e-12));

    // Head move STAGED DURING frame 1: end_frame promotes it, so frame 2's
    // views carry it (10.4 staging law — staging after end_frame #1 would
    // land only at frame 3).
    trsd moved{};
    moved.position = {1.0, 0.5, 0.0};
    moved.rotation = quat_yaw(kPi_d / 2.0);
    session->script_head_move(moved);

    REQUIRE(session->end_frame(*ctx1).has_value());

    // ---- Frame 2: head moved. ---------------------------------------------
    auto ctx2 = session->wait_frame();
    REQUIRE(ctx2.has_value());
    auto views2 = session->begin_frame(*ctx2);
    REQUIRE(views2.has_value());
    REQUIRE(views2->size() == 2u);
    // Staging landed: the served head pose is the moved one.
    CHECK(views2->at(0).head_rig_local.position.x == doctest::Approx(1.0));
    CHECK(views2->at(1).head_rig_local.position.z == doctest::Approx(0.0));

    mat4<double> world2, rig2;
    for (const xr_layer& l : layers) {
        auto c = compose_xr_layer((*views2)[0], l);
        REQUIRE(c.has_value());
        if (l.anchor == xr_layer_anchor::world) world2 = *c; else rig2 = *c;
    }

    // RIG ANCHOR TRACKS: head-space pose is byte-identical across the head
    // move (it is the authored pose itself).
    CHECK_MESSAGE(mat_eq(rig1, rig2), "rig-anchored layer drifted under head motion");

    // WORLD ANCHOR HOLDS: composing frame 2's head matrix back onto the
    // head-space center recovers the AUTHORED world position — the panel did
    // not move; the head did.
    mat4<double> head2{};
    head2 = translation(moved.position) * to_mat4(moved.rotation);
    const vec3d back = transform_point(head2, center_of(world2));
    CHECK(back.x == doctest::Approx(2.0));
    CHECK(back.y == doctest::Approx(1.0));
    CHECK(back.z == doctest::Approx(-3.0));
    // And the head-space pose CHANGED (per-frame pose update — the whole
    // point of recomposition).
    CHECK(!mat_eq(world1, world2));

    // CPU reference pin (same code path as the implementation, so exact):
    // world2 == inv_rigid(head2) * pose(world_panel).
    auto head_inv = invert_rigid(head2);
    REQUIRE(head_inv.has_value());
    mat4<double> panel_pose{};
    panel_pose = translation(world_panel.pose.position) * to_mat4(world_panel.pose.rotation);
    CHECK(mat_eq(world2, *head_inv * panel_pose));

    // Bad poses are error values, never approximations (10.3 doctrine):
    // non-unit quaternion and scale != 1 both rejected.
    xr_layer bad_rot = world_panel;
    bad_rot.pose.rotation = quat<double>{0.0, 0.0, 0.0, 2.0};
    CHECK(!compose_xr_layer((*views2)[0], bad_rot).has_value());
    xr_layer bad_scale = world_panel;
    bad_scale.pose.scale = {2.0, 2.0, 2.0};
    CHECK(!compose_xr_layer((*views2)[0], bad_scale).has_value());
    // The rejects changed nothing: the good compose still reproduces exactly.
    auto again = compose_xr_layer((*views2)[0], world_panel);
    REQUIRE(again.has_value());
    CHECK(mat_eq(world2, *again));

    REQUIRE(session->end_frame(*ctx2).has_value());
}
