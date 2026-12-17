// Phase 10.3 — session state machine (docs/phase-10-openxr/checklist.md 10.3).
// The full legal walk (ready->synchronized->visible->focused), the down
// oscillations (focus/visibility loss), direct teardown from any live state,
// and forced ILLEGAL transitions: every skip, jump, and revival must come
// back as an error VALUE and change nothing — state unmoved, no event queued,
// log unchanged. Rules live in platform/include/ve/platform/xr_state_machine.h.
#include <ve/platform/xr_frame.h>
#include <ve/platform/xr_session.h>
#include <ve/platform/xr_state_machine.h>
#include <ve/platform/xr_view.h>
#include <ve/xr_mock/xr_mock.h>

#include <doctest/doctest.h>

#include <expected>
#include <string>

namespace {

using ve::platform::xr_event;
using ve::platform::xr_event_kind;
using ve::platform::xr_session_state;

// create() emitted idle->ready and it sits pending: pin it and drain it so
// every later step/poll sees exactly its own event.
void drain_open(ve::xr_mock::xr_mock_session& s) {
    CHECK(s.state() == xr_session_state::ready);
    const auto events = s.poll_events();
    REQUIRE(events.size() == 1);
    CHECK(events[0].kind == xr_event_kind::session_state_changed);
    CHECK(events[0].state == xr_session_state::ready);
    CHECK(s.event_log().size() == 1);
}

// One scripted step: legal by construction, asserted, event drained and
// pinned. Log length is the running record — a step that queued nothing, or
// queued twice, breaks the count immediately.
void step(ve::xr_mock::xr_mock_session& s, xr_session_state to,
          std::size_t expected_log_len) {
    REQUIRE(s.script_state(to).has_value());
    CHECK(s.state() == to);
    const auto events = s.poll_events();
    REQUIRE(events.size() == 1);
    CHECK(events[0].kind == xr_event_kind::session_state_changed);
    CHECK(events[0].state == to);
    CHECK(s.event_log().size() == expected_log_len);
}

// A rejected step: error value names the transition, and NOTHING moved —
// the half-applied transition is the failure mode this pins out.
void reject(ve::xr_mock::xr_mock_session& s, xr_session_state from,
            xr_session_state to, std::size_t expected_log_len) {
    const auto res = s.script_state(to);
    REQUIRE_FALSE(res.has_value());
    CHECK(res.error().find("illegal transition") != std::string::npos);
    CHECK(res.error().find(xr_state_name(from)) != std::string::npos);
    CHECK(res.error().find(xr_state_name(to)) != std::string::npos);
    CHECK(s.state() == from);
    CHECK(s.poll_events().empty());
    CHECK(s.event_log().size() == expected_log_len);
}

} // namespace

TEST_CASE("xr_session_states") {
    auto session = ve::xr_mock::create_mock_session();

    // create() itself is the idle->ready rung: event #1 is already queued.
    drain_open(*session);

    step(*session, xr_session_state::synchronized, 2);
    step(*session, xr_session_state::visible, 3);
    step(*session, xr_session_state::focused, 4);

    // The log is the full ordered record even though polls drained it.
    const auto& log = session->event_log();
    CHECK(log[1].state == xr_session_state::synchronized);
    CHECK(log[2].state == xr_session_state::visible);
    CHECK(log[3].state == xr_session_state::focused);
}

TEST_CASE("xr_session_states down-oscillation and exit path") {
    auto session = ve::xr_mock::create_mock_session();
    drain_open(*session);

    step(*session, xr_session_state::synchronized, 2);
    step(*session, xr_session_state::visible, 3);
    step(*session, xr_session_state::focused, 4);
    // Focus lost, regained, visibility lost, stop, exit — one rung at a time.
    step(*session, xr_session_state::visible, 5);
    step(*session, xr_session_state::focused, 6);
    step(*session, xr_session_state::visible, 7);
    step(*session, xr_session_state::synchronized, 8);
    step(*session, xr_session_state::ready, 9);
    step(*session, xr_session_state::exiting, 10);
}

TEST_CASE("xr_session_states illegal transitions are error values") {
    auto session = ve::xr_mock::create_mock_session();
    drain_open(*session);

    reject(*session, xr_session_state::ready, xr_session_state::focused, 1);
    reject(*session, xr_session_state::ready, xr_session_state::visible, 1);
    reject(*session, xr_session_state::ready, xr_session_state::idle, 1);
    reject(*session, xr_session_state::ready, xr_session_state::ready, 1);

    step(*session, xr_session_state::synchronized, 2);
    step(*session, xr_session_state::visible, 3);
    step(*session, xr_session_state::focused, 4);

    // Two-rung jump down, and a jump back up the ladder, both rejected.
    reject(*session, xr_session_state::focused, xr_session_state::ready, 4);
    reject(*session, xr_session_state::focused, xr_session_state::synchronized, 4);
}

TEST_CASE("xr_session_states exiting is reachable and terminal") {
    auto session = ve::xr_mock::create_mock_session();
    drain_open(*session);

    step(*session, xr_session_state::synchronized, 2);
    // Direct teardown from mid-ladder (the runtime-exit path).
    step(*session, xr_session_state::exiting, 3);

    // Terminal: nothing leaves exiting, no matter the target.
    reject(*session, xr_session_state::exiting, xr_session_state::ready, 3);
    reject(*session, xr_session_state::exiting, xr_session_state::focused, 3);
    reject(*session, xr_session_state::exiting, xr_session_state::exiting, 3);
}
