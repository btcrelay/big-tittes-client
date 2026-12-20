#include "engine/hook/Manager.hpp"

#include "modules/Manager.hpp"
#include "modules/game/noJumpDelay/NoJumpDelay.hpp"
#include "engine/memory/Access.hpp"
#include "engine/memory/Image.hpp"
#include "engine/sdk/Layout.hpp"
#include "engine/sdk/Offsets.hpp"

#include <cstdint>

namespace bigtittes::engine::hook::impl::game {
namespace {

using client::feature::impl::game::NoJumpDelay;

// a jump leaves 10 ticks before the next may start; with the cooldown at 0 the jump gate is open right after landing.
// what gets patched is per target: one immediate byte on x64, the whole mov on arm64
constexpr std::size_t kPatchSize = layout::JumpDelay::PatchSize;
constexpr std::uint32_t kVanilla = layout::JumpDelay::Vanilla;
constexpr std::uint32_t kNone = layout::JumpDelay::Cleared;
constexpr std::uintptr_t kSites[]{offsets::JumpDelay::GroundCooldown, offsets::JumpDelay::SwimCooldown};
static_assert(kPatchSize >= 1 && kPatchSize <= sizeof(std::uint32_t));

bool patched = false;

void apply(bool on) {
    for (const std::uintptr_t offset : kSites) {
        auto* site = memory::resolve<std::uint8_t>(offset);
        std::uint32_t current = 0;
        // only ever touch the bytes we expect, a wrong build stays untouched
        if (site == nullptr || !memory::read(reinterpret_cast<std::uintptr_t>(site), &current, kPatchSize) ||
            (current != kVanilla && current != kNone)) {
            continue;
        }
        const std::uint32_t value = on ? kNone : kVanilla;
        memory::write_code(reinterpret_cast<std::uintptr_t>(site), &value, kPatchSize);
    }
    patched = on;
}

void tick() {
    const auto* module = client::feature::Manager::instance().find<NoJumpDelay>();
    const bool wanted = module != nullptr && module->is_enabled();
    if (wanted != patched) {
        apply(wanted);
    }
}

void install() {
}

void remove() {
    if (patched) {
        apply(false);
    }
}

}

const Registration jump_delay{install, tick, remove};

}
