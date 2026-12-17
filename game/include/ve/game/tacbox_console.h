#pragma once
// tacbox_console — line-per-command script console over a ship_tactics_rig.
// Sidecar tools-tacbox TB.2 (mirrors simbox_console SB.2 exactly): the
// console reads NOTHING outside the injected rig — no file IO, no cooklet,
// no clock, no extra state of its own. It mutates the rig by design; what
// is PURE is the transcript: same rig baseline + same script => identical
// output bytes and identical resulting rig state (the TB.3 replay self-
// check and the byte-identical double-run pins ride this).
//
// Command set (one per line; unknown tokens refuse with a reason, state
// unchanged — rig-side refusals already carry their own reasons):
//   man <A|B>            seat the authored gunner (dev from the checklist's
//                        "man <ship> <seat>": the rig has exactly one
//                        human-gate seat per side, so the seat token adds
//                        nothing and is dropped)
//   unman <A|B>          stand the gunner
//   assist <A|B> on|off  targeting-assist gate (rising edge restarts lock)
//   weapons <A|B> on|off fire-order gate (dev from "fire <ship> <gun>|hold":
//                        the rig's order is side-level; per-gun orders would
//                        be a new state kind)
//   step <n>             advance n fixed sim ticks (1..100000)
//   show                 plain-text dashboard (authored order A then B)
//   hash                 state_hash of the live duel bit-stream (hex)
//   quit                 ends the session

#include <cstdint>
#include <string>
#include <string_view>

#include "ve/game/ship_tactics_rig.h"

namespace ve::game {

class tacbox_console {
public:
    struct result {
        std::string out;  // what to print ("" = silence)
        bool quit = false;
    };

    // The console mutates the rig; it does not own it.
    explicit tacbox_console(ship_tactics_rig& rig);

    // Execute one line (trailing CR tolerated). Refusals print a reason and
    // leave sim state untouched; state-changing verbs echo what happened.
    result exec_line(std::string_view line);

    // Run a whole script (one command per line). Parse refusals echo and
    // continue; only quit or end-of-script stops. Returns concatenated out.
    std::string exec_script(std::string_view script);

    // The `show` dashboard. Deterministic: authored order (A then B), guns
    // in mount order; floats render with %.5f like the simbox console.
    std::string show() const;

private:
    static std::expected<bool, std::string> side_of(std::string_view tok);
    ship_tactics_rig& m_rig;
};

}  // namespace ve::game
