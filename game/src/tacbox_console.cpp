// tools-tacbox TB.2 — see header for the doctrine (identical to SB.2:
// dumb whitespace parsing, every refusal echoed with a reason, NOTHING
// changes on a refusal).
#include "ve/game/tacbox_console.h"

#include <charconv>
#include <cstdio>
#include <string>
#include <vector>

#include "ve/game/ai_pilot.h"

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

// %.5f, same byte-stability rule as the simbox console (fixed-tick math
// quanta are binary fractions; 5 decimals render every pin exactly).
std::string fmt5(double v) {
    char buf[64];
    std::snprintf(buf, sizeof buf, "%.5f", v);
    return buf;
}

std::string yn(bool b) { return b ? "on" : "off"; }

}  // namespace

tacbox_console::tacbox_console(ship_tactics_rig& rig) : m_rig(rig) {}

std::expected<bool, std::string> tacbox_console::side_of(std::string_view tok) {
    if (tok == "A") return true;
    if (tok == "B") return false;
    return std::unexpected("refused: side must be A or B");
}

tacbox_console::result tacbox_console::exec_line(std::string_view line) {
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
            n == 0 || n > 100'000)
            return {"refused: step <n> (1..100000)", false};
        for (std::uint64_t i = 0; i < n; ++i) m_rig.tick();
        return {"stepped " + std::to_string(n) + " -> tick " +
                    std::to_string(m_rig.tick_no()),
                false};
    }
    if (cmd == "man" || cmd == "unman") {
        if (tok.size() != 2) return {"refused: " + cmd + " <A|B>", false};
        const auto side = side_of(tok[1]);
        if (!side) return {side.error(), false};
        if (cmd == "man") {
            const auto out = m_rig.man_gunner(*side);
            switch (out) {
            case ship_tactics_rig::man_out::ok:
                return {"man " + tok[1], false};
            case ship_tactics_rig::man_out::already_manned:
                return {"refused: man " + tok[1] + " (seat already manned)",
                        false};
            case ship_tactics_rig::man_out::ko_locked:
                return {"refused: man " + tok[1] +
                            " (gunner KO'd: no medbay law in the sandbox)",
                        false};
            }
            return {"refused: man " + tok[1], false};
        }
        const bool was = [this, a = *side] {
            const auto v = m_rig.snap();
            return (a ? v.a : v.b).gunner_manned;
        }();
        m_rig.deman_gunner(*side);
        return {was ? "unman " + tok[1]
                    : "refused: unman " + tok[1] + " (seat already empty)",
                false};
    }
    if (cmd == "assist") {
        if (tok.size() != 3) return {"refused: assist <A|B> on|off", false};
        const auto side = side_of(tok[1]);
        if (!side) return {side.error(), false};
        if (tok[2] != "on" && tok[2] != "off")
            return {"refused: assist <A|B> on|off", false};
        m_rig.set_assist(*side, tok[2] == "on");
        return {"assist " + tok[1] + " " + tok[2], false};
    }
    if (cmd == "weapons") {
        if (tok.size() != 3) return {"refused: weapons <A|B> on|off", false};
        const auto side = side_of(tok[1]);
        if (!side) return {side.error(), false};
        if (tok[2] != "on" && tok[2] != "off")
            return {"refused: weapons <A|B> on|off", false};
        m_rig.set_fire(*side, tok[2] == "on");
        return {"weapons " + tok[1] + " " + tok[2], false};
    }
    return {"unknown command: " + cmd, false};
}

std::string tacbox_console::show() const {
    const auto v = m_rig.snap();
    std::string s = "tick " + std::to_string(v.tick_no) + "\n";
    s += "slant " + fmt5(v.slant) + " closure " + fmt5(v.closure) + "\n";
    s += "proj A " + std::to_string(v.proj_a) + " B " +
         std::to_string(v.proj_b) + "\n";
    // TB.9.4: one line per side's in-flight rounds, range-to-target each
    // (fmt5 = the same byte-stable float contract as every other field).
    // "-" = none in flight, so the dashboard block stays a FIXED 11 lines.
    const auto prj = [](const char* id, const std::vector<double>& rs) {
        std::string l = std::string("projs ") + id;
        if (rs.empty()) l += " -";
        for (double r : rs) l += " " + fmt5(r);
        return l + "\n";
    };
    s += prj("A", v.proj_a_r);
    s += prj("B", v.proj_b_r);
    auto side = [&](const ship_tactics_rig::side_view& sv) {
        std::string g = sv.id;
        g += std::string(" fsm=") + ai_state_name(static_cast<ai_state>(sv.fsm));
        g += std::string(" lock=") + (sv.lock_ready ? "lit" : "dark");
        g += std::string(" weapons=") + yn(sv.fire_order);
        g += std::string(" assist=") + yn(sv.assist);
        g += " shield=" + fmt5(sv.shield) + "/" + fmt5(sv.shield_cap);
        g += " hull=" + fmt5(sv.hull) + "/" + fmt5(sv.hull_max);
        g += std::string(" gunner=") +
             (sv.gunner_ko ? "ko" : (sv.gunner_manned ? "manned" : "empty"));
        s += g + "\n";
        for (const auto& gun : sv.guns) {
            s += "  gun " + gun.name + " " + (gun.manned ? "manned" : "empty") +
                 " shots=" + std::to_string(gun.shots) +
                 " heat=" + fmt5(gun.heat) + "/" + fmt5(gun.heat_limit) +
                 (gun.overheated ? " OVERHEAT" : "") + "\n";
        }
    };
    side(v.a);
    side(v.b);
    return s;
}

std::string tacbox_console::exec_script(std::string_view script) {
    std::string out;
    std::size_t i = 0;
    while (i <= script.size()) {
        const std::size_t nl = script.find('\n', i);
        const std::string_view line = script.substr(
            i, nl == std::string_view::npos ? std::string_view::npos : nl - i);
        auto r = exec_line(line);
        out += r.out;
        if (!r.out.empty()) out += '\n';
        if (r.quit) break;
        if (nl == std::string_view::npos) break;
        i = nl + 1;
    }
    return out;
}

}  // namespace ve::game