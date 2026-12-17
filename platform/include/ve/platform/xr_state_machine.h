#pragma once

#include <ve/platform/xr_session.h>

namespace ve::platform {

// Session lifecycle legality (10.3). Derived from OpenXR's XrSessionState
// ladder semantics: the session climbs one rung at a time
// (idle->ready->synchronized->visible->focused); focus/visibility can be
// lost and regained, which only ever steps DOWN one rung; and a session can
// be torn down from any live state (the runtime may jump to EXITING on
// session loss, so every non-terminal state must tolerate ->exiting).
// 'exiting' is terminal — nothing recovers a dead session; recovery means a
// new session. Everything else (skips, sideways jumps, revival) is illegal:
// silently accepting those hides driver bugs behind "eventually consistent"
// state, which determinism (AGENTS #5) cannot debug.
constexpr bool xr_transition_legal(xr_session_state from, xr_session_state to) {
    if (to == xr_session_state::exiting) {
        // Exit path reachable from every live state.
        return from != xr_session_state::exiting;
    }
    switch (from) {
        case xr_session_state::idle:          return to == xr_session_state::ready;
        case xr_session_state::ready:         return to == xr_session_state::synchronized;
        case xr_session_state::synchronized:  return to == xr_session_state::visible
                                                 || to == xr_session_state::ready;
        case xr_session_state::visible:       return to == xr_session_state::focused
                                                 || to == xr_session_state::synchronized;
        case xr_session_state::focused:       return to == xr_session_state::visible;
        case xr_session_state::exiting:       return false;  // terminal
    }
    return false;  // out-of-range enum: nothing is legal from it
}

// For error strings; keeps rejection messages readable ("ready", not "1").
constexpr const char* xr_state_name(xr_session_state state) {
    switch (state) {
        case xr_session_state::idle:          return "idle";
        case xr_session_state::ready:         return "ready";
        case xr_session_state::synchronized:  return "synchronized";
        case xr_session_state::visible:       return "visible";
        case xr_session_state::focused:       return "focused";
        case xr_session_state::exiting:       return "exiting";
    }
    return "unknown";
}

} // namespace ve::platform
