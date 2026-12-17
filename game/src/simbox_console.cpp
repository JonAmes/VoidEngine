// tools-simbox SB.2 — see header for the doctrine. Parsing is deliberately
// dumb (whitespace split, no quoting): scripts here are authored, not typed
// by strangers; every refusal is echoed with a reason and changes NOTHING.
#include "ve/game/simbox_console.h"

#include <charconv>
#include <cstdio>
#include <string>
#include <vector>

namespace ve::game {
namespace {

std::vector<std::string> split_ws(std::string_view line) {
    std::vector<std::string> out;
    std::size_t i = 0;
    while (i < line.size()) {
        while (i < line.size() &&
               (line[i] == ' ' || line[i] == '\t' || line[i] == '\r'))
            ++i;
        const std::size_t start = i;
        while (i < line.size() && line[i] != ' ' && line[i] != '\t' &&
               line[i] != '\r')
            ++i;
        if (i > start) out.emplace_back(line.substr(start, i - start));
    }
    return out;
}

// %.5f: the pump-per-tick quantum is exactly 0.03125, so 5 decimals render
// every reachable pin exactly and the dashboard stays byte-stable.
std::string fmt5(double v) {
    char buf[64];
    std::snprintf(buf, sizeof buf, "%.5f", v);
    return buf;
}

std::string tags_line(const std::vector<std::string>& t) {
    if (t.empty()) return "-";
    std::string s;
    for (std::size_t i = 0; i < t.size(); ++i) {
        if (i) s += ',';
        s += t[i];
    }
    return s;
}

}  // namespace

simbox_console::simbox_console(ship_systems_rig& rig) : m_rig(rig) {
    // Rig reserves 0xD000.. (pump); WiringReach 0xE000..; PowerPool
    // 0xF000... The console's reactor source sits just below all three.
    m_reactor_source = 0xC000'0000'0000'0000ull;
    if (!rig.mods().add_source(m_reactor_source)) m_reactor_source = 0;
}

simbox_console::result simbox_console::exec_line(std::string_view line) {
    const auto tok = split_ws(line);
    if (tok.empty()) return {};
    const std::string& cmd = tok[0];

    if (cmd == "quit") return {"", true};
    if (cmd == "show") return {show(), false};
    if (cmd == "hash") {
        char buf[32];
        std::snprintf(buf, sizeof buf, "%016llx",
                      static_cast<unsigned long long>(m_rig.state_hash()));
        return {buf, false};
    }
    if (cmd == "step") {
        if (tok.size() != 2) return {"refused: step <n>", false};
        std::uint64_t n = 0;
        const auto [p, ec] =
            std::from_chars(tok[1].data(), tok[1].data() + tok[1].size(), n);
        if (ec != std::errc{} || p != tok[1].data() + tok[1].size() ||
            n == 0 || n > 1'000'000)
            return {"refused: step <n> (1..1000000)", false};
        for (std::uint64_t i = 0; i < n; ++i) m_rig.tick();
        return {"stepped " + std::to_string(n) + " -> tick " +
                    std::to_string(m_rig.tick_no()),
                false};
    }
    if (cmd == "breach") {
        if (tok.size() != 2) return {"refused: breach <section>", false};
        const auto br = m_rig.breach(tok[1], 2.0);  // authored SB rate
        if (!br.vented)
            return {"refused: breach '" + tok[1] + "' (unknown section?)",
                    false};
        std::string s = "breach '" + tok[1] + "' severed";
        for (const auto& w : br.severed) s += ' ' + w;
        return {s, false};
    }
    if (cmd == "patch") {
        if (tok.size() != 2) return {"refused: patch <section>", false};
        return {m_rig.patch(tok[1]) ? "patched " + tok[1]
                                    : "refused: no breach in '" + tok[1] + "'",
                false};
    }
    if (cmd == "cut") {
        if (tok.size() != 2) return {"refused: cut <wire>", false};
        return {m_rig.cut_wire(tok[1]) ? "cut " + tok[1]
                                       : "refused: cut '" + tok[1] + "'",
                false};
    }
    if (cmd == "spare") {
        if (tok.size() != 3) return {"refused: spare <id> <type_tag>", false};
        const auto r = m_rig.add_spare(tok[1], tok[2]);
        return {r ? "spare " + tok[1] : "refused: spare " + tok[1], false};
    }
    if (cmd == "repair") {
        if (tok.size() != 3) return {"refused: repair <wire> <spare>", false};
        const auto r = m_rig.repair_wire(tok[1], tok[2]);
        if (r) return {"repaired " + tok[1], false};
        const char* why = "unknown reason";
        switch (r.error()) {
        case sim::wire_repair_error::no_facet:
            why = "no facet names the wire";
            break;
        case sim::wire_repair_error::unknown_wire:
            why = "wire not severed";
            break;
        case sim::wire_repair_error::unknown_spare:
            why = "spare not in cargo";
            break;
        }
        return {"refused: repair " + tok[1] + " (" + why + ")", false};
    }
    if (cmd == "door") {
        if (tok.size() != 3 || (tok[2] != "open" && tok[2] != "close"))
            return {"refused: door <instance> open|close", false};
        return {m_rig.set_door(tok[1], tok[2] == "open")
                    ? "door " + tok[1] + ' ' + tok[2]
                    : "refused: door '" + tok[1] + "'",
                false};
    }
    if (cmd == "reactor") {
        if (tok.size() != 2 || m_reactor_source == 0)
            return {"refused: reactor <deltaW>", false};
        float d = 0.0f;
        const auto [p, ec] =
            std::from_chars(tok[1].data(), tok[1].data() + tok[1].size(), d);
        if (ec != std::errc{} || p != tok[1].data() + tok[1].size())
            return {"refused: reactor <deltaW>", false};
        m_reactor_delta += d;
        if (m_reactor_delta == 0.0f) {
            // Full restore: a zero flat_add is not a legal modifier (the
            // stack rejects it), and leaving the old one in place would
            // silently keep the damaged supply. Drop the source ENTIRELY:
            // remove_source unregisters it (modifiers.h:90 "drops its
            // modifiers with it") - the next non-zero delta re-adds it
            // below. (SB.11: the OFF->ON->again-damage cycle was silently
            // losing the modifier because this path used to assume the id
            // stayed registered.)
            m_rig.mods().remove_source(m_reactor_source);
            return {"reactor delta 0.00000 -> supply " +
                        fmt5(m_rig.derived(m_rig.setup().supply_attr)
                                 .value_or(0.0f)),
                    false};
        }
        // Re-arm after a full restore (remove_source unregistered us) and
        // swap out our previous modifier: the stack's exclusive policy
        // REJECTS a colliding identity (core/src/modifiers.cpp:78) and
        // pre-fix the console ignored that, so the 2nd+ non-restore
        // adjustment silently did nothing (SB.11, web-seat slider law
        // bug). Remove-then-add keeps a single source slot: id order is
        // deterministic (single console source, ordered containers).
        if (m_rig.mods().has_source(m_reactor_source))
            m_rig.mods().remove_source(m_reactor_source);
        m_rig.mods().add_source(m_reactor_source);
        ve::core::modifier_desc md{};
        md.target_attr = m_rig.setup().supply_attr;
        md.stack_id = "simbox.reactor";
        md.op = ve::core::mod_op::flat_add;
        md.value = m_reactor_delta;
        md.policy = ve::core::stack_policy::exclusive;
        const auto res = m_rig.mods().add_modifier(m_reactor_source, md);
        if (res != ve::core::mod_add_result::added &&
            res != ve::core::mod_add_result::replaced &&
            res != ve::core::mod_add_result::refreshed) {
            // Stack refused (never seen with exclusive policy, but the
            // echo must never claim a delta the stack does not carry).
            m_reactor_delta -= d;
            return {"refused: reactor stack rejected the delta", false};
        }
        return {"reactor delta " + fmt5(m_reactor_delta) + " -> supply " +
                    fmt5(m_rig.derived(m_rig.setup().supply_attr)
                             .value_or(0.0f)),
                false};
    }
    return {"unknown command: " + cmd, false};
}

std::string simbox_console::exec_script(std::string_view script) {
    std::string out;
    std::size_t i = 0;
    while (i <= script.size()) {
        const std::size_t nl = script.find('\n', i);
        const std::size_t end = nl == std::string_view::npos ? script.size()
                                                             : nl - i;
        auto r = exec_line(script.substr(i, end));
        out += r.out;
        // show() already ends its block with a newline; single-separator law.
        if (!r.out.empty() && r.out.back() != '\n') out += '\n';
        if (r.quit) break;
        if (nl == std::string_view::npos) break;
        i = nl + 1;
    }
    return out;
}

std::string simbox_console::show() const {
    std::string s = "tick " + std::to_string(m_rig.tick_no()) + '\n';
    for (const auto& sec : m_rig.setup().sections) {
        s += "air " + sec.section_id + '=' +
             fmt5(m_rig.air(sec.section_id).value_or(0.0)) +
             " tags=" + tags_line(m_rig.air_tags(sec.section_id)) + '\n';
    }
    s += "power supply=" + fmt5(m_rig.pool_supply()) +
         " draw=" + fmt5(m_rig.pool_draw()) + '\n';
    // System order = the rig's own: extra (attr-only) systems first, then
    // pool-managed roles in authored table order (the pool's tie order).
    for (const auto& sys : m_rig.setup().extra_systems)
        s += std::string("sys ") + sys.id +
             (m_rig.pool_lit(sys.id) ? " lit\n" : " dark\n");
    for (const auto& role : m_rig.setup().roles)
        if (role.pool_managed)
            s += "sys " + role.instance_id +
                 (m_rig.pool_lit(role.instance_id) ? " lit\n" : " dark\n");
    return s;
}

}  // namespace ve::game
