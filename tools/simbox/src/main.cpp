// ve_sim — tools-simbox SB.3: the ship-systems sandbox host. A thin stdio
// seat over game/simbox_console: cook the sample hull in-process (per-pid
// scratch, the ve_edit scripted-mode rule), build the rig with the SHARED
// authored setup (game/sample_ship_setup.h — the same numbers the SB.1/
// SB.2 pins assert), run the REPL or one script. Needs no display; ctest
// never runs this binary (its console tests cover the logic in-process;
// this file's self-attesting modes are its own gate, 2.9 pattern).
//
// Exit-code contract:
//   0  scripted run completed AND the replay self-check passed: the same
//      script on a second rig produced a byte-identical transcript and
//      final stats_state_hash (done-when (e): determinism is attested,
//      not assumed).
//   2  init failure: cook, unit read, loadout load, or rig refusal
//      (the reason is printed).
//   3  usage / script file unreadable.
//   4  replay self-check MISMATCH (transcript or final hash differs).
//      --inject deliberately desynchronizes the replay rig (one extra
//      tick) to prove this check is not vacuous: --inject MUST exit 4.

#include <unistd.h>  // getpid (scratch work dir)

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>

#include <ve/cook/cook.h>
#include <ve/core/cooked.h>

#include "ve/game/sample_ship_setup.h"
#include "ve/game/simbox_console.h"

#ifndef VE_SOURCE_DIR
#error "VE_SOURCE_DIR must be defined by CMake"
#endif

