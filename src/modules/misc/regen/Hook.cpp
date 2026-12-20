#include "engine/hook/Manager.hpp"

#include "modules/Manager.hpp"
#include "modules/misc/regen/Regen.hpp"
#include "engine/hook/blockBreak/Progress.hpp"
#include "engine/hook/localPlayer/Turn.hpp"
#include "engine/sdk/actor/Attributes.hpp"
#include "engine/sdk/world/Block.hpp"
#include "platform/Input.hpp"
#include "rendering/Overlay.hpp"

#include <chrono>
#include <cmath>
#include <optional>
#include <string>
#include <unordered_map>

namespace bigtittes::engine::hook::impl::regen {
namespace {

using block_break::Block;
using block_break::Owner;
using client::feature::impl::misc::Regen;
using Clock = std::chrono::steady_clock;

// the reach is 4.5 from the eye, so nothing past 5 blocks can count
constexpr int kRadius = 5;
constexpr auto kTick = std::chrono::milliseconds(50);
constexpr float kSightStep = 0.1F;

Clock::time_point ticked_at{};
std::optional<Block> mining;
bool claimed = false;
// block states are shared, so their names are only read once
std::unordered_map<std::uintptr_t, bool> ore_states;

bool is_ore(std::uintptr_t block) {
    if (block == 0) {
        return false;
    }
    const auto known = ore_states.find(block);
    if (known != ore_states.end()) {
        return known->second;
    }
    // redstone_ore, lit_redstone_ore, deepslate_redstone_ore, lit_deepslate_redstone_ore
    const bool ore = sdk::world::bare_block_name(block).find("redstone_ore") != std::string::npos;
    ore_states.emplace(block, ore);
    return ore;
}

// nothing solid between the eye and the click point, other than the ore itself
bool visible(const sdk::world::BlockReader& reader, const float* eye, const block_break::Target& target) {
    const float delta[3]{target.point[0] - eye[0], target.point[1] - eye[1], target.point[2] - eye[2]};
    const float length = std::sqrt(delta[0] * delta[0] + delta[1] * delta[1] + delta[2] * delta[2]);
    for (float travelled = kSightStep; travelled < length - kSightStep; travelled += kSightStep) {
        const float t = travelled / length;
        const int x = static_cast<int>(std::floor(eye[0] + delta[0] * t));
        const int y = static_cast<int>(std::floor(eye[1] + delta[1] * t));
        const int z = static_cast<int>(std::floor(eye[2] + delta[2] * t));
        if (Block{x, y, z} != target.block && sdk::world::solid_at(reader, x, y, z)) {
            return false;
        }
    }
    return true;
}

std::optional<block_break::Target> usable(std::uintptr_t player, const sdk::world::BlockReader& reader,
                                          const Regen& regen, const float* eye, const Block& block) {
    if (!is_ore(reader.block_at(block.x, block.y, block.z))) {
        return std::nullopt;
    }
    auto target = block_break::aim_at(player, block, nullptr);
    if (target && !regen.through_walls() && !visible(reader, eye, *target)) {
        return std::nullopt;
    }
    return target;
}

// the ore already being broken stays picked, switching would throw its progress away
std::optional<block_break::Target> pick(std::uintptr_t player, const Regen& regen) {
    float eye[3]{};
    float feet_y = 0.0F;
    if (!block_break::read_eye(player, eye, &feet_y)) {
        return std::nullopt;
    }
    const sdk::world::BlockReader reader(sdk::LocalPlayer::from_address(player));
    if (mining) {
        if (auto kept = usable(player, reader, regen, eye, *mining)) {
            return kept;
        }
    }
    std::optional<block_break::Target> best;
    float best_distance = 0.0F;
    const int cx = static_cast<int>(std::floor(eye[0]));
    const int cy = static_cast<int>(std::floor(eye[1]));
    const int cz = static_cast<int>(std::floor(eye[2]));
    for (int x = cx - kRadius; x <= cx + kRadius; ++x) {
        for (int y = cy - kRadius; y <= cy + kRadius; ++y) {
            for (int z = cz - kRadius; z <= cz + kRadius; ++z) {
                const auto target = usable(player, reader, regen, eye, {x, y, z});
                if (!target) {
                    continue;
                }
                const float distance = std::hypot(target->point[0] - eye[0], target->point[1] - eye[1],
                                                  target->point[2] - eye[2]);
                if (!best || distance < best_distance) {
                    best = target;
                    best_distance = distance;
                }
            }
        }
    }
    return best;
}

bool wants_absorption(sdk::Actor player, const Regen& regen) {
    const auto absorption = sdk::actor::attribute(player, sdk::actor::Attribute::absorption);
    const auto health = sdk::actor::attribute(player, sdk::actor::Attribute::health);
    return absorption && health && absorption->current < regen.stop_absorption() &&
        health->current <= regen.below_health();
}

void stop() {
    if (claimed) {
        block_break::release(Owner::regen);
        claimed = false;
    }
    mining.reset();
}

void on_turn(sdk::LocalPlayer local_player_ref, float*) {
    const auto player = local_player_ref.address();
    const Regen* regen = client::feature::Manager::instance().enabled<Regen>();
    // the player's own clicks win: holding attack means fighting or mining by hand
    if (regen == nullptr || !local_player_ref || rendering::is_menu_visible() || !rendering::is_game_cursor_locked() ||
        platform::input::held(platform::input::Action::attack)) {
        stop();
        return;
    }
    const auto now = Clock::now();
    if (now - ticked_at < kTick) {
        return;
    }
    ticked_at = now;
    const auto target = wants_absorption(sdk::as_actor(local_player_ref), *regen) ? pick(player, *regen) : std::nullopt;
    if (!target) {
        stop();
        return;
    }
    mining = target->block;
    claimed = true;
    block_break::claim(Owner::regen, target);
    block_break::rotate(Owner::regen, target->block, !regen->legit());
    block_break::hold_attack(Owner::regen, true);
}

void install() {
    local_player::listen_turn(&on_turn);
}

void remove() {
    stop();
    ore_states.clear();
}

}

const Registration registration{install, nullptr, remove};

}
