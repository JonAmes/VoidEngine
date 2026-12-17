// Phase 10.4 — frame loop + view list on the mock (docs/phase-10-openxr/
// checklist.md 10.4). Pins: N-frame loop completes with the scripted clock,
// the view list is always [left, right] with per-OWN-eye recommendations
// (pose, fov tans, sizes, viewport scale), staged head moves land on the
// NEXT frame, and per-eye target sizes derive from runtime recommendations
// times the runtime viewport scale — never a window aspect (#6 law).
#include <ve/platform/xr_frame.h>
#include <ve/platform/xr_session.h>
#include <ve/platform/xr_view.h>
#include <ve/xr_mock/xr_mock.h>

#include <doctest/doctest.h>

#include <cstdint>

using doctest::Approx;

namespace {

using ve::platform::xr_view_kind;

ve::xr_mock::mock_eye_script loop_script() {
    using namespace ve::platform;
    ve::xr_mock::mock_eye_script s{};
    // Scripted ~100 Hz clock, round numbers so pins read as intent.
    s.first_display_time_ns = 1'000'000'000;
    s.frame_interval_ns = 10'000'000;
    // Asymmetric eyes: any shared-copy bug between left and right shows up.
    s.left.fov = xr_frustum_suggestion{-0.8f, 0.7f, -0.6f, 0.75f, 0.05f, 2000.0f};
    s.left.recommended_width = 1440;
    s.left.recommended_height = 1560;
    s.right.fov = xr_frustum_suggestion{-0.7f, 0.8f, -0.55f, 0.7f, 0.1f, 1500.0f};
    s.right.recommended_width = 1520;
    s.right.recommended_height = 1580;
    return s;
}

// Legal ladder walk so the session is where a real frame loop would run.
void climb_to_focused(ve::xr_mock::xr_mock_session& s) {
    using namespace ve::platform;
    REQUIRE(s.script_state(xr_session_state::synchronized).has_value());
    REQUIRE(s.script_state(xr_session_state::visible).has_value());
    REQUIRE(s.script_state(xr_session_state::focused).has_value());
}

} // namespace

TEST_CASE("xr_frame_loop_mock") {
    auto session = ve::xr_mock::create_mock_session(loop_script());
    climb_to_focused(*session);

    // One head move staged DURING frame 3 (before its end): end_frame
    // applies staged moves, so frames 1-3 show the old pose and 4-8 the new.
    ve::core::math::trsd moved{};
    moved.position = ve::core::math::dvec3{0.25, 0.1, -0.05};

    for (std::uint32_t i = 1; i <= 8; ++i) {
        auto frame = session->wait_frame();
        REQUIRE(frame.has_value());
        CHECK(frame->frame_id == i);
        CHECK(frame->predicted_display_time_ns == 1'000'000'000 + (i - 1) * 10'000'000);

        auto views = session->begin_frame(*frame);
        REQUIRE(views.has_value());
        REQUIRE(views->size() == 2);
        CHECK((*views)[0].kind == xr_view_kind::left_eye);
        CHECK((*views)[1].kind == xr_view_kind::right_eye);

        // Per-OWN-eye recommendations on every frame.
        CHECK((*views)[0].fov.l == Approx(-0.8f));
        CHECK((*views)[0].fov.r == Approx(0.7f));
        CHECK((*views)[0].fov.b == Approx(-0.6f));
        CHECK((*views)[0].fov.t == Approx(0.75f));
        CHECK((*views)[0].fov.near_z == Approx(0.05f));
        CHECK((*views)[0].fov.far_z == Approx(2000.0f));
        CHECK((*views)[1].fov.l == Approx(-0.7f));
        CHECK((*views)[1].fov.r == Approx(0.8f));
        CHECK((*views)[1].fov.b == Approx(-0.55f));
        CHECK((*views)[1].fov.t == Approx(0.7f));
        CHECK((*views)[1].fov.near_z == Approx(0.1f));
        CHECK((*views)[1].fov.far_z == Approx(1500.0f));
        CHECK((*views)[0].recommended_width == 1440);
        CHECK((*views)[0].recommended_height == 1560);
        CHECK((*views)[1].recommended_width == 1520);
        CHECK((*views)[1].recommended_height == 1580);
        CHECK((*views)[0].recommended_viewport_scale == Approx(1.0f));
        CHECK((*views)[1].recommended_viewport_scale == Approx(1.0f));

        // Head pose: old until frame 4, then the staged move.
        const bool moved_pose = i >= 4;
        for (auto& v : *views) {
            CHECK(v.head_rig_local.position.x == Approx(moved_pose ? 0.25 : 0.0));
            CHECK(v.head_rig_local.position.y == Approx(moved_pose ? 0.1 : 0.0));
            CHECK(v.head_rig_local.position.z == Approx(moved_pose ? -0.05 : 0.0));
        }

        if (i == 3) {
            // Staging mid-frame must not move THIS frame's views (already
            // built at begin_frame); it lands when end_frame applies it.
            session->script_head_move(moved);
        }
        REQUIRE(session->end_frame(*frame).has_value());
    }

    // The loop ended cleanly: no frame is open past the last end_frame.
    auto closed = session->end_frame(ve::platform::xr_frame_context{8, 1'070'000'000});
    REQUIRE_FALSE(closed.has_value());
    CHECK(closed.error().find("no open frame") != std::string::npos);
}

TEST_CASE("xr_frame_loop_mock viewport scale") {
    // Odd recommendations so half-up rounding is EXERCISED, not sidestepped.
    using namespace ve::platform;
    auto script = loop_script();
    script.left.recommended_width = 1450;
    script.left.recommended_height = 1565;
    script.right.recommended_width = 1523;
    script.right.recommended_height = 1581;
    auto session = ve::xr_mock::create_mock_session(script);
    climb_to_focused(*session);

    session->script_viewport_scale(0.75f);
    auto frame = session->wait_frame();
    REQUIRE(frame.has_value());
    auto views = session->begin_frame(*frame);
    REQUIRE(views.has_value());

    // Literal half-up results: 1450*.75=1087.5->1088, 1565*.75=1173.75->1174,
    // 1523*.75=1142.25->1142, 1581*.75=1185.75->1186.
    auto l = xr_target_size((*views)[0]);
    auto r = xr_target_size((*views)[1]);
    CHECK(l.width == 1088);
    CHECK(l.height == 1174);
    CHECK(r.width == 1142);
    CHECK(r.height == 1186);
    REQUIRE(session->end_frame(*frame).has_value());

    // Out-of-range script clamps at COPY: gfx never sees scale > 1 or < 0.
    session->script_viewport_scale(1.5f);
    frame = session->wait_frame();
    REQUIRE(frame.has_value());
    views = session->begin_frame(*frame);
    REQUIRE(views.has_value());
    CHECK((*views)[0].recommended_viewport_scale == Approx(1.0f));
    CHECK(xr_target_size((*views)[0]).width == 1450);
    CHECK(xr_target_size((*views)[1]).width == 1523);
    REQUIRE(session->end_frame(*frame).has_value());

    session->script_viewport_scale(-0.2f);
    frame = session->wait_frame();
    REQUIRE(frame.has_value());
    views = session->begin_frame(*frame);
    REQUIRE(views.has_value());
    CHECK((*views)[0].recommended_viewport_scale == Approx(0.0f));
    CHECK(xr_target_size((*views)[0]).width == 0);
    REQUIRE(session->end_frame(*frame).has_value());
}
