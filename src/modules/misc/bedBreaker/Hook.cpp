#include "engine/hook/Manager.hpp"
#include "engine/hook/Backend.hpp"

#include "modules/Manager.hpp"
#include "modules/misc/bedBreaker/BedBreaker.hpp"
#include "engine/hook/blockBreak/Progress.hpp"
#include "engine/hook/localPlayer/Turn.hpp"
#include "engine/sdk/actor/Inventory.hpp"
#include "engine/sdk/actor/Local.hpp"
#include "engine/sdk/world/Block.hpp"
#include "engine/sdk/world/BlockActors.hpp"
#include "platform/Input.hpp"
#include "rendering/Overlay.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <map>
#include <optional>
#include <string_view>
#include <vector>

namespace bigtittes::engine::hook::impl::bed_breaker {
namespace {

using client::feature::impl::misc::BedBreaker;
using Block = BedBreaker::Block;
using Clock = std::chrono::steady_clock;

using block_break::Owner;
// about 100 blocks around the player
constexpr int kScanChunks = 7;
constexpr auto kTick = std::chrono::milliseconds(50);
constexpr auto kScanEvery = std::chrono::milliseconds(500);
using sdk::actor::kHotbarSlots;

enum class Phase {
    unresolved,
    cover,
    bed,
};

struct Cover {
    Block block;
    sdk::actor::HeldItem tool;
};

struct BedState {
    Block bed;
    Block other;
    Phase phase = Phase::unresolved;
    std::optional<Cover> cover;
    std::optional<std::array<float, 3>> obstruction;
};

std::vector<BedState> beds;
Clock::time_point ticked_at{};
Clock::time_point scanned_at{};
BedBreaker::Mode last_mode = BedBreaker::Mode::normal;

BedBreaker* module() {
    return client::feature::Manager::instance().enabled<BedBreaker>();
}

std::string block_name(std::uintptr_t player, const Block& block) {
    const std::uintptr_t pointer = sdk::world::block_at(sdk::LocalPlayer::from_address(player), block.x, block.y, block.z);
    return pointer == 0 ? std::string() : sdk::world::block_name(pointer);
}

// the legacy block names come as "tile.bed" or "minecraft:bed"
std::string bare_name(std::uintptr_t player, const Block& block) {
    std::string name = block_name(player, block);
    if (const auto colon = name.rfind(':'); colon != std::string::npos) {
        name.erase(0, colon + 1);
    }
    if (name.starts_with("tile.")) {
        name.erase(0, 5);
    }
    return name;
}

bool is_bed(std::uintptr_t player, const Block& block) {
    const std::string name = bare_name(player, block);
    return name == "bed" || name.ends_with("_bed");
}

bool is_air(std::uintptr_t player, const Block& block) {
    const std::string name = bare_name(player, block);
    return name == "air" || name.ends_with("_air");
}

// both halves have a block actor; one marker per bed, on the half seen first, with its partner kept for the cover
void scan(std::uintptr_t player) {
    std::vector<sdk::world::BedHalf> halves;
    sdk::world::collect_beds(sdk::LocalPlayer::from_address(player), kScanChunks, halves);
    std::vector<BedState> found;
    for (const auto& half : halves) {
        const Block block{half.x, half.y, half.z};
        const bool paired = std::any_of(found.begin(), found.end(), [&](const BedState& bed) {
            return bed.other == block;
        });
        if (paired) {
            continue;
        }
        BedState state{block, block};
        for (const auto& candidate : halves) {
            if (candidate.y == half.y && std::abs(candidate.x - half.x) + std::abs(candidate.z - half.z) == 1) {
                state.other = {candidate.x, candidate.y, candidate.z};
                break;
            }
        }
        // a bed already tracked keeps its break progress
        if (const auto known = std::find_if(beds.begin(), beds.end(),
                                            [&](const BedState& bed) {
                                                return bed.bed == block;
                                            });
            known != beds.end()) {
            state.phase = known->phase;
            state.cover = known->cover;
            state.obstruction = known->obstruction;
        }
        found.push_back(state);
    }
    beds = std::move(found);
}

// the first layer around the bed: the block above each half and the four beside it, without the halves themselves
std::vector<Block> first_layer(const BedState& bed) {
    std::vector<Block> positions;
    const auto add = [&](const Block& block) {
        if (block != bed.bed && block != bed.other &&
            std::find(positions.begin(), positions.end(), block) == positions.end()) {
            positions.push_back(block);
        }
    };
    for (const Block& half : {bed.bed, bed.other}) {
        add({half.x, half.y + 1, half.z});
        add({half.x - 1, half.y, half.z});
        add({half.x + 1, half.y, half.z});
        add({half.x, half.y, half.z - 1});
        add({half.x, half.y, half.z + 1});
    }
    return positions;
}

// the cover block that breaks fastest with the best hotbar tool for it; none when the bed is already open somewhere
std::optional<Cover> select_cover(sdk::Actor player, const BedState& bed) {
    if (!is_bed(player.address(), bed.bed)) {
        return std::nullopt;
    }
    const std::vector<Block> positions = first_layer(bed);
    if (std::any_of(positions.begin(), positions.end(), [&](const Block& block) {
            return is_air(player.address(), block);
        })) {
        return std::nullopt;
    }
    std::optional<Cover> best;
    float best_progress = -1.0F;
    for (const Block& position : positions) {
        const std::uintptr_t block = sdk::world::block_at(sdk::LocalPlayer::from_address(player.address()), position.x, position.y, position.z);
        if (block == 0) {
            continue;
        }
        const float hardness = std::max(sdk::world::vanilla_hardness(sdk::world::block_name(block)), 0.05F);
        for (int slot = 0; slot < kHotbarSlots; ++slot) {
            const float progress = sdk::actor::destroy_speed(player, block, slot) / hardness;
            if (!(progress > best_progress)) {
                continue;
            }
            best_progress = progress;
            Cover cover{position, {}};
            if (!sdk::actor::hotbar_item(player, slot, cover.tool)) {
                cover.tool = {};
            }
            best = cover;
        }
    }
    return best;
}

void update_legit(std::uintptr_t player, BedState& bed) {
    if (bed.phase == Phase::unresolved) {
        bed.cover = select_cover(sdk::Actor::from_address(player), bed);
        bed.phase = bed.cover ? Phase::cover : Phase::bed;
    }
    if (bed.cover && is_air(player, bed.cover->block)) {
        bed.cover.reset();
        bed.phase = Phase::bed;
    }
}

block_break::Block to_break(const Block& block) {
    return {block.x, block.y, block.z};
}

// the click on a bed or its cover; the marker follows the point even out of reach
std::optional<block_break::Target> aim(std::uintptr_t player, BedState& bed, const Block& target) {
    std::array<float, 3> point{};
    auto made = block_break::aim_at(player, to_break(target), &point);
    bed.obstruction = point;
    return made;
}

void clear_targeting() {
    block_break::claim(Owner::bed_breaker, std::nullopt);
    block_break::rotate(Owner::bed_breaker, std::nullopt, true);
}

// aura holds attack down by itself while it has a bed in reach; the shared handler turns that into breaking the bed
void hold_attack(bool held) {
    block_break::hold_attack(Owner::bed_breaker, held);
}

// aura: the nearest bed whose click point is in reach, walls or not, broken without anyone holding attack
void tick_aura(std::uintptr_t player) {
    float eye[3]{};
    float feet_y = 0.0F;
    if (rendering::is_menu_visible() || !rendering::is_game_cursor_locked() ||
        !block_break::read_eye(player, eye, &feet_y)) {
        clear_targeting();
        hold_attack(false);
        return;
    }
    std::optional<block_break::Target> best;
    double best_distance = 0.0;
    for (BedState& bed : beds) {
        const auto made = aim(player, bed, bed.bed);
        if (!made) {
            continue;
        }
        const double distance = std::hypot(made->point[0] - eye[0], made->point[1] - eye[1], made->point[2] - eye[2]);
        if (!best || distance < best_distance) {
            best = made;
            best_distance = distance;
        }
    }
    block_break::claim(Owner::bed_breaker, best);
    // the look turns to the bed being broken, with aim on
    const BedBreaker* breaker = module();
    block_break::rotate(Owner::bed_breaker,
                        best && breaker != nullptr && breaker->aim() ? std::optional(best->block) : std::nullopt,
                        breaker == nullptr || breaker->silent_aim());
    hold_attack(best.has_value());
}

void publish(BedBreaker& breaker, std::uintptr_t player) {
    std::vector<BedBreaker::Shown> shown;
    for (const BedState& bed : beds) {
        BedBreaker::Shown entry{bed.bed, bed.obstruction};
        if (breaker.mode() == BedBreaker::Mode::legit && bed.cover) {
            entry.tool = bed.cover->tool;
        }
        shown.push_back(std::move(entry));
    }
    breaker.publish(std::move(shown), block_break::destroy_progress(player));
}

void tick(BedBreaker& breaker, std::uintptr_t player) {
    if (breaker.mode() != last_mode) {
        last_mode = breaker.mode();
        for (BedState& bed : beds) {
            bed.phase = Phase::unresolved;
            bed.cover.reset();
            bed.obstruction.reset();
        }
        clear_targeting();
    }
    const auto now = Clock::now();
    if (now - scanned_at >= kScanEvery) {
        scanned_at = now;
        scan(player);
    }
    std::erase_if(beds, [&](const BedState& bed) {
        return !is_bed(player, bed.bed);
    });
    if (breaker.mode() == BedBreaker::Mode::aura) {
        tick_aura(player);
        publish(breaker, player);
        return;
    }
    hold_attack(false);
    const bool legit = breaker.mode() == BedBreaker::Mode::legit;
    if (legit) {
        for (BedState& bed : beds) {
            update_legit(player, bed);
        }
    }
    const auto selected = breaker.selected();
    const auto bed = selected ? std::find_if(beds.begin(), beds.end(),
                                             [&](const BedState& state) {
                                                 return state.bed == *selected;
                                             })
                              : beds.end();
    if (bed == beds.end()) {
        clear_targeting();
    } else {
        const Block target = legit && bed->cover ? bed->cover->block : bed->bed;
        const auto made = aim(player, *bed, target);
        block_break::claim(Owner::bed_breaker, made);
        // legit turns the head the server sees towards the cover while it's being broken
        block_break::rotate(Owner::bed_breaker,
                            breaker.aim() && legit && bed->cover && made &&
                                    platform::input::held(platform::input::Action::attack)
                                ? std::optional(to_break(target))
                                : std::nullopt,
                            breaker.silent_aim());
    }
    publish(breaker, player);
}

void on_turn(sdk::LocalPlayer local_player_ref, float*) {
    const auto player = local_player_ref.address();
    BedBreaker* breaker = module();
    if (breaker == nullptr || player == 0) {
        hold_attack(false);
        if (!beds.empty()) {
            beds.clear();
            clear_targeting();
            if (auto* any = client::feature::Manager::instance().find<BedBreaker>()) {
                any->publish({}, 0.0F);
            }
        }
        return;
    }
    const auto now = Clock::now();
    if (now - ticked_at >= kTick) {
        ticked_at = now;
        tick(*breaker, player);
    }
}

void install() {
    local_player::listen_turn(&on_turn);
}

void remove() {
    beds.clear();
    block_break::release(Owner::bed_breaker);
}

}

const Registration registration{install, nullptr, remove};

}
