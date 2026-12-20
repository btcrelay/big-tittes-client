#include "engine/hook/Manager.hpp"

#include "engine/hook/blockBreak/Progress.hpp"
#include "engine/hook/localPlayer/Turn.hpp"
#include "engine/sdk/actor/Local.hpp"
#include "engine/sdk/world/Block.hpp"
#include "modules/Manager.hpp"
#include "modules/misc/nuker/Nuker.hpp"
#include "rendering/Overlay.hpp"

#include <chrono>
#include <cmath>
#include <optional>
#include <string>
#include <string_view>

namespace bigtittes::engine::hook::impl::nuker {
namespace {

using client::feature::impl::misc::Nuker;
using block_break::Block;
using block_break::Owner;
using Clock = std::chrono::steady_clock;

constexpr auto kScanEvery = std::chrono::milliseconds(50);
// frames the block has to read as gone in a row before the next one is picked
constexpr int kGoneFrames = 3;
int gone_frames = 0;

std::optional<block_break::Target> current;
Clock::time_point scanned_at{};

// never worth a swing: nothing there, liquids, and what survival can't break
bool breakable(std::string_view name) {
    static constexpr std::string_view kSkip[]{"air", "water", "lava", "bedrock", "barrier", "light_block",
                                              "structure_void", "end_portal", "end_portal_frame", "portal",
                                              "end_gateway", "command_block", "deny", "allow", "border_block"};
    for (const auto skip : kSkip) {
        if (name == skip || name.ends_with("_" + std::string(skip)) || name.find("command_block") != std::string::npos)
            return false;
    }
    return !name.empty();
}

// a read that fails (0, an empty name) says nothing about the block, so only a real other block counts as gone
bool still_there(std::uintptr_t player, const Nuker& nuker, const Block& block) {
    const std::uintptr_t found = sdk::world::block_at(sdk::LocalPlayer::from_address(player), block.x, block.y, block.z);
    if (found == 0)
        return true;
    const std::string name = sdk::world::bare_block_name(found);
    return name.empty() || (breakable(name) && nuker.wanted(name));
}

std::optional<block_break::Target> pick(std::uintptr_t player, const Nuker& nuker) {
    float eye[3]{};
    float feet_y = 0.0F;
    if (!block_break::read_eye(player, eye, &feet_y))
        return std::nullopt;
    const float range = nuker.range();
    const int reach = static_cast<int>(std::ceil(range));
    const int base[3]{static_cast<int>(std::floor(eye[0])), static_cast<int>(std::floor(eye[1])),
                      static_cast<int>(std::floor(eye[2]))};
    const int lowest = nuker.flatten() ? static_cast<int>(std::floor(feet_y + 0.01F)) : base[1] - reach;
    sdk::world::BlockReader reader(sdk::LocalPlayer::from_address(player));
    std::optional<block_break::Target> best;
    float best_distance = range * range;
    for (int y = lowest; y <= base[1] + reach; ++y) {
        for (int x = base[0] - reach; x <= base[0] + reach; ++x) {
            for (int z = base[2] - reach; z <= base[2] + reach; ++z) {
                const float dx = x + 0.5F - eye[0];
                const float dy = y + 0.5F - eye[1];
                const float dz = z + 0.5F - eye[2];
                const float distance = dx * dx + dy * dy + dz * dz;
                if (distance >= best_distance)
                    continue;
                const std::string name = sdk::world::bare_block_name(reader.block_at(x, y, z));
                if (!breakable(name) || !nuker.wanted(name))
                    continue;
                if (auto target = block_break::aim_at(player, Block{x, y, z}, nullptr)) {
                    best = target;
                    best_distance = distance;
                }
            }
        }
    }
    return best;
}

void on_turn(sdk::LocalPlayer local_player_ref, float*) {
    const auto player = local_player_ref.address();
    const auto* nuker = client::feature::Manager::instance().enabled<Nuker>();
    if (nuker == nullptr || !local_player_ref || rendering::is_menu_visible() || !rendering::is_game_cursor_locked()) {
        if (current) {
            block_break::release(Owner::nuker);
            current.reset();
        }
        return;
    }
    const auto now = Clock::now();
    if (current && !still_there(player, *nuker, current->block))
        ++gone_frames;
    else
        gone_frames = 0;
    const bool lost = !current || gone_frames >= kGoneFrames;
    if (lost) {
        current.reset();
        if (now - scanned_at < kScanEvery) {
            block_break::release(Owner::nuker);
            return;
        }
        scanned_at = now;
        current = pick(player, *nuker);
        gone_frames = 0;
        if (!current) {
            block_break::release(Owner::nuker);
            return;
        }
    }
    // reasserted every frame like BedBreaker: anything that let go of the claim or the held attack mid-break would
    // otherwise leave the block half mined
    block_break::claim(Owner::nuker, current);
    block_break::rotate(Owner::nuker, current->block, nuker->silent());
    block_break::hold_attack(Owner::nuker, true);
}

void install() {
    local_player::listen_turn(&on_turn);
}

void remove() {
    block_break::release(Owner::nuker);
    current.reset();
}

}

const Registration registration{install, nullptr, remove};

}
