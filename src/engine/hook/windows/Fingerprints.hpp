#pragma once

#include "engine/sdk/Offsets.hpp"

#include <array>
#include <cstdint>
#include <string_view>

namespace bigtittes::engine::hook::windows {

// the 32 bytes at an Offsets.hpp entry in the reference exe, one table per build
struct Fingerprint {
    const char* name;
    std::uintptr_t offset;
    // the modules (hook or feature folder names) that use this site, comma separated; "core" for shared code
    const char* users;
    std::array<unsigned char, 32> bytes;
};

} // namespace bigtittes::engine::hook::windows

#ifndef BIGTITTES_FINGERPRINTS_HPP
#error "BIGTITTES_FINGERPRINTS_HPP must name the target's Fingerprints.hpp"
#endif
#include BIGTITTES_FINGERPRINTS_HPP
