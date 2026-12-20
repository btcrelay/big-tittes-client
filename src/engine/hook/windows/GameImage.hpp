#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace bigtittes::engine::hook::windows {

struct Mismatch {
    const char* name;
    std::uintptr_t offset;
    // the modules that use the site, comma separated; "core" for shared code
    const char* users;
};

struct GameCheck {
    // the running exe's FileVersion and the one the offsets were taken from
    std::string build;
    std::string expected;
    // hook sites whose bytes differ from that build
    std::vector<Mismatch> mismatched;
    std::size_t sites = 0;
};

// compares the running Minecraft against the build the offsets came from, before anything is hooked
[[nodiscard]] GameCheck check_game();

}
