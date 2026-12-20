#include "engine/hook/windows/GameImage.hpp"

#include "engine/hook/windows/Fingerprints.hpp"
#include "engine/memory/Access.hpp"
#include "engine/memory/Image.hpp"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <cstring>

namespace bigtittes::engine::hook::windows {
namespace {

// the exe's own VS_FIXEDFILEINFO, read from its loaded resources so no version.dll is needed
std::string running_build() {
    HMODULE game = GetModuleHandleW(nullptr);
    HRSRC resource = FindResourceW(game, MAKEINTRESOURCEW(1), reinterpret_cast<LPCWSTR>(RT_VERSION));
    HGLOBAL loaded = resource != nullptr ? LoadResource(game, resource) : nullptr;
    const auto* data = loaded != nullptr ? static_cast<const unsigned char*>(LockResource(loaded)) : nullptr;
    const DWORD size = resource != nullptr ? SizeofResource(game, resource) : 0;
    constexpr DWORD kSignature = 0xFEEF04BD;
    for (DWORD at = 0; data != nullptr && at + sizeof(VS_FIXEDFILEINFO) <= size; at += 4) {
        DWORD signature = 0;
        std::memcpy(&signature, data + at, sizeof(signature));
        if (signature != kSignature) {
            continue;
        }
        VS_FIXEDFILEINFO info{};
        std::memcpy(&info, data + at, sizeof(info));
        return std::to_string(HIWORD(info.dwFileVersionMS)) + "." + std::to_string(LOWORD(info.dwFileVersionMS)) +
            "." + std::to_string(HIWORD(info.dwFileVersionLS)) + "." + std::to_string(LOWORD(info.dwFileVersionLS));
    }
    return {};
}

}

GameCheck check_game() {
    GameCheck check;
    check.build = running_build();
    check.expected = std::string(game_build);
    check.sites = std::size(game_fingerprints);
    const std::uintptr_t base = memory::base_address();
    for (const Fingerprint& fingerprint : game_fingerprints) {
        std::array<unsigned char, 32> actual{};
        // a patched exe, another mod's hooks or a different build all show up as different bytes
        if (!memory::read(base + fingerprint.offset, actual.data(), actual.size()) || actual != fingerprint.bytes) {
            check.mismatched.push_back({fingerprint.name, fingerprint.offset, fingerprint.users});
        }
    }
    return check;
}

}
