// ve_tac — tools-tacbox TB.3: the tactical-duel sandbox host. A thin stdio
// seat over game/tacbox_console and the TB.1 rig. No cook step: unlike
// ve_sim, the tactics rig composes its ships from game/ authored data
// (armed_loadout + sample_tac_setup), so there is nothing to cook and no
// display, window, or gfx device anywhere. ctest never runs this binary
// (console logic is covered in-process by tests/game/test_tacbox_console.*;
// this executable carries its OWN self-attesting exit-code contract,
// 2.9 pattern):
//   ve_tac --canned                        -> 0 (scripted duel + replay
//                                                self-check: the same
//                                                script on a second rig
//                                                gave a byte-identical
//                                                transcript and hash)
//   ve_tac --canned --inject               -> 4 (the self-check is NOT
//                                                vacuous: the replay rig
//                                                is deliberately given one
//                                                extra tick; it MUST desync)
//   ve_tac --script <f>                    -> 0 after the script (no
//                                                self-check; REPL tool mode)
//   ve_tac (no args)                       -> interactive REPL, 0 on quit
//   3                                      -> usage / script unreadable

#include <cstdio>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>

#include "ve/game/sample_tac_setup.h"
#include "ve/game/tacbox_console.h"

namespace {

using ve::game::sample_tac_setup;
using ve::game::ship_tactics_rig;
using ve::game::tacbox_console;

// The canned self-attest script: lock build -> assist cut (lock dies,
// fire stops) -> re-arm -> weapons hold -> resume -> unman/man the B
// turret -> duel to script end. Mirrors the pinned TB.2 grammar test.
constexpr const char* kCanned =
    "step 59\n"
    "show\n"
    "assist B off\n"
    "step 1\n"
    "step 240\n"
    "assist B on\n"
    "weapons B off\n"
    "step 120\n"
    "weapons B on\n"
    "step 60\n"
    "unman B\n"
    "step 120\n"
    "man B\n"
    "show\n"
    "hash\n"
    "quit\n";

std::expected<std::string, std::string> run_one(const std::string& script,
                                                bool inject) {
    auto rig = ship_tactics_rig::create(sample_tac_setup());
    if (!rig) return std::unexpected("rig refusal: " + rig.error());
    tacbox_console con(*rig);
    // desync witness: the replay rig gets one extra tick UP FRONT, so its
    // whole scripted world differs (show lines AND hashes disagree, not
    // just an appended tail).
    std::string out = con.exec_script(inject ? "step 1\n" + script : script);
    char buf[32];
    std::snprintf(buf, sizeof buf, "%016llx",
                  static_cast<unsigned long long>(rig->state_hash()));
    out += "final " + std::string(buf) + "\n";
    return out;
}

}  // namespace

int main(int argc, char** argv) {
    std::string script;
    bool canned = false, inject = false;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--canned") {
            canned = true;
        } else if (a == "--inject") {
            inject = true;
        } else if (a == "--script" && i + 1 < argc) {
            std::ifstream f(argv[++i], std::ios::binary);
            if (!f) {
                std::printf("cannot read script: %s\n", argv[i]);
                return 3;
            }
            script.assign(std::istreambuf_iterator<char>{f},
                          std::istreambuf_iterator<char>{});
        } else {
            std::printf("usage: ve_tac [--canned [--inject] | --script <f>]"
                        " (no args = REPL)\n");
            return 3;
        }
    }

    if (canned) {
        auto a = run_one(kCanned, false);
        if (!a) {
            std::printf("init: %s\n", a.error().c_str());
            return 2;
        }
        auto b = run_one(kCanned, inject);
        std::fputs(a->c_str(), stdout);
        if (*a != *b) {
            std::printf("selfcheck: MISMATCH (inject=%d) - replay diverged\n",
                        inject ? 1 : 0);
            return 4;
        }
        std::printf("selfcheck: transcript_identical=1 inject=%d\n",
                    inject ? 1 : 0);
        return 0;
    }

    if (!script.empty()) {
        auto r = run_one(script, false);
        if (!r) {
            std::printf("init: %s\n", r.error().c_str());
            return 2;
        }
        std::fputs(r->c_str(), stdout);
        return 0;
    }

    // Interactive REPL (the web bridge drives this mode, same sentinel
    // rule as ve_sim: 'unknown command: __end__' proves mutation-free
    // shutdown without closing stdin mid-parse).
    auto rig = ship_tactics_rig::create(sample_tac_setup());
    if (!rig) {
        std::printf("init: %s\n", rig.error().c_str());
        return 2;
    }
    tacbox_console con(*rig);
    std::printf("ve_tac ready (A vs B duel, 60 Hz ticks)\n");
    std::string line;
    while (std::getline(std::cin, line)) {
        auto r = con.exec_line(line);
        if (!r.out.empty()) std::printf("%s\n", r.out.c_str());
        std::fflush(stdout);
        if (r.quit) break;
    }
    return 0;
}
