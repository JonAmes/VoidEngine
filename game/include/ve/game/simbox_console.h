#pragma once
// simbox_console — line-per-command script console over a ship_systems_rig.
// Sidecar tools-simbox SB.2: this is where the systems GAMEPLAY LOOPS become
// pokable, not just asserted. Doctrine (panel precedent #16): the console
// reads NOTHING outside the injected rig — no file IO, no cooklet, no clock,
// no extra state of its own. It mutates the rig by design (that is the whole
// point of the verbs); what is PURE is the transcript: given the same rig
// baseline + the same script, the output bytes and the resulting rig state
// are identical, which is what makes SB.3's replay-hash self-check and the
// byte-identical double-run pins possible. (QA seat flagged the earlier
// "pure function of the rig" phrasing as ambiguous — this is the precise
// claim.)
//
// Command set (one per line; unknown tokens refuse with a reason, state
// unchanged — rig-side refusals already carry their own reasons):
//   breach <section>        open a breach at the authored rate 2.0/s
//   patch <section>         patch the breach in that section
//   cut <wire>              sever one wire
//   repair <wire> <spare>   splice from a cargo spare (facet auto-resolve)
//   spare <id> <tag>        add a spare to the manifest
//   door <n> open|close     flip door n (mount index + 1, rail convention)
//   reactor <deltaW>        flat_add modifier on power.supply (exclusive)
//   step <n>                advance n fixed sim ticks
//   show                    plain-text dashboard (all state, authored order)
//   hash                    stats_state_hash of the live pipeline
//   quit                    ends the session

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "ve/game/ship_systems_rig.h"

namespace ve::game {

class simbox_console {
public:
    struct result {
        std::string out;  // what to print ("" = silence)
        bool quit = false;
    };

    // The console mutates the rig; it does not own it.
    explicit simbox_console(ship_systems_rig& rig);

    // Execute one line (trailing CR tolerated). Refusals print a reason and
    // leave sim state untouched; step/breach/etc echo what happened.
    result exec_line(std::string_view line);

    // Run a whole script (one command per line). Stops at quit or on a
    // parse-level refusal? NO — parse refusals echo and continue; only
    // quit or end-of-script stops. Returns the concatenated outputs.
    std::string exec_script(std::string_view script);

    // The `show` dashboard. Deterministic: every list renders in the rig's
    // authored/registration order; floats render with %.5f (0.03125/tick
    // pump math needs 5 decimals and never needs more).
    std::string show() const;

private:
    ship_systems_rig& m_rig;
    std::uint64_t m_reactor_source;
    float m_reactor_delta = 0.0f;  // cumulative flat_add on power.supply
};

}  // namespace ve::game
