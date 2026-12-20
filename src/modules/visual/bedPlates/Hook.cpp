#include "engine/hook/Manager.hpp"

#include "modules/Manager.hpp"
#include "modules/visual/bedPlates/BedPlates.hpp"
#include "engine/hook/localPlayer/Turn.hpp"
#include "engine/sdk/entity/Components.hpp"
#include "engine/sdk/entity/Lookup.hpp"
#include "engine/sdk/world/Block.hpp"
#include "engine/sdk/world/BlockActors.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace bigtittes::engine::hook::impl::bed_plates {
namespace {

using client::feature::impl::visual::BedPlates;
using Clock = std::chrono::steady_clock;

using namespace sdk::entity::component;
constexpr int kChunkRadius = 8;
constexpr double kMaxDistance = 100.0;
// layers 1 to 3 around the bed, like the reference
constexpr int kLayers = 4;
constexpr auto kInterval = std::chrono::milliseconds(500);

Clock::time_point counted_at{};

std::string bare_name(std::uintptr_t player, int x, int y, int z) {
    std::string name = sdk::world::block_name(sdk::world::block_at(sdk::LocalPlayer::from_address(player), x, y, z));
    if (const auto colon = name.rfind(':'); colon != std::string::npos) {
        name.erase(0, colon + 1);
    }
    if (name.starts_with("tile.")) {
        name.erase(0, 5);
    }
    return name;
}

// blocks without an item never show on the plate
bool no_item(const std::string& name) {
    return name.empty() || name == "air" || name.ends_with("_air") || name.find("water") != std::string::npos ||
        name.find("lava") != std::string::npos || name == "fire" || name == "soul_fire";
}

// the reference's layers: a shell of `radius` around the bed, stretched one block towards its other half; a cell
// further than `radius` from both halves (flat distance plus height) belongs to the next layer
BedPlates::Plate count(std::uintptr_t player, const sdk::world::BedHalf& bed, int other_x, int other_z) {
    std::map<std::string, int> layers[kLayers];
    const int step_x = other_x - bed.x;
    const int step_z = other_z - bed.z;
    for (int radius = 1; radius < kLayers; ++radius) {
        int min_x = -radius;
        int max_x = radius;
        int min_z = -radius;
        int max_z = radius;
        (step_x > 0 ? max_x : min_x) += step_x;
        (step_z > 0 ? max_z : min_z) += step_z;
        for (int y = 0; y <= radius; ++y) {
            for (int x = min_x; x <= max_x; ++x) {
                for (int z = min_z; z <= max_z; ++z) {
                    if (x != min_x && x != max_x && z != min_z && z != max_z && y != radius) {
                        continue;
                    }
                    const double from_bed = std::hypot(static_cast<double>(x), static_cast<double>(z)) + y;
                    const double from_other =
                        std::hypot(static_cast<double>(x - step_x), static_cast<double>(z - step_z)) + y;
                    const int layer = from_bed > radius && from_other > radius ? radius + 1 : radius;
                    if (layer >= kLayers) {
                        continue;
                    }
                    ++layers[layer][bare_name(player, bed.x + x, bed.y + y, bed.z + z)];
                }
            }
        }
    }
    BedPlates::Plate plate{bed.x, bed.y, bed.z, {}};
    for (int layer = 1; layer < kLayers; ++layer) {
        std::vector<std::pair<std::string, int>> sorted(layers[layer].begin(), layers[layer].end());
        std::stable_sort(sorted.begin(), sorted.end(), [](const auto& a, const auto& b) {
            return a.second > b.second;
        });
        int shown = 0;
        for (const auto& [name, amount] : sorted) {
            if (no_item(name)) {
                continue;
            }
            ++shown;
            if (std::find(plate.blocks.begin(), plate.blocks.end(), name) == plate.blocks.end()) {
                plate.blocks.push_back(name);
            }
        }
        // the plate stops at the first layer with nothing in it
        if (shown == 0) {
            break;
        }
    }
    return plate;
}

void on_turn(sdk::LocalPlayer local_player_ref, float*) {
    const auto player = local_player_ref.address();
    auto* plates = client::feature::Manager::instance().find<BedPlates>();
    if (plates == nullptr || !plates->is_enabled()) {
        return;
    }
    const auto now = Clock::now();
    if (now - counted_at < kInterval) {
        return;
    }
    counted_at = now;
    float eye[3]{};
    if (!sdk::entity::read_floats(sdk::entity::find_component(sdk::as_actor(local_player_ref), kStateVector, kStateVectorSize), eye, 3)) {
        return;
    }
    std::vector<sdk::world::BedHalf> halves;
    sdk::world::collect_beds(local_player_ref, kChunkRadius, halves);
    std::vector<BedPlates::Plate> found;
    std::vector<std::array<int, 3>> taken;
    for (const auto& half : halves) {
        if (std::find(taken.begin(), taken.end(), std::array{half.x, half.y, half.z}) != taken.end()) {
            continue;
        }
        if (std::hypot(half.x + 0.5 - eye[0], half.z + 0.5 - eye[2]) > kMaxDistance) {
            continue;
        }
        // one plate a bed, on the half seen first; its partner is the bed half right next to it
        int other_x = half.x;
        int other_z = half.z;
        for (const auto& candidate : halves) {
            if (candidate.y == half.y && std::abs(candidate.x - half.x) + std::abs(candidate.z - half.z) == 1) {
                other_x = candidate.x;
                other_z = candidate.z;
                taken.push_back({candidate.x, candidate.y, candidate.z});
                break;
            }
        }
        taken.push_back({half.x, half.y, half.z});
        found.push_back(count(player, half, other_x, other_z));
    }
    plates->publish(std::move(found), eye);
}

void install() {
    local_player::listen_turn(&on_turn);
}

}

const Registration registration{install, nullptr, nullptr};

}