namespace {

using ve::core::cooked::Unit;
using ve::core::sim::load_hull_loadout;
using ve::core::sim::loaded_hull;
using ve::game::rig_setup;
using ve::game::sample_rig_setup;
using ve::game::ship_systems_rig;
using ve::game::simbox_console;

// The canned self-attest script: breach -> door isolation -> the tag
// crossing -> patch -> power shed -> restore -> cut -> field repair.
// (Arithmetic and expected values are pinned where they matter — in the
// SB.2 transcript test; this script exists to exercise the whole loop in
// one host run and to feed the replay self-check.)
constexpr const char* kCanned =
    "spare sp1 wire.spool\n"
    "spare sp2 wire.spool\n"
    "step 10\n"
    "breach engineering\n"
    "door door_1 open\n"
    "step 3\n"
    "door door_1 close\n"
    "step 27\n"
    "patch engineering\n"
    "reactor -161000\n"
    "step 1\n"
    "show\n"
    "reactor 161000\n"
    "step 1\n"
    "cut w_engL\n"
    "repair w_engL sp1\n"
    "show\n"
    "hash\n"
    "quit\n";

std::string scratch(const std::string& tag) {
    auto p = std::filesystem::temp_directory_path() /
             ("ve_sim_" + tag + "_" + std::to_string(getpid()));
    std::filesystem::remove_all(p);
    std::filesystem::create_directories(p);
    return p.string();
}

std::expected<loaded_hull, std::string> cook_and_load(const std::string& src) {
    const std::string stage = scratch("src");
    const std::string out = scratch("out");
    std::filesystem::create_directories(stage + "/samples");
    std::filesystem::create_directories(stage + "/defs");
    std::error_code ec;
    std::filesystem::copy(src + "/samples/test_ship.glb",
                          stage + "/samples/test_ship.glb",
                          std::filesystem::copy_options::overwrite_existing, ec);
    std::filesystem::copy(src + "/defs/test_ship.def.toml",
                          stage + "/defs/test_ship.def.toml",
                          std::filesystem::copy_options::overwrite_existing, ec);
    std::filesystem::copy(src + "/defs/comptypes", stage + "/defs/comptypes",
                          std::filesystem::copy_options::recursive |
                              std::filesystem::copy_options::overwrite_existing,
                          ec);
    std::filesystem::copy(src + "/samples/component_gizmos.glb",
                          stage + "/samples/component_gizmos.glb",
                          std::filesystem::copy_options::overwrite_existing, ec);
    if (ec) return std::unexpected("asset copy failed: " + ec.message());
    const auto cres = ve::cook::cook_incremental(stage, out);
    if (!cres.ok) return std::unexpected("cook failed: " + cres.error);
    std::string err;
    Unit def0, sock;
    if (!ve::cook::read_unit_file(out + "/units/defs/test_ship.def.toml.ck",
                                  def0, &err))
        return std::unexpected("def unit read: " + err);
    if (!ve::cook::read_unit_file(out + "/units/samples/test_ship.glb.sock.ck",
                                  sock, &err))
        return std::unexpected("socket unit read: " + err);
    return load_hull_loadout(def0, sock, 0xA5EEDULL);
}

int repl(ship_systems_rig& rig) {
    simbox_console console(rig);
    std::cout << "ve_sim: systems sandbox ('show' for state, 'quit' to end)\n";
    std::string line;
    while (std::getline(std::cin, line)) {
        auto r = console.exec_line(line);
        if (!r.out.empty()) std::cout << r.out << '\n';
        std::cout.flush();
        if (r.quit) break;
    }
    return 0;
}

int scripted(ship_systems_rig& rig, const std::string& script,
             const std::string& out_dir, bool inject) {
    simbox_console c1(rig);
    const std::string t1 = c1.exec_script(script);
    std::cout << t1;

    // Replay self-check: identical script on a fresh rig (same hull) must
    // produce an identical transcript AND identical final hash.
    auto rig2 = ship_systems_rig::create(rig.hull(), sample_rig_setup());
    if (!rig2) {
        std::fprintf(stderr, "replay rig refused: %s\n", rig2.error().c_str());
        return 2;
    }
    if (inject) rig2->tick();  // deliberate desync; MUST make the check fire
    simbox_console c2(*rig2);
    const std::string t2 = c2.exec_script(script);
    const bool transcript_same = (t1 == t2);
    const std::uint64_t h1 = rig.state_hash();
    const std::uint64_t h2 = rig2->state_hash();

    if (!out_dir.empty()) {
        std::filesystem::create_directories(out_dir);
        std::ofstream(out_dir + "/transcript.txt") << t1;
        std::FILE* f = std::fopen((out_dir + "/selfcheck.txt").c_str(), "w");
        if (f) {
            std::fprintf(f, "transcript_identical=%d hash_a=%016llx hash_b=%016llx inject=%d\n",
                         transcript_same ? 1 : 0,
                         static_cast<unsigned long long>(h1),
                         static_cast<unsigned long long>(h2), inject ? 1 : 0);
            std::fclose(f);
        }
    }
    if (!transcript_same || h1 != h2) {
        std::fprintf(stderr, "replay self-check FAILED: transcript %s, hash %016llx vs %016llx\n",
                     transcript_same ? "identical" : "DIFFERS",
                     static_cast<unsigned long long>(h1),
                     static_cast<unsigned long long>(h2));
        return 4;
    }
    std::fprintf(stderr, "replay self-check OK: byte-identical transcript, hash %016llx\n",
                 static_cast<unsigned long long>(h1));
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    std::string script_path, out_dir, assets = std::string(VE_SOURCE_DIR) + "/assets";
    bool canned = false, inject = false;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--canned") canned = true;
        else if (a == "--inject") inject = true;
        else if (a == "--script" && i + 1 < argc) script_path = argv[++i];
        else if (a == "--out" && i + 1 < argc) out_dir = argv[++i];
        else if (a == "--assets" && i + 1 < argc) assets = argv[++i];
        else {
            std::fprintf(stderr,
                         "usage: ve_sim [--canned | --script FILE] [--out DIR] "
                         "[--assets DIR] [--inject]\n");
            return 3;
        }
    }

    auto hull = cook_and_load(assets);
    if (!hull) {
        std::fprintf(stderr, "init: %s\n", hull.error().c_str());
        return 2;
    }
    auto rig = ship_systems_rig::create(*hull, sample_rig_setup());
    if (!rig) {
        std::fprintf(stderr, "rig: %s\n", rig.error().c_str());
        return 2;
    }

    if (canned) return scripted(*rig, kCanned, out_dir, inject);
    if (!script_path.empty()) {
        std::ifstream in(script_path, std::ios::binary);
        if (!in) {
            std::fprintf(stderr, "cannot read script: %s\n", script_path.c_str());
            return 3;
        }
        const std::string script{std::istreambuf_iterator<char>(in),
                                 std::istreambuf_iterator<char>()};
        return scripted(*rig, script, out_dir, inject);
    }
    if (!out_dir.empty() || inject) {
        std::fprintf(stderr, "--out/--inject only apply to scripted modes\n");
        return 3;
    }
    return repl(*rig);
}
