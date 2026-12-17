// Phase 10.2 — the Tier-3 XR mock pinned (docs/phase-10-openxr/checklist.md 10.2).
// The mock is what EVERY later XR test (10.3 state machine, 10.4 frame loop,
// 10.5 XR presenter) runs on, so its own behaviour is pinned here: lifecycle
// events in emission order, the scripted frame clock, per-view recommendations
// copied per EYE, staged head-pose moves landing on the NEXT frame, and the
// swapchain-like acquire/release rotation with value-shaped timeouts.
#include <ve/xr_mock/xr_mock.h>
#include <ve/platform/xr_frame.h>
#include <ve/platform/xr_session.h>
#include <ve/platform/xr_view.h>

#include <doctest/doctest.h>

#include <cstdint>
#include <string>
#include <vector>

using doctest::Approx;

namespace {

ve::xr_mock::mock_eye_script scripted_session_script() {
    using namespace ve::platform;
    ve::xr_mock::mock_eye_script s{};
    // Scripted ~90 Hz clock with round numbers so pins read as intent.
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

} // namespace

TEST_CASE("xr_mock_session_lifecycle: create→destroy, ordered event log") {
    auto session = ve::xr_mock::create_mock_session();

    // create() lands in 'ready' with the idle->ready event already queued.
    CHECK(session->state() == ve::platform::xr_session_state::ready);
    auto events = session->poll_events();
    REQUIRE(events.size() == 1);
    CHECK(events[0].kind == ve::platform::xr_event_kind::session_state_changed);
    CHECK(events[0].state == ve::platform::xr_session_state::ready);
    CHECK(session->event_log().size() == 1);

    // Scripted legal ladder steps: state readable immediately, events
    // drained once, in emission order.
    REQUIRE(session->script_state(ve::platform::xr_session_state::synchronized).has_value());
    REQUIRE(session->script_state(ve::platform::xr_session_state::visible).has_value());
    REQUIRE(session->script_state(ve::platform::xr_session_state::focused).has_value());
    CHECK(session->state() == ve::platform::xr_session_state::focused);
    events = session->poll_events();
    REQUIRE(events.size() == 3);
    CHECK(events[0].state == ve::platform::xr_session_state::synchronized);
    CHECK(events[1].state == ve::platform::xr_session_state::visible);
    CHECK(events[2].state == ve::platform::xr_session_state::focused);

    // Drained means drained: a second poll is empty, the log keeps the record.
    CHECK(session->poll_events().empty());
    REQUIRE(session->event_log().size() == 4);
    CHECK(session->event_log()[0].state == ve::platform::xr_session_state::ready);
    CHECK(session->event_log()[1].state == ve::platform::xr_session_state::synchronized);
    CHECK(session->event_log()[2].state == ve::platform::xr_session_state::visible);
    CHECK(session->event_log()[3].state == ve::platform::xr_session_state::focused);
}

TEST_CASE("xr_mock_session frame clock: ids, scripted times, open-frame discipline") {
    auto session = ve::xr_mock::create_mock_session(scripted_session_script());

    auto f1 = session->wait_frame();
    REQUIRE(f1.has_value());
    CHECK(f1->frame_id == 1);
    CHECK(f1->predicted_display_time_ns == 1'000'000'000);  // scripted, never wall clock

    // A frame open is a frame owned: wait_frame before end_frame fails loud.
    auto f2 = session->wait_frame();
    REQUIRE_FALSE(f2.has_value());
    CHECK(f2.error().find("still open") != std::string::npos);

    auto begin = session->begin_frame(*f1);
    REQUIRE(begin.has_value());
    auto end = session->end_frame(*f1);
    REQUIRE(end.has_value());

    // Closing twice is a caller error: the second end sees no open frame.
    auto close_again = session->end_frame(*f1);
    REQUIRE_FALSE(close_again.has_value());
    CHECK(close_again.error().find("no open frame") != std::string::npos);
    // Opening without wait_frame says the same thing.
    auto begin_noframe = session->begin_frame(*f1);
    REQUIRE_FALSE(begin_noframe.has_value());
    CHECK(begin_noframe.error().find("no open frame") != std::string::npos);

    // Second frame rides the scripted interval.
    f2 = session->wait_frame();
    REQUIRE(f2.has_value());
    CHECK(f2->frame_id == 2);
    CHECK(f2->predicted_display_time_ns == 1'010'000'000);

    // While frame 2 is open, a stale frame 1 context is a mismatch — a
    // rejected begin leaves the real frame open, unharmed.
    auto begin_stale = session->begin_frame(*f1);
    REQUIRE_FALSE(begin_stale.has_value());
    CHECK(begin_stale.error().find("mismatch") != std::string::npos);

    auto close2 = session->end_frame(*f2);
    REQUIRE(close2.has_value());
}

TEST_CASE("xr_mock_session views: per-eye recommendations, ordered left-first") {
    auto session = ve::xr_mock::create_mock_session(scripted_session_script());
    auto f = session->wait_frame();
    REQUIRE(f.has_value());
    auto views = session->begin_frame(*f);
    REQUIRE(views.has_value());
    REQUIRE(views->size() == 2);

    // Ordered-list semantics: index 0 is the left eye (camera_rig convention).
    CHECK((*views)[0].kind == ve::platform::xr_view_kind::left_eye);
    CHECK((*views)[1].kind == ve::platform::xr_view_kind::right_eye);

    // Each view carries ITS OWN eye's fov + recommended size (#6 law: tans
    // and sizes, never an aspect).
    CHECK((*views)[0].fov.l == Approx(-0.8f));
    CHECK((*views)[0].fov.r == Approx(0.7f));
    CHECK((*views)[0].fov.b == Approx(-0.6f));
    CHECK((*views)[0].fov.t == Approx(0.75f));
    CHECK((*views)[0].fov.near_z == Approx(0.05f));
    CHECK((*views)[0].recommended_width == 1440);
    CHECK((*views)[0].recommended_height == 1560);
    CHECK((*views)[1].fov.l == Approx(-0.7f));
    CHECK((*views)[1].fov.t == Approx(0.7f));
    CHECK((*views)[1].fov.far_z == Approx(1500.0f));
    CHECK((*views)[1].recommended_width == 1520);
    CHECK((*views)[1].recommended_height == 1580);
}

TEST_CASE("xr_mock_session head pose: staged moves land on the NEXT frame") {
    auto session = ve::xr_mock::create_mock_session();

    auto f1 = session->wait_frame();
    REQUIRE(f1.has_value());
    auto v1 = session->begin_frame(*f1);
    REQUIRE(v1.has_value());
    CHECK((*v1)[0].head_rig_local.position.x == Approx(0.0));

    // Staged mid-frame: this frame's served pose must not move under the caller.
    ve::core::math::trsd move{};
    move.position = ve::core::math::dvec3{0.5, 0.0, 0.0};
    session->script_head_move(move);
    REQUIRE(session->begin_frame(*f1).has_value());  // still same frame's pose

    auto end = session->end_frame(*f1);
    REQUIRE(end.has_value());

    auto f2 = session->wait_frame();
    REQUIRE(f2.has_value());
    auto v2 = session->begin_frame(*f2);
    REQUIRE(v2.has_value());
    CHECK((*v2)[0].head_rig_local.position.x == Approx(0.5));
    CHECK((*v2)[1].head_rig_local.position.x == Approx(0.5));
}

TEST_CASE("xr_mock_session image protocol: synthetic handles, rotation, timeouts") {
    auto session = ve::xr_mock::create_mock_session(scripted_session_script());
    auto f = session->wait_frame();
    REQUIRE(f.has_value());

    // Zero size is a configuration error, not a zero-sized swapchain.
    auto bad = session->create_image_protocol(
        ve::platform::xr_view_kind::left_eye, 0, 1560, VK_FORMAT_B8G8R8A8_SRGB);
    REQUIRE_FALSE(bad.has_value());
    CHECK(bad.error().find("zero size") != std::string::npos);

    auto proto = session->create_image_protocol(
        ve::platform::xr_view_kind::left_eye, 1440, 1560, VK_FORMAT_B8G8R8A8_SRGB);
    REQUIRE(proto.has_value());
    CHECK((*proto)->image_count() == 3);

    // Synthetic handles encode (eye, slot): 10.5's per-eye capture test can
    // read provenance off the VkImage alone.
    const auto h0 = reinterpret_cast<std::uint64_t>((*proto)->slot(0).image);
    const auto h2 = reinterpret_cast<std::uint64_t>((*proto)->slot(2).image);
    CHECK(h0 == 0x4000'0000'0000'0001ULL);
    CHECK(h2 == 0x4000'0000'0000'0003ULL);
    CHECK((*proto)->slot(1).width == 1440);
    CHECK((*proto)->slot(1).height == 1560);
    CHECK((*proto)->slot(1).format == VK_FORMAT_B8G8R8A8_SRGB);

    // Right-eye handles differ from left-eye handles by the eye bit.
    auto rproto = session->create_image_protocol(
        ve::platform::xr_view_kind::right_eye, 1520, 1580, VK_FORMAT_B8G8R8A8_SRGB);
    REQUIRE(rproto.has_value());
    CHECK(reinterpret_cast<std::uint64_t>((*rproto)->slot(0).image) != h0);

    // Fresh protocol: nothing acquired, wait_ready fails as a VALUE.
    auto not_ready = (*rproto)->wait_ready(0);
    REQUIRE_FALSE(not_ready.has_value());
    CHECK(not_ready.error().find("no slot acquired") != std::string::npos);

    // Release discipline: only acquired slots can be released.
    auto acq = (*proto)->acquire(1'000'000);
    REQUIRE(acq.has_value());
    CHECK(*acq == 0);
    auto ready = (*proto)->wait_ready(1'000'000);
    REQUIRE(ready.has_value());
    auto rel_bad = (*proto)->release(1);
    REQUIRE_FALSE(rel_bad.has_value());
    CHECK(rel_bad.error().find("not acquired") != std::string::npos);
    auto rel = (*proto)->release(0);
    REQUIRE(rel.has_value());

    // Presented log: slot + the frame it was presented on (frame 1 is open).
    REQUIRE(session->presented().size() == 1);
    CHECK(session->presented()[0].slot == 0);
    CHECK(session->presented()[0].frame_id == 1);

    // Rotation is round-robin, not first-free: a released slot is NOT
    // re-handed before the rest of the ring has had its turn.
    acq = (*proto)->acquire(1'000'000);
    REQUIRE(acq.has_value());
    CHECK(*acq == 1);
    REQUIRE((*proto)->release(1).has_value());
    acq = (*proto)->acquire(1'000'000);
    REQUIRE(acq.has_value());
    CHECK(*acq == 2);
    REQUIRE((*proto)->release(2).has_value());

    // Fill the ring: three consecutive acquires, then the fourth times out —
    // as an expected-error value (timeouts are never exceptions).
    REQUIRE((*proto)->acquire(1).has_value());
    REQUIRE((*proto)->acquire(1).has_value());
    REQUIRE((*proto)->acquire(1).has_value());
    auto timeout = (*proto)->acquire(1);
    REQUIRE_FALSE(timeout.has_value());
    CHECK(timeout.error().find("timeout") != std::string::npos);
}
